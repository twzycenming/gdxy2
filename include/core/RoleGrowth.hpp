#pragma once

#include <string>

struct RoleInfo;

// ============================================================================
//  RoleGrowth.hpp -- 英雄成长链路（与 lua 服务端一致）
//
//  lua: 对象/角色/接口.lua 接口:添加经验 / 接口:添加等级
//       对象/角色/算法.lua 基础属性计算 / 取升级经验 / 取等级上限
//       数据库/经验库.lua  人物经验库[转生+1][等级+1]
// ============================================================================

// 升到下一级所需经验（lua 取升级经验；转生 0~3 用 1~4 行，飞升未接入）
long long RoleExpNeed(long long reincarn, long long level);

// 等级上限（lua 转生值 {102,122,142,180}）
int RoleLevelCap(long long reincarn);

// 基础属性计算（气血/魔法/攻击/速度 + 最大经验）；refill=true 时血蓝回满（升级/洗点语义）
// forceBase=true：无视存档里的装备加成，按裸装重算（lua 转生/洗点前必须卸装备）
void RoleRecalcStats(RoleInfo& r, bool refill, bool forceBase = false);

// lua 接口:添加等级 —— 等级+1、四维各+1、潜力+4、最大经验刷新、属性回满
void RoleAddLevel(RoleInfo& r);

// 直接升一级（按钮用，含等级上限判断）；返回 false = 已到上限
bool RoleAddLevelOnce(RoleInfo& r, std::string* err = nullptr);

// lua 接口:转生处理（转生<3、等级达到 {102,122,142,180}；转生后等级={15,15,60}、
// 经验清零、人物洗点：四维=等级、潜力=等级*4+转生*60、属性回满）
bool RoleReincarn(RoleInfo& r, std::string* err = nullptr);

// lua 接口:添加经验 —— 到上限返回 false；否则逐级 while 升级
bool RoleAddExp(RoleInfo& r, long long n);

// 加点落库：add[4] 合进四维、扣潜力、重算属性、写 数据 blob
bool RoleSaveAllocatedPoints(RoleInfo& r, const int add[4], std::string* err = nullptr);

// lua 角色_星梦石洗点(属性)：属性 > 等级+5 时 -5，潜力 +5000000，刷新属性
bool RoleReduceAttribute(RoleInfo& r, const std::string& attr,
                        std::string* err = nullptr);

// lua 接口:人物洗点：卸装备后四维=等级、潜力=等级*4+转生*60、属性回满
bool RoleResetAllAttributes(RoleInfo& r, std::string* err = nullptr);

// 经验/等级落库（数据 blob + 角色.等级 列）
bool RoleSaveData(RoleInfo& r, std::string* err = nullptr);
