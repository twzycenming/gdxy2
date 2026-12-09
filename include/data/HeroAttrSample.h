#pragma once
// ============================================================================
//  HeroAttrSample.h -- 等级 180 四族（人/魔/仙/鬼）人物属性模拟
//
//  口径来源：服务端 `lua-Server\对象\角色\算法.lua`
//    - `基础属性计算()`  :355 的四条种族分支（气血/魔法/攻击/速度）
//    - `天生抗性计算()`  :233 的种族抗性
//    - `刷新属性()`      :8  里的调用顺序（抗性 → 修正 → 基础 → 附加 → 上限）
//    - `角色_人物洗点()` :   `根骨 = 灵性 = 力量 = 敏捷 = 等级`，
//                             `潜力 = 等级 * 4 + 转生 * 60`
//
//  本文件只做"人物本体"（无装备）的精确保算：
//    e = (100 - 等级) / 5        （180 级 => e = -16）
//    人 : 血 = (等级+e)*根骨*1.2 + 360   魔 = (等级+e)*灵性*1.0 + 300
//         攻 = (等级+e)*力量*0.95/5 + 70  速 = (10+敏捷)*0.8
//    魔 : 血 = *1.1 + 330    魔 = *0.6 + 210   攻 = *1.3/5 + 80   速 = *1.0
//    仙 : 血 = *1.0 + 300    魔 = *1.4 + 390   攻 = *0.7/5 + 70   速 = *1.0
//    鬼 : 血 = *1.25+ 270    魔 = *1.05+ 350   攻 = *0.95/5 + 80  速 = *0.85
//
//  装备类加成（附加气血/基础攻击/命中率/连击率…）在 Lua 里全部来自装备，
//  这里留成 0 并在 `HeroAttrSample` 顶部标出，接装备系统时按字段回填即可。
// ============================================================================

#include "BattleTypes.h"

struct HeroAttrSample
{
    const char* race = "";        // 人 / 魔 / 仙 / 鬼
    int   raceId  = 1;            // 服务端 种族：1 人 / 2 魔 / 3 仙 / 4 鬼
    int   level   = 180;
    int   reborn  = 3;            // 转生次数（180 级对应 3 转）

    // ---- 加点后的四维（含基础 180 + 潜力分配）----
    double genGu    = 180;        // 根骨
    double lingXing = 180;        // 灵性
    double liLiang  = 180;        // 力量
    double minJie   = 180;        // 敏捷
    double potential = 0;         // 潜力总量 = 等级*4 + 转生*60

    // ---- 基础属性（Lua 公式直接算，未 floor）----
    double maxHp = 0, maxMp = 0, atk = 0, speed = 0;

    // ---- 战斗属性 ----
    double hitRate   = 0;         // 命中率（鬼族天生）
    double dodgeRate = 0;         // 躲闪率（鬼族天生）
    double zhiMingRate  = 0;      // 致命几率（魔族天生 +5）
    double kuangBaoRate = 0;      // 狂暴几率（魔族天生 +5）
    double comboRate = 0, comboCount = 0;      // 装备/技能，基线 0
    double fanJiRate = 0, fanJiCount = 0;      // 装备/技能，基线 0
    double ignoreDefRate = 0, ignoreDefDegree = 0;   // 装备，基线 0
    double noAttrDmg = 0;
    double kangWuli  = 0;         // 物理吸收（魔族天生 *0.125）

    // ---- 人鬼系控制抗性（天生，上限见 抗性上限计算）----
    double kangHunLuan = 0, kangFengYin = 0, kangHunShui = 0, kangZhongDu = 0, kangYiWang = 0;

    // ---- 五行抗性（仙族/魔族的强抗，鬼族为负）----
    double kangFeng = 0, kangHuo = 0, kangShui = 0, kangLei = 0, kangGuiHuo = 0;

    // ---- 鬼族特有 ----
    double kangSanShi = 0;        // 抗三尸虫（等级*120）
};

// 四族预设（加点按"该族主流定位"给一套）：
//   1 人：血法（根骨 +600 / 灵性 +300）
//   2 魔：力量（力量 +900）
//   3 仙：灵性（灵性 +900）
//   4 鬼：敏捷（敏捷 +900）
const HeroAttrSample& GetHeroSample(int raceId);       // 1..4，越界按 1 处理
const HeroAttrSample* AllHeroSamples();                // 连读 4 个

// 把预设写进战斗单位（含 resist.*）：
//   u.level / maxHp / hp / maxMp / mp / atk / speed / hitRate / dodgeRate
//   u.resist.*（物理吸收、五行抗、抗致命/狂暴率、抗三尸虫…）
void ApplyHeroSample(Unit& u, const HeroAttrSample& s);

// 只按 种族+等级 补「天生」战斗项（命中/躲闪/致命/狂暴/物理吸收/人法抗/五行抗），
// 不动 等级/气血/魔法/攻击/速度 —— 给"用存档真实属性"的战斗单位收尾用（lua 天生抗性计算）。
void ApplyHeroInnate(Unit& u, int raceId, int level);

// 只按 Lua 公式算四维 -> 基础属性（供自定义加点/调试复用）
void ComputeRaceBase(int raceId, double genGu, double lingXing, double liLiang,
                     double minJie, double level,
                     double* outHp, double* outMp, double* outAtk, double* outSpeed);
