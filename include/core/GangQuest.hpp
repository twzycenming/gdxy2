#pragma once
// ============================================================================
//  GangQuest -- 日常_帮派任务（lua\scripts-Server配置\task\日常\日常_帮派任务.lua
//                          + npc\帮派\帮派总管.lua）
//
//  等级 30 起接，单次 30 分钟。十种分类：
//    1 找药材   2 锄草(3 次)  3 抓召唤兽  4 送订单   5 收欠银
//    6 无名侠女 7 暗雷妖怪    8 千里眼/武官 9 找灵植   10 神秘任务(×10 奖励)
//
//  分类骰子（NPC:领取帮派任务，严格照抄）：
//    次数<=1                 → random(3)
//    次数==2                 → 等级>=70 或 转生>=1 ? 8 : random(3)
//    次数 3..5               → (次数==4 且 25% 且 高等级 且 活动次数<=30) ? random(10) : random(6)
//    次数>5                  → (次数==9 且 25% 且 高等级 且 活动次数<=30) ? random(10) : random(4,9)
//    每次领任务：帮派次数 +1（>10 回 1）；活动限制次数('帮派任务') +1；>=30 不给接
// ============================================================================

#include <string>
#include <vector>

struct RoleInfo;

namespace GangQuest
{
extern const char* const kQuest;      // "日常_帮派任务"

struct State
{
    bool        has = false;
    int         cat = 0;              // 分类
    long long   pos = 0;              // 位置是数字时的原值（分类 2 = 剩余次数）
    std::string posText;              // 位置（字符串口径）
    std::string spec;                 // 指定NPC（分类 4）
    long long   expire = 0;           // 时间（os.time 口径）
    long long   nid = 0;
};

bool Load(long long roleId, State& s);
int  Counter(const RoleInfo& role);   // 帮派次数（数据.其它.帮派次数）

// 任务追踪里的详情（lua 任务取详情，含分类 8/4/5 的中间态文案）
std::string DetailText(long long roleId);

enum StartResult
{
    START_OK = 0,
    START_HAS_QUEST,      // 你身上有尚未完成的任务！
    START_LOW_LEVEL,      // 30 级以下
    START_DAILY_LIMIT,    // 活动次数 >= 30
    START_ADD_FAIL
};

// lua NPC:领取帮派任务：骰分类、写位置/指定NPC、发锄头/订单、次数+1、活动次数+1
StartResult Start(RoleInfo& role, long long roleId, std::string* msg);

// lua 任务:任务取消：删锄头/订单 + 删任务
bool Cancel(RoleInfo& role, long long roleId, std::string* msg);

// 完成（lua 任务:完成 → 掉落包）：银子/经验/成就/帮派建设 + 1001/1002 池；删任务
// outPopups（可空）：按 lua 接口逐条回填提示窗口文案
//   添加银子 / 添加经验 / 添加帮派成就 / 添加物品（角色\接口.lua:1119/1468/1525/1383）
bool Complete(RoleInfo& role, long long roleId, std::string* msg,
              std::vector<std::string>* outPopups = nullptr);

// 给予窗口交给帮派总管时调用（分类 1 药材 / 分类 9 灵植）
bool OnNpcGive(RoleInfo& role, long long roleId, const std::string& npcName,
               const std::string& itemName, int qty, std::string* msg);

// 分类 4（订单）/ 5（欠银）与目标 NPC 对话时的推进；返回 true 表示改写了台词
bool OnNpcTalk(RoleInfo& role, long long roleId, const std::string& npcName,
               const std::string& mapName, std::string* talk, int* battleCat = nullptr);

// ---- 战斗（lua 任务:战斗初始化 → 加入敌方 逐格终值）----
//   分类 5 收债 / 6 无名侠女 / 7 暗雷妖怪 / 8 武官：都是 1 只主怪 + 2 只小怪，
//   属性是脚本直接给的终值（气血/魔法/攻击/速度），抗性 金木水火土 各 20。
struct BattleSlot
{
    const char* name;
    int         shape;
    double      hp, mp, atk, spd;
    const char* skill;      // 内联技能名（"" = 没有）
    int         resist;     // 五行抗性（Lua 全 20）
};
// 该分类的敌方编队；返回格数（0 = 该分类不进战斗）
int BattleSlots(int cat, BattleSlot* out, int maxN);
// 战斗脚本 "scripts/task/日常/日常_帮派任务.lua#<分类>" 里的分类；不是帮派任务返回 0
int CategoryOfScript(const std::string& script);
// 战斗胜利（lua 玩家:进入战斗 返回 true 后立刻 完成(玩家) / 给银票）
bool OnBattleWin(RoleInfo& role, long long roleId, int cat, std::string* msg,
                 std::vector<std::string>* outPopups = nullptr);

// ---- 分类 8 千里眼：任务NPC给予(玩家, NPC, cash, items) ----
//   cash >= 1000 且 位置 == 千里眼 → 扣 1000 两 → 生成怪物（挑地图/怪名/30 分钟期限）。
//   坐标由 NpcSpawner::RefreshGangWuguan 在玩家进入那张图时才落地（本工程没服务端地图对象）。
bool OnNpcGiveMoney(RoleInfo& role, long long roleId, const std::string& npcName,
                    long long cash, std::string* msg);
// 本次生成的地图池（lua _地图）
int WuguanMapPool(int* out, int maxN);
// 生成怪物的结果（怪名 / 地图名 / 期限）；给千里眼台词用
bool WuguanInfo(long long roleId, std::string* name, int* mapId, long long* expireAt);

// ---- 分类 7 暗雷：任务特殊暗雷(玩家,地图) → random(100) <= 25 且 位置==地图 → 进战斗 ----
//   命中返回分类 7（调用方按 #7 组编队/开战），否则 0
int AmbushCat(long long roleId, const std::string& mapName);

// 分类 3：交付指定召唤兽（按名字找）
bool HandOverSummon(RoleInfo& role, long long roleId, std::string* msg);

// 分类 2 锄草用：位置-1（返回剩余次数），0 表示这次清完了
long long BumpWeed(long long roleId);

// 奖励数字（自检/提示用）
struct RewardPreview
{
    long long silver = 0;
    long long exp = 0;
    long long achievement = 0;
    bool      drop = true;
    int       pool = 1002;
};
RewardPreview Preview(const RoleInfo& role, int cat, int count, int used);
}
