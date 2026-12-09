#pragma once
// ============================================================================
//  SkillCast.h  --  法术结算（纯 C++，口径对齐 服务端 skill/*.lua + 初始化.lua）
//
//  调用顺序和服务端一致：
//      SkillCastDamage()  计算 伤害（4 个家族，抗性/狂暴/五行/强克/无属性都在里面）
//      SkillCastState()   计算 状态命中 与 属性增减数值（封印/混乱/中毒/加攻/加速…）
//      被法术攻击 在 战斗\对象\对象.lua:1408 —— 就是 dst.hp -= 伤害，没有额外抗性折扣
// ============================================================================

#include "BattleTypes.h"
#include "SkillData.h"

struct SkillResult
{
    double dmg      = 0;     // 最终伤害（已 floor，服务端 伤害<=0 时取 1）
    bool   kuangBao = false; // 狂暴（走"狂暴"后缀数字）
    bool   zhiMing  = false; // 致命（法术不用）
    double selfHeal = 0;     // 吸血流派给队友回血（单个目标值）
    double mpDrain  = 0;     // 震慑扣掉的魔法
    int    tag() const { return zhiMing ? 1 : (kuangBao ? 2 : 0); }
};

// 服务端 初始化.lua 里的三个公开辅助函数（五行克制/强力克系数/无属性加成）
double WuxingKe(Unit& a, Unit& b);          // 取五行克制
double QiangKeCoeff(Unit& a, Unit& b);      // 取强力克系数
double NoAttrBonus(Unit& a, Unit& b);       // 取无属性伤害加成

// 一个技能对某个目标的伤害（含 毒/三尸虫/震慑 三个特殊家族）
SkillResult SkillCastDamage(const SkillDef* s, Unit& src, Unit& dst, double prof, Rng& rng);

// 一个"状态/增益"技能对某个目标的效果；返回 true = 命中并附加
//   outRounds  持续回合
//   outEff     属性效果种类（SB_*）
//   outEffV    实际计算出来的数值（攻击加成/速度加成/抗性加成…）
struct BuffInst
{
    int    skillId  = 0;
    int    buffId   = 0;
    int    ctrl     = 0;      // SkillCtrl（混乱/封印/昏睡/遗忘/中毒）
    int    eff      = 0;      // SkillEff
    int    rounds   = 0;
    double effV[5]  = { 0 };  // 施加时的属性增量（回滚时原样减掉）
    double dotDmg   = 0;      // 中毒每回合掉血（首回合=法术取伤害全额，之后逐回合 ×0.75）
    double escape   = 0;      // 中毒挣脱率 = 100 - 基础命中率（服务端 BUFF:挣脱率）
    std::string name;
};

bool SkillCastState(const SkillDef* s, Unit& src, Unit& dst, double prof, Rng& rng, BuffInst* out);

// 中毒命中率（service 女儿村 取是否中毒）
double PoisonChance(Unit& src, Unit& dst, const SkillDef* s, double prof);

// 控制命中率（service 各门派 法术取几率）
double ControlChance(Unit& src, Unit& dst, const SkillDef* s, double prof);

// 把一个 BUFF 的数值真正加到单位身上（BattleField 在附加时调用）
void ApplyBuffStats(Unit& u, const BuffInst& b);
// 回滚（BUFF 到期/被清除时调用）
void RevertBuffStats(Unit& u, const BuffInst& b);
