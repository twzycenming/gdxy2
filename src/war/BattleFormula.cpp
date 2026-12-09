#include "BattleFormula.h"

// ============================================================================
//  取五行属性(目标)  --  对象.lua:1531
//      五行[金/木/水/火/土] = 目标.抗性[金/木/水/火/土] / 100
// ============================================================================
Wuxing TakeWuxing(const Unit& u)
{
    Wuxing w;
    w.jin  = u.resist.jin  / 100.0;
    w.mu   = u.resist.mu   / 100.0;
    w.shui = u.resist.shui / 100.0;
    w.huo  = u.resist.huo  / 100.0;
    w.tu   = u.resist.tu   / 100.0;
    return w;
}

// ============================================================================
//  取五行强克(目标)  --  对象.lua:1539
// ============================================================================
QiangKe TakeQiangKe(const Unit& u)
{
    QiangKe q;
    const double add = u.qiangKeAdd / 100.0;
    q.jin  = u.resist.qiangKe.jin  / 100.0 + add;
    q.mu   = u.resist.qiangKe.mu   / 100.0 + add;
    q.shui = u.resist.qiangKe.shui / 100.0 + add;
    q.huo  = u.resist.qiangKe.huo  / 100.0 + add;
    q.tu   = u.resist.qiangKe.tu   / 100.0 + add;
    return q;
}

// ============================================================================
//  取五行克制  --  对象.lua:1547
//      金克木 / 木克土 / 水克火 / 火克金 / 土克水
//      被克方向反向累加进挨打方结果，最后 攻击方结果 - 挨打方结果，下限 0
//  Note the Lua code checks "~= nil and ~= 0" for *both* sides before adding,
//  so a zero element contributes nothing (this matters when only one side has
//  an element: that pair is skipped entirely, not multiplied by 0).
// ============================================================================
double TakeWuxingKe(const Wuxing& a, const Wuxing& d)
{
    double att = 0, def = 0;

    if (a.jin != 0) {
        if (d.mu  != 0) att += a.jin * d.mu;
        if (d.huo != 0) def += d.huo * a.jin;
    }
    if (a.mu != 0) {
        if (d.tu  != 0) att += a.mu * d.tu;
        if (d.jin != 0) def += d.jin * a.mu;
    }
    if (a.shui != 0) {
        if (d.huo != 0) att += a.shui * d.huo;
        if (d.tu  != 0) def += d.tu * a.shui;
    }
    if (a.huo != 0) {
        if (d.jin  != 0) att += a.huo * d.jin;
        if (d.shui != 0) def += d.shui * a.huo;
    }
    if (a.tu != 0) {
        if (d.shui != 0) att += a.tu * d.shui;
        if (d.mu   != 0) def += d.mu * a.tu;
    }

    att -= def;
    if (att < 0) att = 0;
    return att;
}

// ============================================================================
//  取强力克系数  --  对象.lua:1597
// ============================================================================
double TakeQiangKeCoef(const QiangKe& qk, const Wuxing& d)
{
    double r = 1;
    if (qk.jin  != 0) r += qk.jin  * d.jin;
    if (qk.mu   != 0) r += qk.mu   * d.mu;
    if (qk.shui != 0) r += qk.shui * d.shui;
    if (qk.huo  != 0) r += qk.huo  * d.huo;
    if (qk.tu   != 0) r += qk.tu   * d.tu;
    return r;
}

// ============================================================================
//  取无属性伤害加成  --  对象.lua:1617
//      only when 攻击方.无属性伤害 > 0 AND the attacker carries any element
//      (note: 攻击方.金/木/水/火/土 are *plain* fields, not 抗性.*)
// ============================================================================
double TakeNoAttrBonus(const Unit& atk, const Unit& def)
{
    double bonus = 1;
    if (atk.noAttrDmg > 0) {
        const Resist& r = atk.resist;
        if (r.jin > 0 || r.mu > 0 || r.shui > 0 || r.huo > 0 || r.tu > 0)
            bonus = bonus + atk.noAttrDmg / 100.0 - def.resist.kangWuShuXing / 100.0;
    }
    return bonus;
}

