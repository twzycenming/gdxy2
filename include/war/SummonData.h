#pragma once
// ============================================================================
//  SummonData.h  --  召唤兽模板（服务端 数据库/召唤库.lua，253 只）
//
//  纯数值表：由 gen_summon_cpp.py 抽出来写死到 SummonData.cpp，运行时不读 Lua。
//  属性公式照抄 对象/召唤/算法.lua:42：
//    最大气血 = ceil(成长*等级*(0.7*初血 + 根骨) + 初血)
//    最大魔法 = ceil(成长*等级*(0.7*初法 + 灵性) + 初法)
//    攻击     = ceil(成长*0.2*等级*(0.7*初攻 + 力量) + 初攻)
//    速度     = ceil((敏捷 + 初敏) * 成长)
//  每级 +1 根骨/灵性/力量/敏捷，另外 +4 潜力（加点由 addGugen/addLing/... 传入）
//
//  内丹：服务端把内丹存在召唤兽自身属性里（存档 内丹 = {} ），参战即按自身数值生效，
//  不是挂给主人的。这里用 NeidanInst 挂在 Unit 上，等内丹技能逻辑移植时直接读。
// ============================================================================

#include "BattleTypes.h"

struct SummonTpl
{
    int         shape;      // 外形 id（= 客户端 shape\char\%04d\ 的动画号）
    const char* name;
    int         hp0, mp0, atk0, spd0;   // 初血/初法/初攻/初敏
    float       grow;                   // 成长
    int         type;                   // 1 血 2 攻 3 法
    int         needLevel;              // 参战等级
    int         jin, mu, shui, huo, tu; // 五行
    int         kangWuli;              // 天生抗性.物理吸收
    int         kangFengYin;           // 天生抗性.抗封印
    int         kangHunLuan;           // 天生抗性.抗混乱
    const char* skills;                // 天生技能（"|" 分隔）
};

int SummonCount();
const SummonTpl* SummonAt(int i);
const SummonTpl* SummonByShape(int shape);
const SummonTpl* SummonByName(const char* name);
// 外形 id 会重复（2098 = 金刚仙/金身罗汉/超级金刚仙），用 (外形,类型) 定死一只
const SummonTpl* SummonByShapeType(int shape, int type);

// 按服务端公式组装一只召唤兽（hp/mp 直接拉满）
void BuildSummonUnit(const SummonTpl* tpl, int level, int reincarn, double intimacy,
                     int addGugen, int addLing, int addLi, int addMin, Unit& out);

// ============================================================================
//  技能计算（对象/召唤/算法.lua:160-242）
//  天生技能 + 领悟技能 里的「被动项」：四维/三抗/五行/法术狂暴/忽视抗性。
//  纯数值汇总，属性窗与战斗两条路径共用；内丹走 Neidan 自己的公式，别混进来。
// ============================================================================
struct SummonSkillBonus
{
    int maxHp = 0, maxMp = 0, atk = 0, speed = 0;
    int kangFengYin = 0, kangHunLuan = 0, kangYiWang = 0;   // 抗封印/抗混乱/抗遗忘
    int elemAdd[5] = { 0, 0, 0, 0, 0 };                     // 金 木 土 水 火（lua 诀的顺序）
    int halfCount = 0;                                      // 五行减半次数（每个 *诀 一次）
    int kbRate[6] = { 0 };                                  // 1水 2火 3雷 4风 5鬼火
    int pierce[6] = { 0 };                                  // 1水 2火 3雷 4风 5鬼火
};

// intimacy 传召唤兽自己的亲密（已按 lua floor(亲密/10000)、上限 5000 折算）
bool ComputeSummonSkillBonus(const std::vector<std::string>& skillNames,
                             double intimacy, SummonSkillBonus* out);

// 把技能加成落到战斗单位：满血/满法的兽同步补满，带伤按原值并夹到新上限；
// 末尾按 lua 把 10 项抗性封顶 75。
void ApplySummonSkillBonus(const SummonSkillBonus& b, Unit& out);
