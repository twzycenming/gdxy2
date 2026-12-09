#pragma once
// ============================================================================
//  TaskDaily -- 六个「日常打怪」活动的奖励与轮次计数（lua task\日常\日常_xxx任务.lua）
//
//  lua 范式（抓鬼/鬼王/天庭/修罗/降魔/帮派 完全同构）：
//    生成怪物：v.其它.<xx>次数 = v.其它.<xx>次数 + 1；> 上限 就回 1
//    完成    ：self:掉落包(玩家, 玩家.其它.<xx>次数)
//    掉落包  ：经验 = (基数 + 等级*每级) * (1 + 次数*系数)
//              银子 / 活力 / 队长符（取物品是否存在）
//              等级区间外只给「参战召唤兽经验」（本工程无召唤兽，只提示）
//
//  计数存在角色数据表（lua 玩家.其它.<xx>次数），键名见 Def::counterKey。
// ============================================================================

#include <string>

struct RoleInfo;

namespace TaskDaily
{
    struct Def
    {
        const char* script;        // scripts/task/日常/日常_抓鬼任务.lua（战斗胜利结算按它反查）
        const char* quest;         // 日常_抓鬼任务
        const char* counterKey;    // 抓鬼次数（角色数据键）
        int         counterMax;    // 10（超过回 1）
        int         expFlat;       // 经验基数
        int         expLv;         // 每级经验
        double      expK;          // 次数系数
        int         silverFlat;    // 银子基数
        double      silverK;       // 银子次数系数
        int         silverLv;      // 帮派专用：等级*N
        int         silverPerCount;// 帮派专用：次数*N
        int         huoli;         // 活力
        const char* captainItem;   // 队长专属符（空=无）
        int         levelHigh;     // > 该等级只给召唤兽经验（0=不限）
        int         levelLow;      // < 该等级只给召唤兽经验（0=不限）
        int         expMode;       // 0=通用公式  1=帮派公式
        int         overflowHalf;  // 帮派：活动次数>30 经验减半、银子归零
        const char* guideQuest;    // 引导任务（添加进度用，未移植则跳过）
    };

    const Def* Find(const std::string& quest);
    const Def* FindByScript(const std::string& scriptPath);
    const Def* All(int* outN);

    // 当前轮次（lua 玩家.其它.<xx>次数）
    int Counter(const RoleInfo& role, const Def& d);

    // 生成怪物时：次数 +1，超过上限回 1（只改内存，调用方负责落库）
    int Bump(RoleInfo& role, const Def& d);

    // 战斗胜利结算（lua 掉落包）
    struct Reward
    {
        long long   exp = 0;
        int         silver = 0;
        int         huoli = 0;
        std::string item;         // 队长符名字
        std::string note;         // 提示文案（等级区间外等）
        int         count = 0;    // 本轮次数（第 N 次）
        bool        noRoleExp = false;   // lua 只给召唤兽经验
    };
    Reward Calc(const RoleInfo& role, const Def& d, bool isCaptain);

    // 把「角色数据表」写回存档（计数变更后调用）
    bool Save(const RoleInfo& role, long long roleId);
}
