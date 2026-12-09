#pragma once
// ============================================================================
//  BattleFormula.h  --  the five shared damage multipliers + the first skill.
//
//  Everything here is a 1:1 port of
//      战斗\对象\对象.lua   1531..1624   (取五行属性 / 取五行强克 / 取五行克制
//                                        / 取强力克系数 / 取无属性伤害加成)
//      战斗\对象\对象.lua   1121..1265   (物理_计算狂暴致命 / 物理_生成对象)
//      scripts-Server配置\skill\龙宫\龙卷雨击.lua
//
//  RNG consumption order is part of the contract: callers must not reorder.
// ============================================================================

#include "BattleTypes.h"

// ---- 取五行属性(目标): 抗性.金..土 / 100 ----------------------------------
Wuxing  TakeWuxing(const Unit& u);

// ---- 取五行强克(目标): 抗性.强力克X/100 + 增加强克效果/100 ----------------
QiangKe TakeQiangKe(const Unit& u);

// ---- 取五行克制(攻五行, 挨打五行): 相克求和后相减，负值取 0 ----------------
double  TakeWuxingKe(const Wuxing& atk, const Wuxing& def);

// ---- 取强力克系数: 从 1 起，逐条 += 强力克X * 守五行.X ---------------------
double  TakeQiangKeCoef(const QiangKe& qk, const Wuxing& def);

// ---- 取无属性伤害加成 -----------------------------------------------------
double  TakeNoAttrBonus(const Unit& atk, const Unit& def);

// ---- 物理_生成对象 -----------------------------------------------------
// type: 0 = 物理, 1 = 反击 (the 反击 branch skips the dodge test)
struct PhysResult
{
    double dmg   = 0;
    double initDmg = 0;     // 初始伤害（防御/波动之前；连击每段按 ×0.75 递推）
    bool   dodge = false;
    bool   kb    = false;   // 狂暴
    bool   zm    = false;   // 致命
    int    combo = 0;
    int    fanji = 0;
};
PhysResult PhysGenerate(const Unit& src, const Unit& dst, Rng& rng, int type = 0);

// ---- 物理_计算连击（对象.lua:1144）----------------------------------------
// 初始伤害 = floor(初始伤害 × 0.75) → 重判狂暴/致命 → 防御指令 ×0.5
double PhysComboDamage(const Unit& src, const Unit& dst, Rng& rng, double init,
                       bool* outKb, bool* outZm);

// ---- 法术取伤害: 龙宫\龙卷雨击 (id 801, 水系, 单目标) --------------------
// prof = 熟练度。outKb 返回是否狂暴（用于 挨打方.伤害类型 = "狂暴"）
double SkillLongJuanYuJi(const Unit& src, const Unit& dst, double prof, Rng& rng, bool* outKb);