// ============================================================================
//  物理_生成对象  --  对象.lua:1171..1265
//
//  RNG order (must stay identical):
//    ① 躲避  ② 狂暴  ③ 致命 [+抗致命]  ④ 忽视防御几率  ⑤ 连击  ⑥ 反击(+次数)
//    ⑦ 波动
// ============================================================================
PhysResult PhysGenerate(const Unit& src, const Unit& dst, Rng& rng, int type)
{
    PhysResult r;

    // ① 躲避：math.random(100) <= 躲闪率 - 忽视躲闪率 - 命中率
    if (type != 1 && rng.Roll100() <= (dst.dodgeRate - src.ignoreDodge - src.hitRate)) {
        r.dodge = true;                 // 孩子增益.嗜血狂攻 取消躲避 —— 未实现（无孩子）
        return r;
    }

    // 基础伤害
    double dmg = src.atk * (1.0 + src.atkBonus / 100.0);

    // 五行三连乘
    const Wuxing  aw = TakeWuxing(src);
    const Wuxing  dw = TakeWuxing(dst);
    const QiangKe qk = TakeQiangKe(src);
    dmg = dmg * (1.0 + 0.5 * TakeWuxingKe(aw, dw))
              * TakeQiangKeCoef(qk, dw)
              * TakeNoAttrBonus(src, dst);

    // ②③ 狂暴 / 致命（对象.lua:1121）
    bool kb = (rng.Roll100() <= src.resist.kuangBaoRate);
    bool zm = (rng.Roll100() <= src.resist.zhiMingRate);
    if (zm) {
        if (dst.resist.kangZhiMing >= rng.Roll100())
            zm = false;
    }
    if (kb && zm) {                        // 致命优先，狂暴清掉
        dmg = dmg * 1.5 + dst.hp * 0.1;
        kb = false;
    } else if (kb) {
        dmg = dmg * 1.5 + dst.resist.defense;
    } else if (zm) {
        dmg = dmg * 1.5 + dst.hp * 0.1;
    }

    // 减防，下限 1
    dmg = dmg - dst.resist.defense * (1.0 - src.ignoreDefDegree / 100.0);
    if (dmg < 1) dmg = 1;

    // ④ 物理吸收（服务端：大势锤 buff 会额外叠加 忽视防御程度）
    const double ignoreDeg = src.ignoreDefDegree + src.daShiChui;
    double ignoreEffect;
    if (rng.Roll100() < src.ignoreDefRate || src.daShiChui > 0) {
        ignoreEffect = 1.0 - dst.resist.kangWuli / 100.0 * (1.0 - ignoreDeg / 100.0);
    } else {
        ignoreEffect = 1.0 - dst.resist.kangWuli / 100.0;
    }
    dmg = dmg * ignoreEffect;

    // 初始伤害（对象.lua:1228 t.初始伤害 = 伤害）：在防御/波动之前记下来
    r.initDmg = dmg;

    // 防御指令 ×0.5
    if (dst.defending) dmg = dmg * 0.5;

    // ⑤ 连击
    if (rng.Roll100() <= (src.comboRate - dst.resist.kangLianJi))
        r.combo = (int)src.comboCount;

    // ⑥ 反击（反击类型不再判反击）
    if (type != 1) {
        if (rng.Roll100() <= (dst.fanJiRate - src.ignoreFanJi)) {
            int n = (int)dst.fanJiCount;
            if (n < 1) n = 1;
            r.fanji = rng.Range(1, n);     // math.random(dst.反击次数)
        }
    }

    // ⑦ 波动
    const double wave = (double)rng.Range(925, 1075) / 1000.0;
    dmg = std::floor(dmg * wave);
    if (dmg < 1) dmg = 1;

    r.dmg = dmg;
    r.kb  = kb;
    r.zm  = zm;
    return r;
}

