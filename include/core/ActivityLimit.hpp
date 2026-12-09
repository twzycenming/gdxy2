#pragma once
// 活动限制次数（对应 lua `取活动限制次数` / `增加活动限制次数`）
// B3 拆分：原 main.cpp 内 ActivityUsed / ActivityBump 两个 lambda，逻辑逐字搬出，
// 唯一变化是把原来 `[&]` 捕获的 uiRole 改成显式传参。
//
// 存储口径（未改）：
//   角色 blob 里存 `活动次数_<key>` + `活动次数日期_<key>`（日期为整数 YYYYMMDD）
//   每次读时比对日期，不等于今天就清零并立刻落库。

#include <string>

struct RoleInfo;

// 返回该活动今天的已做次数；跨日则清零、落库，并返回 0
int ActivityUsed(RoleInfo& role, const std::string& key);

// 次数 +1 并落库，返回自增后的值
int ActivityBump(RoleInfo& role, const std::string& key);

// 每日 0 点刷新（对应 lua 世界.lua:224 `__活动限制 = {}`）：
//   lua 是服务端到点统一清表，单机玩家可能 23 点上线后一直不下线，
//   所以主循环要定期调一次；今天已刷过就直接返回（只比对 `活动次数_刷新日`）。
//   存储仍走角色 数据 blob，全部键都在里面清零：
//     `活动次数日期_<key>` 改成今天、`活动次数_<key>` 清 0、`活动次数_刷新日` = 今天
void ActivityMidnightTick(RoleInfo& role);
