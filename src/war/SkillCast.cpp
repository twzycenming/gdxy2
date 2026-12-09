#include "SkillCast.h"

#include <cmath>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include "utils.hpp"

// ---------------------------------------------------------------------------
//  1999 初始化.lua:44-140 三个辅助函数（原样移植）
//    取五行属性     抗性.金/木/水/火/土 / 100
//    取五行强克     抗性.强力克X / 100 + 增加强克效果 / 100
//    取五行克制     金克木、木克土、水克火、火克金、土克水（只算"我克他"，不减被克）
// ---------------------------------------------------------------------------
static void WuxingOf(Unit& u, double out[5])
{
    out[0] = u.resist.jin / 100;
    out[1] = u.resist.mu  / 100;
    out[2] = u.resist.shui / 100;
    out[3] = u.resist.huo / 100;
    out[4] = u.resist.tu  / 100;
}

double WuxingKe(Unit& a, Unit& b)
{
    double A[5], B[5];
    WuxingOf(a, A);
    WuxingOf(b, B);
    double pos = 0, neg = 0;
    if (A[0] != 0) { if (B[1] != 0) pos += A[0] * B[1]; if (B[3] != 0) neg += B[3] * A[0]; }  // 金克木 / 火克金
    if (A[1] != 0) { if (B[4] != 0) pos += A[1] * B[4]; if (B[0] != 0) neg += B[0] * A[1]; }  // 木克土 / 金克木
    if (A[2] != 0) { if (B[3] != 0) pos += A[2] * B[3]; if (B[4] != 0) neg += B[4] * A[2]; }  // 水克火 / 土克水
    if (A[3] != 0) { if (B[0] != 0) pos += A[3] * B[0]; if (B[2] != 0) neg += B[2] * A[3]; }  // 火克金 / 水克火
    if (A[4] != 0) { if (B[2] != 0) pos += A[4] * B[2]; if (B[1] != 0) neg += B[1] * A[4]; }  // 土克水 / 木克土
    double r = pos - neg;
    return r < 0 ? 0 : r;
}

double QiangKeCoeff(Unit& a, Unit& b)
{
    double B[5];
    WuxingOf(b, B);
    const double add = a.qiangKeAdd / 100;
    double r = 1;
    r += (a.resist.qiangKe.jin  / 100 + add) * B[0];
    r += (a.resist.qiangKe.mu   / 100 + add) * B[1];
    r += (a.resist.qiangKe.shui / 100 + add) * B[2];
    r += (a.resist.qiangKe.huo  / 100 + add) * B[3];
    r += (a.resist.qiangKe.tu   / 100 + add) * B[4];
    return r;
}

double NoAttrBonus(Unit& a, Unit& b)
{
    // 服务端 对象.lua:1617-1624：
    //   if 攻击方.无属性伤害 > 0 then
    //       if 攻击方.金>0 or 攻击方.木>0 or 攻击方.水>0 or 攻击方.火>0 or 攻击方.土>0 then
    //           加成 = 加成 + 攻击方.无属性伤害/100 - 挨打方.抗无属性伤害/100
    // 判的是【攻击方】带五行（不是挨打方）。原来这里写成"挨打方五行全 0"是反的，
    // 与 BattleFormula.cpp:90-99 的物攻口径也不一致。
    double bonus = 1;
    if (a.noAttrDmg > 0
        && (a.resist.jin > 0 || a.resist.mu > 0 || a.resist.shui > 0
            || a.resist.huo > 0 || a.resist.tu > 0))
        bonus = bonus + a.noAttrDmg / 100 - b.resist.kangWuShuXing / 100;
    return bonus;
}

