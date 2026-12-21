#pragma once
// ==================== 统一的动画创建接口 ====================
// 主程序不再自己拼 WDF 路径 / 文件路径 / LoadFromMemory，
// 所有动画对象统一从这里创建，用法和 Image::CreateFromFile 一致。
#include <SDL2/SDL.h>
#include <memory>
#include <string>
#include <vector>
#include "Was.h"
#include "HeroAnim.h"
#include "NpcInfo.h"

// ==================== 战斗出场单位（只借用动画指针，不拥有） ====================
struct BattleActor {
    HeroAnim*   sprite;
    std::string name;
    int         speed = 0;
    bool        alive = true;
};

// ==================== 战斗敌人（各自拥有一个完整角色动画包） ====================
struct BattleEnemy {
    int                       charId = 0;
    uint32_t                  dyeColor = 0;   // 0=不染色；召唤兽传存档 染色
    std::unique_ptr<HeroAnim> sprite;
    bool                      loaded = false;
    bool                      failed = false;
};

namespace Anim {

// ① 散装单段动画。source 支持三种写法（规则与 Image::CreateFromFile 相同）：
//     "assets\\C0570C07.was"      本地 .was 文件
//     "0x533CBF37"                WDF 资源哈希
//     "char\\0019\\defend.tcp"    WDF 内部路径
//   失败返回 nullptr。
std::unique_ptr<Was> Create(SDL_Renderer* renderer, const char* source);

// ② 角色动画包（run/walk/stand 立即可用，战斗动作按需预载）
//    standOnly=true 时只载 stand：给地图上的静态 NPC / 活动怪用，减少进图/走路时的同步加载成本。
//    direction 传入朝向：站姿共享缓存按 charId + direction 复用，同外形同朝向只读一次 stand.tcp。
std::unique_ptr<HeroAnim> CreateCharacter(SDL_Renderer* renderer, int charId, bool standOnly = false, int direction = 0, uint32_t dye = 0);

// ③ 地图 NPC 名单（只建配置，动画等玩家靠近时才加载）
//   mapId = lua 的地图编号（1208 东海渔村等）；数据来自 data/npc.lua 全量表，
//   坐标是 lua 的 20px 格，本工程 tile 同为 20px，可直接用，无需换算。
//   lua 的做法：__沙盒 按 mid 从 data/npc.lua 过滤后 地图:加载NPC(list)
std::vector<NpcInfo> CreateNpcsForMap(int mapId, int mapTileH = 0);
std::vector<NpcInfo> CreateNpcs();   // = CreateNpcsForMap(1208)，兼容旧调用

// 地图 NPC 坐标覆盖（assets/data/npc_pos.ini）
//   NpcMapData.dat 是加密+签名的只读表，运行时不能直接改它；这里保存可写的覆盖表，
//   CreateNpcsForMap / GetMiniMapNpcs / AllNpcEntries 读取时自动套用。
//   tableIndex = kNpcMapTable 的全局行索引（NpcInfo::mapNpcIndex）；
//   x / bottomY = lua npc.lua 的格坐标口径（x 从左边起，bottomY 从地图底边起，20px 一格）。
bool SaveNpcPositionOverride(int mapId, int tableIndex, const std::string& name,
                             int x, int bottomY, std::string* err = nullptr);

// 自检：导出整张 NPC 表（地图号/名称/格x/格y/脚本），供 GDXY2_NPCDUMPALL 打印
struct NpcTableRow { int mapId; std::string name; int x; int y; std::string script; };
std::vector<NpcTableRow> AllNpcEntries();

// 小地图 NPC 标记（lua 角色_小地图：遍历固定NPC，带回 名称/分类/x/y）
//   tileY 已换算成「顶部起算」，和 minimap 缩略图/主角点同一口径。
struct MiniMapNpcMark
{
    std::string name;
    std::string category;   // 普通/任务/商业/传送
    float tileX = 0.0f;
    float tileY = 0.0f;
};
std::vector<MiniMapNpcMark> GetMiniMapNpcs(int mapId, int mapTileH);

// ④ 战斗敌人名单（默认 10 个，charId 从 12 起）
std::vector<BattleEnemy> CreateBattleEnemies(int count = 10, int firstCharId = 12);

// ⑤ 战斗出场顺序表
std::vector<BattleActor> CreateBattleActors(HeroAnim* hero,
                                            const std::vector<BattleEnemy>& enemies);

// ⑥ 逐帧预载敌人动画；返回 true 表示全部就绪
bool LoadBattleEnemiesStep(SDL_Renderer* renderer,
                           std::vector<BattleEnemy>& enemies,
                           int& cursor);

} // namespace Anim
