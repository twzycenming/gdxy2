#pragma once
// ============================================================================
//  NpcCare.hpp -- NPC 的「服务类」动作：客栈住店 / 超级巫医 / 银子与师贡扣减
//
//  原典：
//    · 住店  lua\scripts-Server配置\npc\<城>\<酒店>\酒店老板.lua
//        i=='1' → if 玩家.银子 < 20000 then return "你没有那么多银子" end
//                 玩家:扣除银子(20000); 玩家:住店(); return "你的气血、魔法得到恢复"
//       （部分酒店（贾老板 / 长寿村）不扣银子，直接 住店；价格见 kInnRows）
//      lua 对象\角色\接口.lua:730 接口:住店() = 气血=最大气血、魔法=最大魔法（不含召唤兽）
//
//    · 超级巫医 lua\scripts-Server配置\npc\超级巫医.lua
//        i=='1' 全队：玩家:全队取巫医消耗() → 扣银子 → 玩家:全队超级巫医()
//        i=='2' 全部：玩家:取巫医消耗()   → 扣银子 → 玩家:超级巫医()
//        i=='3' 单只：玩家:取参战召唤兽() → 消耗 = ceil((最大气血-气血)/100 + (最大魔法-魔法)/100
//                                                        + (100-忠诚)*450)
//        lua 对象\召唤\召唤.lua:292 召唤:超级巫医() = 气血/魔法回满、忠诚=100
//        单机版没有队伍（全队 ≡ 自己全部召唤兽）。
//
//    · 扣银/扣师贡
//        银子是「角色」表独立列（lua 也有 存银 列）；改动后同步 RoleInfo.data["银子"] + MoneySignal。
//        师贡在 数据 blob 里，扣法照 lua 角色_扣除师贡：总量 = 师贡 + 银子，先扣师贡、不够补银子。
// ============================================================================

#include <string>

struct RoleInfo;

namespace NpcCare
{
    // ---------- 银子 / 师贡 ----------
    long long SilverOf(long long roleId);
    bool SpendSilver(long long roleId, long long cost, long long* left = nullptr);

    // 扣师贡：先师贡、不够补银子（lua 角色_扣除师贡）。成功后把 师贡/银子 写回 RoleInfo.data
    //   popup = lua 的提示窗口文案（"#Y你扣除了<n>师贡"），可为空
    bool SpendShiGong(RoleInfo& role, long long n, std::string* popup = nullptr);

    // ---------- 客栈 ----------
    bool IsInn(const std::string& script);     // 是不是「住店」型酒店老板
    int  InnPrice(const std::string& script);  // 20000 / 0（免费店）

    // 玩家:住店()：气血/魔法 回满并落库（不改召唤兽）
    bool InnRest(RoleInfo& role, long long roleId, std::string* err = nullptr);

    // ---------- 钱庄（lua 对象\角色\物品.lua:496-508 / 接口.lua:105 存款操作）----------
    //   存款：银子 -n、存银 +n（客户端先判 银子<n → "你逗我玩呢,去去去!"）
    //   取款：存银 -n、银子 +n（存银<n → "你的存银不足,取款失败！"）
    long long StoredSilver(long long roleId);                 // 存银 列
    bool DepositSilver(long long roleId, long long n,
                       long long* leftCash = nullptr, long long* leftBank = nullptr);
    bool WithdrawSilver(long long roleId, long long n,
                        long long* leftCash = nullptr, long long* leftBank = nullptr);

    // ---------- 超级巫医 ----------
    bool HasActiveSummon(long long roleId);
    // 消耗 = Σ ceil((最大气血-气血)/100 + (最大魔法-魔法)/100 + (100-忠诚)*450)
    //   onlyActive=true 只算参战那只
    long long HealerCost(long long roleId, bool onlyActive, int* count = nullptr);
    // 回满（气血/魔法/忠诚）并落库，返回治好的只数
    int HealSummons(long long roleId, bool onlyActive);
} // namespace NpcCare