// 挨打方 抗X（服务端 抗性.抗水 …；毒/三尸虫是另一套字段）
static double KangOf(Unit& u, int elem)
{
    switch (elem)
    {
    case SEL_SHUI:    return u.resist.kangShui;
    case SEL_HUO:     return u.resist.kangHuo;
    case SEL_LEI:     return u.resist.kangLei;
    case SEL_FENG:    return u.resist.kangFeng;
    case SEL_GUIHUO:  return u.resist.kangGuiHuo;
    case SEL_SANSHI:  return u.resist.kangSanShi;
    case SEL_DU:      return u.resist.kangDu;
    default:         return 0;
    }
}

// 孩子增益护盾（服务端 挨打方.孩子增益.水系吸收/玄冰甲 …）
static double ShieldFor(Unit& u, int elem, double dmg)
{
    double* s = 0;
    switch (elem)
    {
    case SEL_SHUI:   s = &u.shieldShui;   break;
    case SEL_HUO:    s = &u.shieldHuo;    break;
    case SEL_LEI:    s = &u.shieldLei;    break;
    case SEL_FENG:   s = &u.shieldFeng;   break;
    case SEL_GUIHUO: s = &u.shieldGuiHuo; break;
    default: return dmg;
    }
    if (!s || *s <= 0) return dmg;
    if (*s >= dmg) { *s -= dmg; return 0; }
    dmg -= *s;
    *s = 0;
    return dmg;
}

// ---------------------------------------------------------------------------
//  伤害四家族
// ---------------------------------------------------------------------------
static SkillResult CastXianFa(const SkillDef* s, Unit& src, Unit& dst, double prof, Rng& rng)
{
    SkillResult r;
    const int e = s->elem;
    const double lvl = src.level + 1;

    double dmg = lvl * (s->a + s->b * std::pow(prof, 0.4));

    // 狂暴：rng < 攻击方.X系狂暴几率 - 挨打方.抗X法狂暴率
    const double kbRate = src.magic.kbRate[e] - dst.magic.resKb[e];
    double kb = 1;
    if (rng.Roll100() < kbRate) {
        kb = 1.5 + src.magic.kbDeg[e] * 0.01;
        r.kuangBao = true;
    }

    // 开天辟地（内丹）：按概率把 抗X 整个无视掉
    double wuShi = 0;
    if (src.openTian > 0 && src.openTian >= rng.Roll100())
        wuShi = KangOf(dst, e) / 100;

    const double kang = KangOf(dst, e) / 100;
    dmg = dmg * (1 + src.magic.amp[e] / 100)
              * (1 + src.magic.pierce[e] / 100 + wuShi - kang)
              * kb
              * (1 + 0.5 * WuxingKe(src, dst))
              * QiangKeCoeff(src, dst)
              * NoAttrBonus(src, dst);

    dmg = ShieldFor(dst, e, dmg);
    if (dmg <= 0) dmg = 1;
    r.dmg = std::floor(dmg + 1e-6);
    return r;
}

static SkillResult CastDu(const SkillDef* s, Unit& src, Unit& dst, double prof, Rng& rng)
{
    (void)rng;
    SkillResult r;
    const double lvl = src.level;
    double dmg = lvl / 100.0 * (((std::pow(prof, 0.4)) - (std::pow(prof, 0.005) - 1)) * s->c)
               + (lvl * 60 - 1);
    dmg = (src.magic.amp[SEL_DU] / 100 * 1.15 + 1)
        * (((1 + WuxingKe(src, dst) * 0.5) * (QiangKeCoeff(src, dst) * 0.5 * 0.4 + 1) - 1) * 0.7 + 1)
        * dmg * 0.8 * NoAttrBonus(src, dst)
        - dst.resist.kangDu;
    if (dmg <= 0) dmg = 1;
    r.dmg = std::floor(dmg + 1e-6);
    return r;
}

