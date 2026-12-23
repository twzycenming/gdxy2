#pragma once
// ==================== NPC 配置 / 运行时数据 ====================
// 只描述"NPC 是什么、在哪、怎么走"，动画对象交给 Anim::CreateCharacter 统一创建。
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include "HeroAnim.h"
#include "core/TeamFollow.hpp"

// ==================== NPC配置结构体 ====================
enum class NpcType { Wander, Static, Stealth, Player };   // Player = 模拟玩家（自动寻路 + 会踩传送圈换图）
enum class StealthPhase { Hidden, Walking, Paused };

// 角色「名称颜色」按转生取（服务端 对象/角色/角色.lua:448 _名称颜色[转生+1]，格式 0xRRGGBBAA）。
// ★ 直接照抄 角色.lua 的四个值，不做任何"修正"——服务端真正下发的就是这四个数，
//   客户端 状态:置名称颜色 用 GGF.itof(v) = (v>>24&0xFF, v>>16&0xFF, v>>8&0xFF, v&0xFF) 拆开：
//     569384191  = 0x21F01CFF -> (33,240,28)   0转 绿   (注释原始 6 位色 0,63,0)
//     3077448959 = 0xB76E24FF -> (183,110,36)  1转 棕橙 (注释原始 6 位色 63,29,21)
//     1340136191 = 0x4FE0DAFF -> (79,224,218)  2转 青   (注释原始 6 位色 12,59,63)
//     2837455103 = 0xA92020FF -> (169,32,32)   3转 红   (注释原始 6 位色 59,9,9)
//   界面.lua:11-23 那张 [0]={0,255,0}/[1]={228,108,78}/[2]={48,238,255}/[3]={199,40,41}
//   是作者自己的调试对照表，客户端并不使用；之前误按它改过一轮，反而让 1转/3转 偏离 lua，
//   现在退回 角色.lua 原值；文字出字走 Blended（抗锯齿），阴影是 (+1,+1) 的 (25,25,25) 错位精灵。
//   主角、伙伴跟随体、以及带转生属性的假人（含 1208 的自走队伍）都走这一个口径。
inline SDL_Color RoleNameColorOfReincarn(int zs)
{
    static const SDL_Color k[4] = {
        {  33, 240,  28, 255 },   // 0转 绿   0x21F01CFF
        { 183, 110,  36, 255 },   // 1转 棕橙 0xB76E24FF
        {  79, 224, 218, 255 },   // 2转 青   0x4FE0DAFF
        { 169,  32,  32, 255 } }; // 3转 红   0xA92020FF
    if (zs < 0) zs = 0;
    if (zs > 3) zs = 3;
    return k[zs];
}

struct NpcConfig {
    int         id;          // ★ 外形编号（= lua npc.lua 的 外形 字段）
                             //   同一个编号同时决定站立动画 shape/char/%04d/stand.tcp
                             //   和对话头像 photo/npc/%04d.tga（见 lua 对话.lua:头像:置头像）
    const char* name;
    float       tileX;
    float       tileY;
    int         direction = 0;
    int         type = 0;
    float       wanderRadius = 0.0f;
    float       destTileX = 0.0f;
    float       destTileY = 0.0f;
    const char* script = nullptr;   // lua 的 脚本 字段（paths 已去掉 scripts/ 前缀）
    const char* category = "普通"; // lua 的 分类：普通/任务/商业/传送（小地图标记）
};

