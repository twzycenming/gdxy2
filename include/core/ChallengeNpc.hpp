#pragma once
// ============================================================================
//  ChallengeNpc -- 11 份「单人挑战 NPC」战斗奖励口径
//
//  lua 时序（以 npc\大唐境内\火德星君.lua 为代表，11 份完全同构）：
//    NPC菜单 里 `玩家:进入战斗('scripts/war/战斗_xxx.lua')` 返回 true
//      → 立刻 self:掉落包(玩家)    ← 是「开战就给」，不是打赢才给
//    掉落包：
//      经验 = 50000 * (玩家.等级 * 0.15)      （= 7500 * 等级）
//      玩家:添加参战召唤兽经验(经验 * 1.5)     （接口内部再 ×1.5 → 兽 2.25 倍）
//      玩家:添加经验(经验)                    （人物 1.0 倍）
//      银子 = 0，无物品
//    每日次数：取活动限制次数(key) 判门槛，超了就 常规提示 后 return。
//
//  lua 原样照抄的两处「怪」：
//    · 火德星君 / 水德星君 / 天王李靖 / 白虎七宿 共用 key「水德星君」→ 四个共用一个计数池；
//    · 门禁用 `>` 而不是 `>=` 的（程咬金/房玄龄/胡敬德/秦琼/长孙无忌）实际每天能拿 2 次；
//    · 李白先发经验、后判 `>10`，且掉落物只在次数 <=10 时判。
// ============================================================================

#include <string>

struct RoleInfo;

namespace ChallengeNpc
{
    struct Def
    {
        const char* war;         // scripts/war/战斗_xxx.lua
        const char* limitKey;    // 活动限制次数 key
        int         blockAt;     // 次数 >= 该值 就停（0 = 不拦）
        bool        expFirst;    // true = 先发经验再判次数（李白）
        bool        bumpWhileUnder10; // true = 次数只在 <=10 时 +1（李白）
        double      summonRate;  // 召唤兽倍率（已含接口内部那层 ×1.5）
    };

    const Def* All(int* outN);
    const Def* FindByWar(const std::string& war);

    // 只做判定，不改计数、不加经验（调用方拿到结果再去 TaskGainExp / ActivityBump）
    struct Result
    {
        bool        matched = false;   // 是不是这 11 份脚本
        bool        allowed = false;   // 是否发经验
        long long   exp = 0;           // 7500 * 等级
        double      summonRate = 1.0;
        std::string limitKey;
        int         used = 0;          // 今日已用次数
        bool        bump = false;      // 本次是否 +1 次
        bool        rollDrop = false;  // 李白：是否走掉落物判定
    };
    Result Eval(RoleInfo& role, const std::string& war);
}