static SkillResult CastSanShi(const SkillDef* s, Unit& src, Unit& dst, double prof, Rng& rng)
{
    SkillResult r;
    const double lvl = src.level + 1;
    double dmg = lvl * s->a + prof * s->b + src.magic.amp[SEL_SANSHI];

    double kb = 1;
    if (rng.Roll100() < src.magic.kbRate[SEL_SANSHI]) {
        kb = 1.5 + src.magic.kbDeg[SEL_SANSHI] * 0.01;
        r.kuangBao = true;
    }

    dmg = (dmg - dst.resist.kangSanShi) * kb
        * (1 + 0.5 * WuxingKe(src, dst))
        * QiangKeCoeff(src, dst)
        * NoAttrBonus(src, dst);

    if (dmg <= 0) dmg = 1;
    r.dmg = std::floor(dmg + 1e-6);

    // 法术施放后：回复 = floor(吸血值 * (2.8 + 加强三尸虫回血程度*0.01))
    if (s->selfHeal > 0)
        r.selfHeal = std::floor(r.dmg * (s->selfHeal + src.magic.ampSanShiHeal * 0.01));
    return r;
}

// 扣蓝基数：服务端 5 个震慑脚本各不相同（skill\地府\*.lua: 扣蓝 = X + Y*p^0.35）
//   夺命勾魂 0.02 / 追神摄魄 0.03 / 魔音摄心 0.04 / 销魂蚀骨 0.05 / 阎罗追命 0.06
// 表里 c 只存了斜率 Y，基数 X 在这里按名字补。
static double ZhenSheMpBase(const SkillDef* s)
{
    if (!s || !s->name) return 0.02;
    if (std::strcmp(s->name, "夺命勾魂") == 0) return 0.02;
    if (std::strcmp(s->name, "追神摄魄") == 0) return 0.03;
    if (std::strcmp(s->name, "魔音摄心") == 0) return 0.04;
    if (std::strcmp(s->name, "销魂蚀骨") == 0) return 0.05;
    if (std::strcmp(s->name, "阎罗追命") == 0) return 0.06;
    return 0.03;
}

static SkillResult CastZhenShe(const SkillDef* s, Unit& src, Unit& dst, double prof, Rng& rng)
{
    (void)rng;
    SkillResult r;
    const double p = std::pow(prof, 0.35);
    const double zhenRate = s->a + s->b * p;

    // 服务端 5 个震慑脚本均有 "if 震慑 > 挨打方.最大气血*0.5 then 震慑 = 最大气血*0.5"，
    // 这个上限是对的，保留。
    double zhen = (dst.hp * (zhenRate - dst.resist.kangZhenShe / 100 + src.magic.pierceZhenShe / 100)
                   * (1 + 0.5 * WuxingKe(src, dst))
                   * QiangKeCoeff(src, dst)
                   * NoAttrBonus(src, dst)
                   * (1 + src.magic.ampZhenShe / 100)
                   + src.level * 3)
                * (1 - dst.resist.kangZhenSheHp / 100);

    if (zhen > dst.maxHp * 0.5) zhen = dst.maxHp * 0.5;
    if (zhen < 1) zhen = 1;
    r.dmg = std::floor(zhen + 1e-6);

    // 扣蓝 = (挨打方.魔法 * (X + Y*p^0.35) * (1+加强震慑/100) + 攻击方.等级*3) * (1-抗震慑魔法/100)
    double mp = (dst.mp * (ZhenSheMpBase(s) + s->c * p) * (1 + src.magic.ampZhenShe / 100)
                 + src.level * 3) * (1 - dst.resist.kangZhenSheMp / 100);
    r.mpDrain = std::floor(mp + 1e-6);
    return r;
}

SkillResult SkillCastDamage(const SkillDef* s, Unit& src, Unit& dst, double prof, Rng& rng)
{
    if (!s) return SkillResult();
    switch (s->family)
    {
    case SKF_XIANFA:  return CastXianFa(s, src, dst, prof, rng);
    case SKF_DU:      return CastDu(s, src, dst, prof, rng);
    case SKF_SANSHI:  return CastSanShi(s, src, dst, prof, rng);
    case SKF_ZHENSHE: return CastZhenShe(s, src, dst, prof, rng);
    case SKF_HDIE: {                     // 化蝶：伤害 = 施法者当前气血 * a/100
        SkillResult r;
        r.dmg = std::floor(src.hp * s->a / 100.0 + 1e-6);
        if (r.dmg < 1) r.dmg = 1;
        return r; }
    default:          return SkillResult();
    }
}

