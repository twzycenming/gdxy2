#pragma once
// ============================================================================
//  PetEgg -- 元气蛋（lua scripts-Server配置\item\道具\元气蛋.lua + 宠物蛋奖励库.lua）
//
//  玩法链路：
//    1) 长安\化生寺\空慈方丈 菜单 3| → 生成物品{名称="元气蛋", 血气={0,100}}
//       （已有则提示「你已经领取过宠物蛋了！」）
//    2) 野外战斗结束（war\野怪.lua:383）→ 背包里有元气蛋就 添加血气：气血 +1
//    3) 气血到达 100 → 自动 物品:使用()：抽一次奖励 + 银子 10 万 + 经验 100 万 + 数量-1
//    4) 右键使用（血气已满时同理；未满则无效果）
//
//  抽奖口径（lua 物品:获取奖励表 / 是否奖励，逻辑逐步照抄）：
//    · 转生 1/2/3 时等级下限抬到 100/122/142 再比 等级限制
//    · 先过滤「等级限制 > 等级」「限制数量 <= 0」的条目，再对剩下的求和 sun
//    · sun >= math.random() → 必得；目标权重 = random(0, floor(sun*10000))/10000，
//      按表顺序累加 几率，第一个 >= 目标的条目就是结果
//    · 限制数量 在 lua 是服务端全局计数；单机版按角色记（角色数据 元气蛋限制_<道具名>）
// ============================================================================

#include <string>

struct RoleInfo;

namespace PetEgg
{
    extern const char* const kItemName;   // "元气蛋"

    struct Info
    {
        bool        owned = false;
        std::string nid;
        int         count = 0;
        int         blood = 0;
        int         max   = 100;
    };

    // 背包里那只蛋的现状（没有就 owned=false）
    Info Status(long long roleId);

    enum ClaimResult
    {
        CLAIM_ALREADY = 0,   // 已经有蛋（lua 提示「你已经领取过宠物蛋了！」）
        CLAIM_GRANTED = 1,   // 新领到
        CLAIM_NO_SLOT = 2    // 背包满
    };
    ClaimResult Claim(long long roleId);

    struct Tick
    {
        bool        owned   = false;  // 身上有蛋
        bool        hatched = false;  // 本次有没有孵化
        int         blood   = 0;
        int         max     = 100;
        bool        gotSummon = false;
        std::string reward;           // 奖励名（召唤兽名 / 道具名）
        std::string note;             // 给聊天框的一行（空=无）
    };

    // 野怪胜利：血气 +1，满了自动孵化（role 会随经验升级而改，调用方负责落库）
    Tick AddBlood(RoleInfo& role, long long roleId);

    // 右键使用 / 血气满时孵化：抽奖 + 银子 10 万 + 经验 100 万 + 数量-1
    Tick Hatch(RoleInfo& role, long long roleId);

    // 单次抽奖（不发放），给自检/调试用；返回命中的道具名（空=没中）
    std::string Roll(long long roleId, long long level, int rebirth);

    // 表里一共多少条
    int RewardCount();
}
