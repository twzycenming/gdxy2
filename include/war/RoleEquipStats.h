#pragma once

//  RoleEquipStats.h -- 把角色存档里的「装备抗性/装备属性」并进战斗单位
//
//  依据 lua 服务端 对象\角色\算法.lua 的 刷新属性():
//      装备抗性计算() 把 self.装备抗性[k] 累加到 self.抗性[k]，
//      其中 75 上限只压装备这一层（抗风火水雷/抗鬼火/抗震慑/物理吸收/连击/致命…），
//      人法四抗再按种族上限（人 140、鬼 120、魔仙 110）压一次。
//  C++ 的 RoleComputeResist() 已经完整复刻了这条链路（含装备抗性表），
//  这里只负责把结果按 lua 的键名落到 Unit.resist / Unit.magic 上，
//  否则装备上写了抗性/强法，面板能看到，战斗里却完全不吃。

#include "DatabaseInit.hpp"
#include "war/BattleTypes.h"

// 把 role 的装备抗性/强法并入 u（在 ApplyHeroInnate/ApplyHeroSample 之后调用，
// 因为天生抗性先落底，装备层是在这之上累加）。
void ApplyRoleEquipStats(const RoleInfo& role, Unit& u);
