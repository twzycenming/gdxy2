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

// 移动端（iOS / 安卓）：照 lua 战斗\位置.lua 的「屏幕中心 + 固定像素」现算 30 格
//   x = 屏宽/2 + dx*k, y = 屏高/2 + dy*k，dx/dy 就是 lua 里那套 40 / 80 / 45 的像素步长。
//   PC 的 4 档采样表不动；只有手机走这条，因为手机屏幕没 PC 高，采样表的下排会掉出屏幕。
void ComputeBattleLayoutMobile(int screenW, int screenH, BattleLayout& out);

// 平台选择：PC → ComputeBattleLayout（现行采样表，行为不变）；移动端 → 上面的 lua 公式
void ComputeBattleLayoutAuto(int screenW, int screenH, BattleLayout& out);
