#include "war/RoleEquipStats.h"
#include "war/SkillData.h"
#include "core/RoleResist.hpp"
#include "utils.hpp"

#include <map>
#include <string>

namespace
{
// 键名统一走 U()，兼容源码 GBK 与存档 UTF-8。
double Get(const std::map<std::string, double>& m, const char* key)
{
    const auto it = m.find(U(key));
    return (it == m.end()) ? 0.0 : it->second;
}

// 装备层累加到已有的天生值（用于 命中/躲闪/致命/狂暴/防御 这些
// RoleComputeResist 只带“装备部分”的项）。
double Add(double base, double add)
{
    return base + add;
}
} // namespace

void ApplyRoleEquipStats(const RoleInfo& role, Unit& u)
{
    if (!role.HasData()) return;

    // RoleComputeResist(const RoleInfo&) 内部顺序：
    //   天生抗性 → 装备抗性（抗风火水雷/抗鬼火/抗震慑/物理吸收等按 75 压顶）
    //   → 人法四抗按种族上限再压一次
    // 因此这里拿到的是“最终抗性/强法”表，直接落到战斗单位即可。
    std::map<std::string, double> vals;
    RoleComputeResist(role, vals);

    // ---- 法术抗性 ----
    u.resist.kangFeng     = Get(vals, "抗风");
    u.resist.kangHuo      = Get(vals, "抗火");
    u.resist.kangShui     = Get(vals, "抗水");
    u.resist.kangLei      = Get(vals, "抗雷");
    u.resist.kangHunLuan  = Get(vals, "抗混乱");
    u.resist.kangFengYin  = Get(vals, "抗封印");
    u.resist.kangHunShui  = Get(vals, "抗昏睡");
    u.resist.kangZhongDu  = Get(vals, "抗中毒");
    u.resist.kangDu       = Get(vals, "抗毒伤害");
    u.resist.kangYiWang   = Get(vals, "抗遗忘");
    u.resist.kangGuiHuo   = Get(vals, "抗鬼火");
    u.resist.kangSanShi   = Get(vals, "抗三尸虫");
    u.resist.kangZhenShe  = Get(vals, "抗震慑");
    u.resist.kangZhenSheHp = Get(vals, "抗震慑气血");
    u.resist.kangZhenSheMp = Get(vals, "抗震慑魔法");
    u.resist.kangWuShuXing = Get(vals, "抗无属性伤害");
    u.resist.kangWuli     = Get(vals, "物理吸收");
    u.resist.kangLianJi   = Get(vals, "抗连击率");
    u.resist.kangZhiMing  = Get(vals, "抗致命几率");
    u.kangFanZhen         = Get(vals, "抗反震");
    u.resist.defense      = Add(u.resist.defense, Get(vals, "防御") + Get(vals, "防御值"));

    // ---- 物理/命中类（RoleComputeResist 对鬼族只含天生躲闪/命中，其余族只含装备）----
    u.hitRate   = Get(vals, "命中率");
    u.dodgeRate = Get(vals, "躲闪率");
    u.comboRate = Add(u.comboRate, Get(vals, "连击率"));
    u.comboCount = Add(u.comboCount, Get(vals, "连击次数"));
    u.fanJiRate = Add(u.fanJiRate, Get(vals, "反击率"));
    u.fanJiCount = Add(u.fanJiCount, Get(vals, "反击次数"));
    // 魔族天生 致命/狂暴 +5 已在 RoleComputeResist 里，直接取总值，避免加两遍
    u.resist.zhiMingRate  = Get(vals, "致命几率");
    u.resist.kuangBaoRate = Get(vals, "狂暴几率");
    u.ignoreDefRate   = Add(u.ignoreDefRate, Get(vals, "忽视防御几率"));
    u.ignoreDefDegree = Add(u.ignoreDefDegree, Get(vals, "忽视防御程度"));
    u.fanZhenRate = Add(u.fanZhenRate, Get(vals, "反震率"));
    u.fanZhenDeg  = Add(u.fanZhenDeg, Get(vals, "反震程度"));
    u.noAttrDmg   = Add(u.noAttrDmg, Get(vals, "无属性伤害"));
    u.qiangKeAdd  = Add(u.qiangKeAdd, Get(vals, "增加强克效果"));

    // ---- 四系仙法强法/忽视/狂暴 ----
    u.magic.amp[SEL_FENG]   = Get(vals, "加强风");
    u.magic.amp[SEL_HUO]    = Get(vals, "加强火");
    u.magic.amp[SEL_SHUI]   = Get(vals, "加强水");
    u.magic.amp[SEL_LEI]    = Get(vals, "加强雷");
    u.magic.amp[SEL_GUIHUO] = Get(vals, "加强鬼火");
    u.magic.pierce[SEL_FENG]   = Get(vals, "忽视抗风");
    u.magic.pierce[SEL_HUO]    = Get(vals, "忽视抗火");
    u.magic.pierce[SEL_SHUI]   = Get(vals, "忽视抗水");
    u.magic.pierce[SEL_LEI]    = Get(vals, "忽视抗雷");
    u.magic.pierce[SEL_GUIHUO] = Get(vals, "忽视抗鬼火");
    u.magic.kbRate[SEL_FENG]   = Get(vals, "风系狂暴几率");
    u.magic.kbRate[SEL_HUO]    = Get(vals, "火系狂暴几率");
    u.magic.kbRate[SEL_SHUI]   = Get(vals, "水系狂暴几率");
    u.magic.kbRate[SEL_LEI]    = Get(vals, "雷系狂暴几率");
    u.magic.kbRate[SEL_GUIHUO] = Get(vals, "鬼火狂暴几率");
    u.magic.kbDeg[SEL_FENG]    = Get(vals, "风系狂暴程度");
    u.magic.kbDeg[SEL_HUO]     = Get(vals, "火系狂暴程度");
    u.magic.kbDeg[SEL_SHUI]    = Get(vals, "水系狂暴程度");
    u.magic.kbDeg[SEL_LEI]     = Get(vals, "雷系狂暴程度");
    u.magic.kbDeg[SEL_GUIHUO]  = Get(vals, "鬼火狂暴程度");

    // ---- 人法控制强法/忽视 ----
    u.magic.ampCtrl[SCTRL_HUNLUAN] = Get(vals, "加强混乱");
    u.magic.ampCtrl[SCTRL_FENGYIN] = Get(vals, "加强封印");
    u.magic.ampCtrl[SCTRL_HUNSHUI] = Get(vals, "加强昏睡");
    u.magic.ampCtrl[SCTRL_YIWANG]  = Get(vals, "加强遗忘");
    u.magic.ampCtrl[SCTRL_ZHONGDU] = Get(vals, "加强毒");
    u.magic.amp[SEL_DU] = Get(vals, "加强毒") + Get(vals, "加强毒伤害");
    u.magic.pierceCtrl[SCTRL_HUNLUAN] = Get(vals, "忽视抗混") + Get(vals, "忽视抗混乱");
    u.magic.pierceCtrl[SCTRL_FENGYIN] = Get(vals, "忽视抗封") + Get(vals, "忽视抗封印");
    u.magic.pierceCtrl[SCTRL_HUNSHUI] = Get(vals, "忽视抗睡") + Get(vals, "忽视抗昏睡");
    u.magic.pierceCtrl[SCTRL_YIWANG]  = Get(vals, "忽视抗遗忘");
    u.magic.pierceCtrl[SCTRL_ZHONGDU] = Get(vals, "忽视抗毒") + Get(vals, "忽视抗中毒");

    // ---- 魔族强法 ----
    u.magic.ampZhenShe     = Get(vals, "加强震慑");
    u.magic.pierceZhenShe  = Get(vals, "忽视抗震慑");
    u.magic.ampAtkSpell    = Get(vals, "加强加攻法术");
    u.magic.ampDefSpell    = Get(vals, "加强加防法术");
    u.magic.ampSpdSpell    = Get(vals, "加强加速法术");

    // ---- 鬼族三尸虫 ----
    u.magic.amp[SEL_SANSHI] = Get(vals, "加强三尸虫");
    u.magic.ampSanShiHeal   = Get(vals, "加强三尸虫回血程度");
    u.magic.kbRate[SEL_SANSHI] = Get(vals, "三尸虫狂暴几率");
    u.magic.kbDeg[SEL_SANSHI]  = Get(vals, "三尸虫狂暴程度");

    Log("[EQUIP] 战斗并入装备属性：抗混%.1f 抗封%.1f 抗睡%.1f 抗毒%.1f 抗遗%.1f 抗鬼火%.1f "
        "抗风%.1f 抗雷%.1f 抗水%.1f 抗火%.1f 物吸%.1f 抗震慑%.1f | "
        "强混%.1f 强封%.1f 强睡%.1f 强毒%.1f 强震慑%.1f 强风%.1f 强雷%.1f 强水%.1f 强火%.1f\n",
        u.resist.kangHunLuan, u.resist.kangFengYin, u.resist.kangHunShui, u.resist.kangZhongDu,
        u.resist.kangYiWang, u.resist.kangGuiHuo,
        u.resist.kangFeng, u.resist.kangLei, u.resist.kangShui, u.resist.kangHuo,
        u.resist.kangWuli, u.resist.kangZhenShe,
        u.magic.ampCtrl[SCTRL_HUNLUAN], u.magic.ampCtrl[SCTRL_FENGYIN],
        u.magic.ampCtrl[SCTRL_HUNSHUI], u.magic.amp[SEL_DU], u.magic.ampZhenShe,
        u.magic.amp[SEL_FENG], u.magic.amp[SEL_LEI], u.magic.amp[SEL_SHUI], u.magic.amp[SEL_HUO]);
}