// ---------------------------------------------------------------------------
//  命中率：控制类
//    (服务端) 基础命中率 = A + B*熟练度^0.3
//             命中率 = (基础 + 忽视抗X - 抗X) * (1 + 加强X/100)
// ---------------------------------------------------------------------------
static double CtrlResist(Unit& u, int ctrl)
{
    switch (ctrl) {
    case SCTRL_HUNLUAN: return u.resist.kangHunLuan;
    case SCTRL_FENGYIN: return u.resist.kangFengYin;
    case SCTRL_HUNSHUI: return u.resist.kangHunShui;
    case SCTRL_YIWANG:  return u.resist.kangYiWang;
    case SCTRL_ZHONGDU: return u.resist.kangZhongDu;
    default:         return 0;
    }
}

double ControlChance(Unit& src, Unit& dst, const SkillDef* s, double prof)
{
    if (!s) return 0;
    const double base = s->ctrlA + s->ctrlB * std::pow(prof, 0.3);
    const int c = s->ctrl ? s->ctrl : 1;
    double p = (base + src.magic.pierceCtrl[c] - CtrlResist(dst, c)) * (1 + src.magic.ampCtrl[c] / 100);
    return p;
}

double PoisonChance(Unit& src, Unit& dst, const SkillDef* s, double prof)
{
    (void)prof;
    // 服务端 取是否中毒 的"基础命中率"不是一个常数：每个毒技脚本各写一个
    //   蛇蝎美人 60 / 断肠烈散 65 / 鹤顶红粉 95 / 万毒攻心 85 / 追魂迷香 75
    // 原来这里写死 60，其它 4 个毒技的命中率就全错了。
    double base = 60.0;
    if (s && s->name) {
        static const struct { const char* n; double v; } kPoisonBase[] = {
            { "蛇蝎美人", 60.0 }, { "断肠烈散", 65.0 }, { "鹤顶红粉", 95.0 },
            { "万毒攻心", 85.0 }, { "追魂迷香", 75.0 },
        };
        for (size_t i = 0; i < sizeof(kPoisonBase) / sizeof(kPoisonBase[0]); ++i)
            if (std::strcmp(s->name, kPoisonBase[i].n) == 0) { base = kPoisonBase[i].v; break; }
    }
    double p = (base + src.magic.pierceCtrl[SCTRL_ZHONGDU] - dst.resist.kangZhongDu)
             * (1 + src.magic.ampCtrl[SCTRL_ZHONGDU] / 100);
    return p;
}

