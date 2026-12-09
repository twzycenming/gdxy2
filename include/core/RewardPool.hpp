#pragma once
// ============================================================================
//  RewardPool -- lua\scripts-Server配置\奖励池.lua 的 C++ 版（数据见 RewardPoolData.inc）
//
//  口径（函数 获取奖励表 / 是否奖励，逐条照抄）：
//    · 转生 1/2/3 时等级先抬到 100/122/142，再和每条 等级限制 比，超的条目剔除
//    · sun = 剩下条目的 几率 之和
//    · sun >= math.random() 才算中；不中返回空
//    · 中了之后：目标权重 = random(0, floor(sun*10000)) / 10000，
//      按表序累加 几率，第一个 >= 目标的就是结果
//    · 道具名为 随机天书/百分比药品/炼化材料 时 lua 会现场替换，单机版保留原名
// ============================================================================

#include <string>

struct RoleInfo;

namespace RewardPool
{
    struct Item
    {
        std::string name;
        int         qty   = 1;
        int         param = 0;
        bool        broadcast = false;
    };

    // lua 是否奖励(编号, 等级, 转生)：没中就返回 false
    bool Roll(int poolId, long long level, int rebirth, Item* out);

    // 抽一次并直接入背包；返回入包结果（空串=成功），未中时 outName 为空
    std::string Grant(long long roleId, int poolId, long long level, int rebirth,
                      std::string* outName, int* outQty);

    // 池里的条目数（自检/调试）
    int RowCount();
    int PoolCount();
}
