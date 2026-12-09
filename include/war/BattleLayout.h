#pragma once
// 战斗站位（自适应）
//   C1 拆分：原 main.cpp 第 3482~3550 行的 BattleLayout / LAY320~LAY683 / ComputeBattleLayout
//   逐字搬出，逻辑未改。
//
//   4 套锚点布局（按窗口半宽 320 / 400 / 512 / 683）取最近两档线性插值；
//   半宽小于 320 时按 LAY320 等比缩小，大于 683 时按 LAY683 等比放大。

#include <SDL2/SDL.h>

// 一套战斗站位：敌方 15 格 + 我方 15 格（屏幕坐标，由 ComputeBattleLayout 填）
//   前 10 格 = 人物/召唤兽（我方 1..10 / 敌方 11..20）
//   后 5 格  = 孩子（我方 21..25 / 敌方 26..30）
//   lua 来源：xy2\lua\战斗\位置.lua（30 个坐标，t[5]/t[6] 就是孩子两排）
struct BattleLayout
{
    SDL_Point enemy[15];
    SDL_Point ally[15];
    float     scale = 1.0f;   // 相对 LAY683(1366 宽) 的缩放
};

// screenW = 窗口宽度；结果写进 out（enemy / ally 坐标 + scale）
void ComputeBattleLayout(int screenW, BattleLayout& out);