// ---------------------------------------------------------------------------
//  状态 / 增益：计算数值（服务端 法术取BUFF效果 的各组公式）
// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
//  加攻 / 加速技能的 6 档熟练度链（服务端每个脚本都是
//     >=25000 / >=20000 / >=15000 / >=10000 / >=5000 / else 六段 if 链）
//  SkillData.cpp 的 curve 只有 4 格，生成脚本把最高两档各复制了一遍
//  （25000,25000,20000,20000），于是 熟练度 < 20000 时一档都匹配不上 → 加成恒为 0。
//  这里照 lua 原样补一份（阈值从高到低，最后一档阈值 0 = else 分支），
//  斜率是"每点熟练度"的值（lua 里 *系数/100 已经折算进来）。
//  对应脚本：skill/魔王寨/{妖之魔力,力神复苏,狮王之怒,兽王神力,魔神附身}.lua
//            skill/狮驼岭/{魔之飞步,急速之魔,魔神飞舞,天外飞魔,乾坤借速}.lua
// ---------------------------------------------------------------------------
namespace {
struct TierChain
{
    int    id;
    double thr[6];
    double base[6];
    double slope[6];
};
static const TierChain kTierChains[] = {
    // 妖之魔力：命中率 5
    { 1001, { 25000, 20000, 15000, 10000, 5000, 0 },
            { 0.48,  0.44,  0.39,  0.33,  0.26, 0.18 },
            { 0.0,   0.000008, 0.000010, 0.000012, 0.000014, 0.000030 } },
    // 力神复苏 / 狮王之怒：命中率 10
    { 1002, { 25000, 20000, 15000, 10000, 5000, 0 },
            { 0.655, 0.624, 0.587, 0.542, 0.476, 0.252 },
            { 0.000005, 0.0000062, 0.0000074, 0.000009, 0.0000132, 0.0000448 } },
    { 1003, { 25000, 20000, 15000, 10000, 5000, 0 },
            { 0.655, 0.624, 0.587, 0.542, 0.476, 0.252 },
            { 0.000005, 0.0000062, 0.0000074, 0.000009, 0.0000132, 0.0000448 } },
    // 兽王神力 / 魔神附身：命中率 15
    { 1004, { 25000, 20000, 15000, 10000, 5000, 0 },
            { 0.819, 0.78,  0.734, 0.677, 0.596, 0.30 },
            { 0.0000062, 0.0000078, 0.0000092, 0.0000114, 0.0000162, 0.0000592 } },
    { 1005, { 25000, 20000, 15000, 10000, 5000, 0 },
            { 0.819, 0.78,  0.734, 0.677, 0.596, 0.30 },
            { 0.0000062, 0.0000078, 0.0000092, 0.0000114, 0.0000162, 0.0000592 } },
    // 魔之飞步：不是分段表，脚本直接写 速度加成 = 熟练度/100*0.00028 + 0.05
    { 1101, { 0, 0, 0, 0, 0, 0 },
            { 0.05, 0.05, 0.05, 0.05, 0.05, 0.05 },
            { 0.0000028, 0.0000028, 0.0000028, 0.0000028, 0.0000028, 0.0000028 } },
    // 急速之魔 / 魔神飞舞
    { 1102, { 25000, 20000, 15000, 10000, 5000, 0 },
            { 0.166, 0.159, 0.151, 0.140, 0.124, 0.05 },
            { 0.0,     0.0000014, 0.0000016, 0.0000022, 0.0000032, 0.0000148 } },
    { 1103, { 25000, 20000, 15000, 10000, 5000, 0 },
            { 0.166, 0.159, 0.151, 0.140, 0.124, 0.05 },
            { 0.0,     0.0000014, 0.0000016, 0.0000022, 0.0000032, 0.0000148 } },
    // 天外飞魔 / 乾坤借速
    { 1104, { 25000, 20000, 15000, 10000, 5000, 0 },
            { 0.206, 0.199, 0.191, 0.180, 0.164, 0.08 },
            { 0.0,     0.0000014, 0.0000016, 0.0000022, 0.0000032, 0.0000168 } },
    { 1105, { 25000, 20000, 15000, 10000, 5000, 0 },
            { 0.206, 0.199, 0.191, 0.180, 0.164, 0.08 },
            { 0.0,     0.0000014, 0.0000016, 0.0000022, 0.0000032, 0.0000168 } },
};
} // namespace

static double CurveValue(const SkillDef* s, double prof)
{
    // 1) 先查照 lua 补的 6 档链（加攻/加速那 10 个技能）
    for (size_t k = 0; k < sizeof(kTierChains) / sizeof(kTierChains[0]); ++k)
    {
        if (kTierChains[k].id != s->id) continue;
        const TierChain& t = kTierChains[k];
        for (int i = 0; i < 6; ++i)
            if (prof >= t.thr[i])
                return t.base[i] + (prof - t.thr[i]) * t.slope[i];
        return t.base[5];
    }
    // 2) 其余技能照 SkillData.cpp 的 4 档表
    for (int i = 0; i < s->curveCount; ++i)
        if (prof >= s->curve[i].thr)
            return s->curve[i].base + (prof - s->curve[i].thr) * s->curve[i].slope;
    return 0;
}