// ==================== 运行时 NPC 结构体 ====================
struct NpcInfo {
    int         id = 0;
    std::string name;
    int         avatarId = 0;        // photo/npc/<id>.tga（lua 服务端 NPC 的 头像 字段；0 = 无头像）
    std::string script;              // lua 的 脚本 字段：npc/<地图>/<名称>.lua
    std::string category = "普通";   // 小地图分类：普通/任务/商业/传送
    // 固定地图 NPC 才 >=0（来自 NpcMapData.dat 的行索引 / 地图号）；动态刷出的怪、假人等为 -1。
    // GM「动画边框」编辑模式用它把改后的坐标写回 NPC 坐标覆盖配置。
    int         mapNpcIndex = -1;
    int         mapNpcMapId = 0;
    NpcType     type = NpcType::Static;
    float       wanderRadius = 0.0f;
    // 坐标口径（运行时统一用世界坐标，y 从地图顶部起算）：
//   worldX/worldY        = 格（= heroWorldX/20、heroWorldY/20 同一套）
//   home/spawn/destX/Y   = 像素（= 格×20，与 heroWorldX/heroWorldY 同单位）
//   两者互相换算只差 ×20 / ÷20。
//   配置表里的「角色显示坐标」是 y 从底边起算（信息栏/小地图/lua 口径），
//   由 Anim::CreateNpcsForMap 在 Init 前按 mapTileH - y 翻成这里的顶部起算世界坐标。
float       worldX = 0.0f, worldY = 0.0f;
    float       homeX = 0.0f,  homeY = 0.0f;
    float       spawnX = 0.0f, spawnY = 0.0f;   // 像素（= 格×20）
    float       destX = 0.0f,  destY = 0.0f;    // 像素（= 格×20）
    int         direction = 0;
    std::unique_ptr<HeroAnim> sprite;   // 动画包，由 Anim::CreateCharacter 创建（靠近时才加载）
    bool loaded = false;
    bool loadFailed = false;
    bool visible = true;
    bool walking = false;
    bool flyMode = false;
    std::vector<std::pair<float,float>> path;
    size_t pathIdx = 0;
    float targetX = 0, targetY = 0;
    float wanderTimer = 0.0f;
    // ---- 模拟玩家(Player)的朝向平滑状态 ----
    //   只有假人自己游荡时用：窄道里 A* 的原始路点会一格一格交替「横 / 竖」，
    //   直接拿「到下一路点的向量」当朝向就是每 20px 翻一次向（看着在左右抖）。
    //   NPC / 隐身 / 英雄各自的口径完全不受影响，这里只是给假人存一份低通后的朝向。
    float aiHdgX = 0.0f, aiHdgY = 0.0f;    // 低通后的航向（单位向量）
    float aiFaceX = 0.0f, aiFaceY = 0.0f;  // 已经写进动画的朝向（30° 迟滞的比较基准）
    bool  aiHasFace = false;
    // ---- 组队跟随：本只假人在队伍里的第几节（0=不在队伍，1=英雄那一节不用它填）----
    //   >0 时 UpdateNpc 不跑自己的游荡 AI，位置由跟随逻辑（共享折线 + 弧长落后）驱动
    int      teamSlot = 0;
    unsigned teamJoinAt = 0;         // 并队寻路的上次重算时刻（节流，避免每帧 A*）
    // 并队"卡死"兜底：被墙/目标不可达挡住时，位置会一直不动却还在播跑步。
    //   记录上次「明显靠近队形点」的时刻与距离，超过阈值就瞬移归位（lua 口径：掉队队友直接归位）。
    unsigned followStallAt   = 0;
    float    followStallDist = 0.0f;
    TeamFollow::Follower followSlot; // 本节在共享折线上的进度（teamSlot>0 时由跟随逻辑驱动）

    // ---- 自走队伍（不进队伍、自己成队的假人）：1208 演示用 ----
    //   队长 freeTeamLeader=true，自己按 Player 的游荡 AI 走；队员 freeTeamSlot=1..4，
    //   UpdateNpc 不跑游荡，位置由本队共享折线 + 弧长落后驱动（和英雄跟随同一套模型，互不干扰）
    int  freeTeamId     = 0;         // 队伍编号（0=不属于自走队伍）
    bool freeTeamLeader = false;     // 本只是这支自走队伍的队长
    bool freeTeamFormed = false;     // 队长专用：队员是否已全部走到各自站位（false 时队长原地等）
    int  freeTeamSlot   = 0;         // 队员在队伍里的第几节（1..4）
    TeamFollow::Follower freeFollow; // 本节在自走队伍折线上的进度

    // ---- 伙伴跟随（角色当队长）：伙伴窗口里点「参战」的伙伴，在地图上作为队伍成员跟在角色身后 ----
    //   lua 口径：界面_伙伴.lua 参战 → 角色_招募机器人 → 服务端把机器人当队伍成员，
    //   由 对象/基类/控制.lua:更新 的 队伍 段驱动（按 队伍位置 × 节距 落后跟着队长走）。
    //   本作没有服务端，所以在地图上生成一只同外形的「跟随体」，用 TeamFollow（英雄折线 + 弧长落后）驱动。
    //   partnerSlot>0 时 UpdateNpc 不跑自己的游荡 AI（和 teamSlot / freeTeamSlot 同理）。
    bool partnerFollower     = false; // true = 这是一个「参战伙伴」的跟随体（点它不会换队长）
    int  partnerIndex        = -1;    // 伙伴窗口列表序号（0 起，= lua nid - 1），「休息」时按它精确移除
    int  partnerSlot         = 0;     // 队形节号 1..4
    unsigned partnerJoinAt   = 0;     // 并队 A* 重算时刻（节流，避免每帧寻路）
    TeamFollow::Follower partnerFollow; // 本节在「英雄折线」上的进度
    StealthPhase stealthPhase = StealthPhase::Hidden;
    float stealthTimer = 0.0f;
    int lastTriggerMinute = -1;
    bool stealthForceShown = false;   // GM 面板「神秘仙人」强制显示：边沿检测，关掉时复位回定时空闲