// ============================================================================
//  物理_计算连击  --  对象.lua:1144
//
//      self.连击次数 = self.连击次数 - 1
//      self.初始伤害 = math.floor(self.初始伤害 * 0.75)
//      local 伤害, 狂暴, 致命 = self:物理_计算狂暴致命(dst, self.初始伤害)
//      if dst.指令 == '防御' then 伤害 = 伤害 * 0.5 end
//      self.伤害 = math.floor(伤害)
//
//  RNG 顺序：① 狂暴 ② 致命 ③ 抗致命（对象.lua:1124..1132）
//  注意：连击段不再判躲避、不再判反击、也不再做波动。
// ============================================================================
double PhysComboDamage(const Unit& src, const Unit& dst, Rng& rng, double init,
                       bool* outKb, bool* outZm)
{
    double dmg = std::floor(init * 0.75);

    bool kb = (rng.Roll100() <= src.resist.kuangBaoRate);
    bool zm = (rng.Roll100() <= src.resist.zhiMingRate);
    if (zm) {
        if (dst.resist.kangZhiMing >= rng.Roll100())
            zm = false;
    }
    if (kb && zm) {
        dmg = dmg * 1.5 + dst.hp * 0.1;        // 致命优先，狂暴清掉
        kb = false;
    } else if (kb) {
        dmg = dmg * 1.5 + dst.resist.defense;
    } else if (zm) {
        dmg = dmg * 1.5 + dst.hp * 0.1;
    }

    if (dst.defending) dmg = dmg * 0.5;
    dmg = std::floor(dmg);
    if (dmg < 1) dmg = 1;
    if (outKb) *outKb = kb;
    if (outZm) *outZm = zm;
    return dmg;
}

// ============================================================================
//  法术取伤害  --  skill\龙宫\龙卷雨击.lua
//
//  RNG order:
//    ① 水系狂暴判定（无条件消耗一次）
//    ② 开天辟地（仅当 >0 时消耗）
//  伤害 = (等级+1) * (35.9842 + 1.0387 * 熟练度^0.4)
//         * (1+加强水/100)
//         * (1+忽视抗水/100 + 无视抗性 - 抗性.抗水/100)
//         * 狂暴系数
//         * (1 + 0.5*五行克制)
//         * 强力克系数
//         * 无属性加成
//  护盾（玄冰甲 / 水系吸收）未实现（无孩子）；末尾 <=0 取 1 后 floor
// ============================================================================
double SkillLongJuanYuJi(const Unit& src, const Unit& dst, double prof, Rng& rng, bool* outKb)
{
    const double level = src.level + 1;
    double kbCoef = 1;
    bool   kb     = false;

    // ①
    if (rng.Roll100() < (src.shuiKbRate - dst.shuiRes)) {
        kbCoef = 1.5 + src.shuiKbDeg * 0.01;
        kb = true;
    }

    // ②
    double ignoreRes = 0;
    if (src.kaiTian > 0) {
        if (src.kaiTian >= rng.Roll100())
            ignoreRes = dst.shuiKang / 100.0;
    }

    double dmg = level * (35.9842 + 1.0387 * std::pow(prof, 0.4));

    const Wuxing  aw = TakeWuxing(src);
    const Wuxing  dw = TakeWuxing(dst);
    const QiangKe qk = TakeQiangKe(src);

    dmg = dmg * (1.0 + src.ampShui / 100.0)
              * (1.0 + src.pierceShui / 100.0 + ignoreRes - dst.resist.kangShui / 100.0)
              * kbCoef
              * (1.0 + 0.5 * TakeWuxingKe(aw, dw))
              * TakeQiangKeCoef(qk, dw)
              * TakeNoAttrBonus(src, dst);

    if (dmg <= 0) dmg = 1;
    if (outKb) *outKb = kb;
    return std::floor(dmg);
}