bool SkillCastState(const SkillDef* s, Unit& src, Unit& dst, double prof, Rng& rng, BuffInst* out)
{
    if (!s || !out) return false;
    BuffInst b;
    b.skillId = s->id;
    b.buffId  = s->buffId;
    b.name    = s->buffName;
    b.rounds  = SkillRounds(s, prof);
    b.ctrl    = s->ctrl;
    b.eff     = s->eff;

    // 控制/中毒：先过命中率
    if (s->ctrl) {
        const double chance = (s->ctrl == SCTRL_ZHONGDU)
                            ? PoisonChance(src, dst, s, prof)
                            : ControlChance(src, dst, s, prof);
        if (rng.Roll100() > chance) {
            Log("[SKILL] %s 命中失败 chance=%.1f\n", s->name, chance);
            return false;
        }
        // 服务端各法术脚本都写 b.挣脱率 = 100 - 几率（混乱/封印/昏睡/遗忘/毒 全都有），
        // BUFF回合开始 掷 math.random(100) < 挣脱率 就 self:删除()。
        // 命中率超过 100 时 挣脱率 为负 —— Lua 里同样恒不成立，等价于永不挣脱。
        b.escape = 100.0 - chance;
        if (b.escape < 0)   b.escape = 0;
        if (b.escape > 100) b.escape = 100;
        if (s->ctrl == SCTRL_ZHONGDU) {
            // 服务端 中毒 BUFF：毒伤害 = 法术取伤害 的【全额】，不是 30%
            //   回合开始 结算一次、之后每回合 ×0.75
            SkillResult dr = SkillCastDamage(s, src, dst, prof, rng);
            b.dotDmg = dr.dmg;
            b.effV[4] = dr.dmg;
        }
    }

    switch (s->eff)
    {
    case SEFF_ATK:
        b.effV[0] = std::floor(dst.atk * CurveValue(s, prof) * (1 + src.magic.ampAtkSpell * 0.01));
        b.effV[1] = s->effV[0];                       // 命中率
        break;
    case SEFF_SPD:
        b.effV[0] = std::floor(dst.speed * CurveValue(s, prof) * (1 + src.magic.ampSpdSpell * 0.01));
        break;
    case SEFF_DEF: {
        double fa = CurveValue(s, prof) * (1 + src.magic.ampDefSpell / 100);
        double ren = s->effV[0] + prof * s->effV[1];
        b.effV[0] = std::floor(fa);                    // 四系抗 + 物理吸收
        b.effV[1] = std::floor(ren);                   // 人法抗
        break; }
    case SEFF_STRONG:
        b.effV[0] = s->effV[0];   // 狂暴几率
        b.effV[1] = s->effV[1];   // 命中率
        b.effV[2] = s->effV[2];   // 致命几率
        break;
    case SEFF_SLOW:
        b.effV[0] = std::floor(dst.speed * s->effV[0]);
        break;
    case SEFF_RESDOWN:
        b.effV[0] = s->effV[0];   // 法抗
        b.effV[1] = s->effV[1];   // 人抗
        break;
    case SEFF_FRUIT:
        b.effV[0] = s->effV[0];
        b.effV[1] = s->effV[1];
        b.effV[2] = s->effV[2];
        b.effV[3] = s->effV[3];
        break;
    case SEFF_PERROUND:
        b.effV[0] = s->effV[0];
        break;
    case SEFF_DASHI:                     // 大势锤：忽视防御程度加成
        b.effV[0] = s->effV[0];
        break;
    case SEFF_CLEAR:                     // 大手印：解除封印异常，瞬时生效
        b.effV[0] = s->effV[0];
        b.rounds  = 0;
        break;
    default:
        break;
    }

    *out = b;
    return true;
}