    // ---- 任务怪（lua 服务端 地图:添加NPC 的动态 NPC）----
    //   lua：地图/地图.lua:201 添加NPC（t.动态=true）+ 123 地图:更新 里 v.时间 递减，<=0 就删除
    //   本工程：进图时由 TaskMonster 数据刷出，ttl 秒后自动消失（换图时一并清理）
    bool        isTaskMon = false;
    std::string taskScript;          // 所属任务脚本 scripts/task/打海盗.lua
    float       ttl = 0.0f;          // 剩余存活秒（仅 isTaskMon=true 时有意义）

    // ---- 任务 NPC（lua 任务脚本 map:添加NPC 生成的那只，如 情花）----
    //   非空 = 这只 NPC 属于某条任务，点击要走任务专有对话/菜单（不吃静态台词表）
    std::string questNpc;            // 所属任务名（"日常_情花任务" …）

    SDL_Texture* nameTexture = nullptr;  // 名字纹理缓存
    int nameW = 0, nameH = 0;
    // 转生（0..3）：假人/机器人对象也带这个属性，名字颜色由它决定（RoleNameColorOfReincarn）。
    //   主角走存档的 转生；1208 自走队伍由 SpawnFreeTeam 按序号写死；其余 NPC 保持 0。
    int reincarn = 0;
    // 名字颜色：默认是 lua 地图 NPC 的 (255,255,100)；伙伴跟随体要改成和主角一样
    //   （服务端 角色.lua:448 _名称颜色[转生+1]），由 main.cpp 在生成时写进来。
    SDL_Color nameColor = {255, 255, 100, 255};

    // ---- 同机多开：远端真人玩家（数据来自 PlayerNet 的共享世界表）----
    //   remotePlayer=true 时：不跑 NPC 的 AI，只按远端上报的位置插值移动、
    //   点击不弹对话、换图时由同步逻辑移除。roleId 用来跟 slot 对应。
    bool        remotePlayer = false;
    long long   remoteRoleId = 0;
    int         remoteWalking = 0;
    int         remoteDir8   = -1;   // 远端上报的八方向朝向（-1=还没收到，退化为按插值向量估）
    int         remoteMapId  = 0;                            // 对方此刻所在图号（跟随队长跨图要用）
    float       remoteTargetX = 0.0f, remoteTargetY = 0.0f;   // 目标（格坐标）
    // 远端真人上报速度（格/秒）与上次上报信息：两次上报之间按速度外推，
    // 让远端角色像本地角色一样逐帧连续移动（否则 10/20Hz 位置一跳一跳，跟随者也会抖）
    float       remoteVX = 0.0f, remoteVY = 0.0f;
    float       remoteLastTx = 0.0f, remoteLastTy = 0.0f;
    unsigned    remoteLastMs = 0;
    int         remoteIsTeamLeader = 0;   // 对方是否处于队长状态（多开跟随只允许点队长）
    std::string remoteTitle;              // 对方当前称谓（远端头顶显示，空=无）
    unsigned    remoteBattleId = 0;   // 对方这场战斗的标识（跟随者据此判定「要跟队长一起进战斗」）
    int         remotePetShape = 0;   // 对方参战召唤兽外形（战斗站位用）
    std::string remotePetName;        // 召唤兽名字（战斗里显示在召唤兽脚下）

    NpcInfo() = default;
    // 名字纹理与动画帧纹理都是裸指针，拷贝会二次释放，所以只允许移动
    NpcInfo(const NpcInfo&)            = delete;
    NpcInfo& operator=(const NpcInfo&) = delete;
    NpcInfo(NpcInfo&& o) noexcept;
    NpcInfo& operator=(NpcInfo&& o) noexcept;
    ~NpcInfo();

    void Init(const NpcConfig& cfg);

    // 靠近时才创建动画；返回是否已就绪
    bool EnsureLoaded(SDL_Renderer* renderer, TTF_Font* font);

    void BuildNameTexture(SDL_Renderer* r, TTF_Font* f);
    void ReleaseNameTexture();

    // 远离视野后释放动画/名字纹理，回到附近时由 EnsureLoaded 重新加载。
    // 只清 visual，不动 NPC 的位置/寻路/任务状态。
    void ReleaseVisual();
};
