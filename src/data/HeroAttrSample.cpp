#include "HeroAttrSample.h"

#include <cmath>

// ---------------------------------------------------------------------------
// 服务端 `对象\角色\算法.lua:355 基础属性计算()` 的原样搬运
//   e = (100 - 等级) / 5
//   ！！！注意：Lua 这里没有 floor，四舍五入发生在 `附加属性计算()` 里
//   本函数同样不取整，调用方按需 floor
// ---------------------------------------------------------------------------
void ComputeRaceBase(int raceId, double genGu, double lingXing, double liLiang,
                     double minJie, double level,
                     double* outHp, double* outMp, double* outAtk, double* outSpeed)
{
    const double e = (100.0 - level) / 5.0;
    const double L = level + e;

    double hp = 0, mp = 0, atk = 0, spd = 0;
    switch (raceId)
    {
    case 1:   // 人
        hp  = L * genGu   * 1.2 + 360;
        mp  = L * lingXing * 1.0 + 300;
        atk = L * liLiang * 0.95 / 5 + 70;
        spd = (10 + minJie) * 0.8;
        break;
    case 2:   // 魔
        hp  = L * genGu   * 1.1 + 330;
        mp  = L * lingXing * 0.6 + 210;
        atk = L * liLiang * 1.3 / 5 + 80;
        spd = (10 + minJie) * 1.0;
        break;
    case 3:   // 仙
        hp  = L * genGu   * 1.0 + 300;
        mp  = L * lingXing * 1.4 + 390;
        atk = L * liLiang * 0.7 / 5 + 70;
        spd = (10 + minJie) * 1.0;
        break;
    default:  // 鬼
        hp  = L * genGu   * 1.25 + 270;
        mp  = L * lingXing * 1.05 + 350;
        atk = L * liLiang * 0.95 / 5 + 80;
        spd = (10 + minJie) * 0.85;
        break;
    }
    if (outHp)    *outHp    = hp;
    if (outMp)    *outMp    = mp;
    if (outAtk)   *outAtk   = atk;
    if (outSpeed) *outSpeed = spd;
}

// ---------------------------------------------------------------------------
// 天生抗性（`算法.lua:233 天生抗性计算()`），等级上限压到 162
// ---------------------------------------------------------------------------
static void ApplyInnateResist(HeroAttrSample& s)
{
    double lv = (s.level > 162) ? 162.0 : (double)s.level;
    switch (s.raceId)
    {
    case 1:   // 人：四抗 +0.25/级
        s.kangHunLuan = lv * 0.25;
        s.kangFengYin = lv * 0.25;
        s.kangHunShui = lv * 0.25;
        s.kangZhongDu = lv * 0.25;
        break;
    case 2:   // 魔：物理吸收 + 四抗 0.125、四系法术抗 0.083，致命/狂暴各 +5
        s.kangWuli    = lv * 0.125;
        s.kangHunLuan = lv * 0.125;
        s.kangFengYin = lv * 0.125;
        s.kangHunShui = lv * 0.125;
        s.kangZhongDu = lv * 0.125;
        s.kangFeng    = lv * 0.083;
        s.kangHuo     = lv * 0.083;
        s.kangShui    = lv * 0.083;
        s.kangLei     = lv * 0.083;
        s.zhiMingRate  = 5.0;
        s.kuangBaoRate = 5.0;
        break;
    case 3:   // 仙：四系法术强抗 +0.25/级
        s.kangFeng = lv * 0.25;
        s.kangHuo  = lv * 0.25;
        s.kangShui = lv * 0.25;
        s.kangLei  = lv * 0.25;
        break;
    default:  // 鬼：躲闪 0.25/级、命中 0.083/级、六抗 0.166/级、抗三尸虫 120/级
              //     四系 -0.125/级、上善若水 -100/级
        s.dodgeRate   = lv * 0.25;
        s.hitRate     = lv * 0.083;
        s.kangHunLuan = lv * 0.166;
        s.kangFengYin = lv * 0.166;
        s.kangHunShui = lv * 0.166;
        s.kangZhongDu = lv * 0.166;
        s.kangYiWang  = lv * 0.166;
        s.kangGuiHuo  = lv * 0.166;
        s.kangSanShi  = lv * 120.0;
        s.kangFeng    = -lv * 0.125;
        s.kangHuo     = -lv * 0.125;
        s.kangShui    = -lv * 0.125;
        s.kangLei     = -lv * 0.125;
        break;
    }
}

// 抗性上限（`算法.lua:385 抗性上限`）：只压 封印/昏睡/混乱/遗忘/中毒
static void CapResist(HeroAttrSample& s)
{
    double capFengYin = 110, capHunShui = 110, capHunLuan = 110, capYiWang = 110, capZhongDu = 110;
    switch (s.raceId)
    {
    case 1: capFengYin = capHunShui = capHunLuan = capYiWang = 140; capZhongDu = 100; break;
    case 4: capFengYin = capHunShui = capHunLuan = 120; capYiWang = 140; capZhongDu = 110; break;
    default: break;
    }
    if (s.kangFengYin > capFengYin) s.kangFengYin = capFengYin;
    if (s.kangHunShui > capHunShui) s.kangHunShui = capHunShui;
    if (s.kangHunLuan > capHunLuan) s.kangHunLuan = capHunLuan;
    if (s.kangYiWang  > capYiWang ) s.kangYiWang  = capYiWang;
    if (s.kangZhongDu > capZhongDu) s.kangZhongDu = capZhongDu;
}