void ApplyBuffStats(Unit& u, const BuffInst& b)
{
    switch (b.eff)
    {
    case SEFF_ATK:
        u.atk += b.effV[0];
        u.hitRate += b.effV[1];
        break;
    case SEFF_SPD:
        u.speed += b.effV[0];
        break;
    case SEFF_DEF:
        u.resist.kangShui += b.effV[0];
        u.resist.kangHuo  += b.effV[0];
        u.resist.kangLei  += b.effV[0];
        u.resist.kangFeng += b.effV[0];
        u.resist.kangWuli += b.effV[0];
        u.resist.kangHunLuan += b.effV[1];
        u.resist.kangFengYin += b.effV[1];
        u.resist.kangHunShui += b.effV[1];
        u.resist.kangZhongDu += b.effV[1];
        break;
    case SEFF_STRONG:
        u.resist.kuangBaoRate += b.effV[0];
        u.hitRate += b.effV[1];
        u.resist.zhiMingRate += b.effV[2];
        break;
    case SEFF_SLOW:
        u.speed -= b.effV[0];
        break;
    case SEFF_RESDOWN:
        u.resist.kangShui -= b.effV[0];
        u.resist.kangHuo  -= b.effV[0];
        u.resist.kangLei  -= b.effV[0];
        u.resist.kangFeng -= b.effV[0];
        u.resist.kangWuli -= b.effV[0];
        u.resist.kangHunLuan -= b.effV[1];
        u.resist.kangFengYin -= b.effV[1];
        u.resist.kangHunShui -= b.effV[1];
        u.resist.kangZhongDu -= b.effV[1];
        break;
    case SEFF_FRUIT:
        u.resist.kangZhenShe -= b.effV[0];
        u.resist.kangYiWang -= b.effV[1];
        u.resist.kangGuiHuo -= b.effV[2];
        u.resist.kangSanShi -= b.effV[3];
        break;
    case SEFF_DASHI:
        u.daShiChui += b.effV[0];
        break;
    default:
        break;
    }
}

void RevertBuffStats(Unit& u, const BuffInst& b)
{
    switch (b.eff)
    {
    case SEFF_ATK:
        u.atk -= b.effV[0];
        u.hitRate -= b.effV[1];
        break;
    case SEFF_SPD:
        u.speed -= b.effV[0];
        break;
    case SEFF_DEF:
        u.resist.kangShui -= b.effV[0];
        u.resist.kangHuo  -= b.effV[0];
        u.resist.kangLei  -= b.effV[0];
        u.resist.kangFeng -= b.effV[0];
        u.resist.kangWuli -= b.effV[0];
        u.resist.kangHunLuan -= b.effV[1];
        u.resist.kangFengYin -= b.effV[1];
        u.resist.kangHunShui -= b.effV[1];
        u.resist.kangZhongDu -= b.effV[1];
        break;
    case SEFF_STRONG:
        u.resist.kuangBaoRate -= b.effV[0];
        u.hitRate -= b.effV[1];
        u.resist.zhiMingRate -= b.effV[2];
        break;
    case SEFF_SLOW:
        u.speed += b.effV[0];
        break;
    case SEFF_RESDOWN:
        u.resist.kangShui += b.effV[0];
        u.resist.kangHuo  += b.effV[0];
        u.resist.kangLei  += b.effV[0];
        u.resist.kangFeng += b.effV[0];
        u.resist.kangWuli += b.effV[0];
        u.resist.kangHunLuan += b.effV[1];
        u.resist.kangFengYin += b.effV[1];
        u.resist.kangHunShui += b.effV[1];
        u.resist.kangZhongDu += b.effV[1];
        break;
    case SEFF_FRUIT:
        u.resist.kangZhenShe += b.effV[0];
        u.resist.kangYiWang += b.effV[1];
        u.resist.kangGuiHuo += b.effV[2];
        u.resist.kangSanShi += b.effV[3];
        break;
    case SEFF_DASHI:
        u.daShiChui -= b.effV[0];
        break;
    default:
        break;
    }
}
