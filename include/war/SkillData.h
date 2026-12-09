#pragma once
// ============================================================================
//  SkillData.h  --  服务端 143 个技能脚本里的数值，一次性抽成 C++ 静态表
//
//  不含任何 Lua 运行时：表格由 gen_skill_cpp.py 从
//      lua/scripts-Server配置/skill/<门派>/<技能>.lua
//  读出来写死到 SkillData.cpp。
//
//  伤害家族（4 个，覆盖 40 个伤害技能）：
//    SKF_XIANFA  仙法/鬼火 (等级+1)*(A + B*熟练度^0.4)
//    SKF_DU      毒系      等级/100*((p^0.4-(p^0.005-1))*C) + (等级*60-1)
//    SKF_SANSHI  三尸虫    (等级+1)*A + 熟练度*B + 加强三尸虫
//    SKF_ZHENSHE 震慑      目标当前气血*(A+B*p^0.35-抗震慑/100+忽视抗震慑/100)...
//
//  kind=9 的是内丹/法宝/兰若寺/AI 技能：依赖尚未移植的法宝、内丹、召唤兽对象，
//  这里只登记名字，施放时提示"依赖未移植系统"。
// ============================================================================
#include <cmath>

enum SkillKind   { SKK_DMG = 1, SKK_STATE = 2, SKK_UNSUPPORTED = 9 };
enum SkillFamily { SKF_XIANFA = 0, SKF_DU = 1, SKF_SANSHI = 2, SKF_ZHENSHE = 3,
                   SKF_HDIE = 4 };        // 化蝶：伤害 = 施法者当前气血 * a/100
enum SkillElem   { SEL_NONE = 0, SEL_SHUI = 1, SEL_HUO = 2, SEL_LEI = 3, SEL_FENG = 4,
                   SEL_GUIHUO = 5, SEL_DU = 6, SEL_SANSHI = 7 };
enum SkillCtrl   { SC_NONE_CTRL = 0, SCTRL_HUNLUAN = 1, SCTRL_FENGYIN = 2, SCTRL_HUNSHUI = 3,
                   SCTRL_YIWANG = 4, SCTRL_ZHONGDU = 5 };
enum SkillEff    { SE_NONE_EFF = 0, SEFF_ATK = 1, SEFF_SPD = 2, SEFF_DEF = 3, SEFF_STRONG = 4,
                   SEFF_SLOW = 5, SEFF_RESDOWN = 6, SEFF_FRUIT = 7, SEFF_PERROUND = 8,
                   SEFF_DASHI = 9,        // 大势锤：目标 忽视防御程度 +effV[0]%
                   SEFF_CLEAR = 10 };     // 大手印：按 effV[0]% 解除封印类异常

struct SkillTgt   { int thr; int n; };
struct SkillCurve { float thr, base, slope; };

struct SkillDef
{
    int         id;
    const char* name;
    const char* school;
    int         kind;        // SkillKind
    int         family;      // SkillFamily
    int         elem;        // SkillElem
    float       a, b, c;     // 家族系数
    float       mpFactor;    // 消耗MP = floor(熟练度 * mpFactor)   (服务端 法术取消耗)
    SkillTgt    tgt[5];      // 目标数分段（阈值从高到低；四面楚歌/魔神附身/乾坤借速 有 5 段）
    int         tgtCount;
    SkillTgt    rnd[4];      // 持续回合分段
    int         rndCount;
    int         buffId;      // BUFF id（服务端 添加BUFF 里的 id）
    const char* buffName;
    int         ctrl;        // SkillCtrl
    float       ctrlA, ctrlB;// 基础命中率 = ctrlA + ctrlB*熟练度^0.3
    int         eff;         // SkillEff（属性类增益/减益）
    float       effV[4];
    SkillCurve  curve[4];    // 攻/速/防 加成分段（阈值, 基数, 每点熟练度增量）
    int         curveCount;
    float       selfHeal;    // 吸血流派 回复 = floor(伤害 * selfHeal)
};

int  SkillCount();
const SkillDef* SkillAt(int i);
const SkillDef* FindSkill(int id);
const SkillDef* FindSkillByName(const char* name);
int  SkillTargetCount(const SkillDef* s, double prof);
int  SkillRounds(const SkillDef* s, double prof);
double SkillProf(const SkillDef* s, double prof);   // 法宝按 0~200 口径
double SkillMpCost(const SkillDef* s, double prof);
double SkillRageCost(const SkillDef* s, double prof);  // 法宝怨气消耗

// ---- 取法术目标的三个判定（服务端 事件.lua:350-433 / 沙盒.lua:428）----
// 该技能的阵营是"我方"还是"敌方"：由脚本 对象 位段决定（对象=1 → 只能给自己人）
bool SkillTargetsAlly(const SkillDef* s);
// 倩女幽魂 / 一曲销魂 / 银索金铃 / 大手印 / 锦襕袈裟 —— 跟随首目标的阵营
bool SkillFollowFirst(const SkillDef* s);
// 法术取目标数 返回排序函数的技能：2 = 按攻击（狮王之怒/魔神附身），1 = 按速度，0 = 无
int  SkillSortKey(const SkillDef* s);

// 全屏技能：技能库 的 全屏 字段（0/1/2 = 取全屏位置 的三档），-1 = 不是全屏技能
// 对照 Lua 动作\法术.lua：全屏技能只画一份动画并居中，不按目标逐个画
int  SkillFullscreen(int id);

// 五法特效（Lua 动作\法术.lua:30 的 五法特效 表）：只有这些特效编号才有
// 特效+10001 的第二套逐目标素材，「全屏法术开关」只影响它们，1~4 法不受影响。
bool IsWuFaMagicFx(int fxId);