static HeroAttrSample g_samples[4];
static bool          g_ready = false;

static void BuildSamples()
{
    if (g_ready) return;
    g_ready = true;

    // ---- 加点方案（潜力总额 = 180*4 + 3*60 = 900，全部投出去）----
    //  * 这里给"该族最常用定位"的一套，数值都写在结构里，想换流派直接改这四个数
    struct Plan { int raceId; const char* race; double gen, ling, li, min; };
    const Plan plans[4] = {
        { 1, "人", 600, 300,   0,   0 },   // 血法：根骨 +600、灵性 +300
        { 2, "魔",   0,   0, 900,   0 },   // 全力：力量 +900
        { 3, "仙",   0, 900,   0,   0 },   // 全灵：灵性 +900
        { 4, "鬼",   0,   0,   0, 900 },   // 全敏：敏捷 +900
    };

    for (int i = 0; i < 4; ++i)
    {
        HeroAttrSample& s = g_samples[i];
        s.race   = plans[i].race;
        s.raceId = plans[i].raceId;
        s.level  = 180;
        s.reborn = 3;

        s.potential = s.level * 4 + s.reborn * 60;      // 900
        s.genGu    = s.level + plans[i].gen;
        s.lingXing = s.level + plans[i].ling;
        s.liLiang  = s.level + plans[i].li;
        s.minJie   = s.level + plans[i].min;

        ComputeRaceBase(s.raceId, s.genGu, s.lingXing, s.liLiang, s.minJie, s.level,
                        &s.maxHp, &s.maxMp, &s.atk, &s.speed);

        ApplyInnateResist(s);
        CapResist(s);
    }
}

const HeroAttrSample& GetHeroSample(int raceId)
{
    BuildSamples();
    if (raceId < 1 || raceId > 4) raceId = 1;
    return g_samples[raceId - 1];
}

const HeroAttrSample* AllHeroSamples()
{
    BuildSamples();
    return g_samples;
}

void ApplyHeroSample(Unit& u, const HeroAttrSample& s)
{
    u.level = s.level;

    // Lua `附加属性计算()` 是 floor；无装备时直接 floor 基础值。
    // +1e-6：双精度在 1.4 倍这种乘法上会算出 248357.999…，floor 会少 1
    u.maxHp = std::floor(s.maxHp + 1e-6);
    u.hp    = u.maxHp;
    u.maxMp = std::floor(s.maxMp + 1e-6);
    u.mp    = u.maxMp;
    u.atk   = std::floor(s.atk + 1e-6);
    u.speed = std::floor(s.speed + 1e-6);

    u.hitRate   = s.hitRate;
    u.dodgeRate = s.dodgeRate;

    u.comboRate   = s.comboRate;   u.comboCount  = s.comboCount;
    u.fanJiRate   = s.fanJiRate;   u.fanJiCount  = s.fanJiCount;
    u.ignoreDefRate   = s.ignoreDefRate;
    u.ignoreDefDegree = s.ignoreDefDegree;
    u.noAttrDmg = s.noAttrDmg;

    u.resist.kangWuli     = s.kangWuli;
    u.resist.zhiMingRate  = s.zhiMingRate;     // 抗性.致命几率
    u.resist.kuangBaoRate = s.kuangBaoRate;    // 抗性.狂暴几率
    u.resist.kangShui     = s.kangShui;
    u.resist.kangHuo      = s.kangHuo;
    u.resist.kangLei      = s.kangLei;
    u.resist.kangFeng     = s.kangFeng;
    u.resist.kangGuiHuo   = s.kangGuiHuo;
    u.resist.kangSanShi   = s.kangSanShi;
    u.resist.kangZhongDu  = s.kangZhongDu;
}

// 用存档真实血法攻速的战斗单位：只补 lua「天生抗性计算」那一档
//   （命中/躲闪/致命/狂暴/物理吸收/人法抗/五行抗/抗三尸虫），再按抗性上限压一次。
void ApplyHeroInnate(Unit& u, int raceId, int level)
{
    HeroAttrSample s;
    s.raceId = (raceId >= 1 && raceId <= 4) ? raceId : 1;
    s.level  = (level > 0) ? level : 1;
    ApplyInnateResist(s);
    CapResist(s);

    u.hitRate   = s.hitRate;
    u.dodgeRate = s.dodgeRate;

    u.resist.kangWuli     = s.kangWuli;
    u.resist.zhiMingRate  = s.zhiMingRate;
    u.resist.kuangBaoRate = s.kuangBaoRate;
    u.resist.kangShui     = s.kangShui;
    u.resist.kangHuo      = s.kangHuo;
    u.resist.kangLei      = s.kangLei;
    u.resist.kangFeng     = s.kangFeng;
    u.resist.kangGuiHuo   = s.kangGuiHuo;
    u.resist.kangSanShi   = s.kangSanShi;
    u.resist.kangZhongDu  = s.kangZhongDu;
    u.resist.kangHunLuan  = s.kangHunLuan;
    u.resist.kangFengYin  = s.kangFengYin;
    u.resist.kangHunShui  = s.kangHunShui;
    u.resist.kangYiWang  = s.kangYiWang;
}
