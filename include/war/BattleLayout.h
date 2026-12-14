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

// 移动端（iOS / 安卓）：还原 lua 战斗\位置.lua 的「屏幕中心 + 固定像素」公式
//   （默认参数 = lua 原值：横步40 竖步80 排移100/45 孩子±40/-30），
//   全部参数开放给「边距调节」窗里的「站位微调」页真机调节，存 gdxy2.ini [BattleLayout]。
//   PC 的 4 档采样表不动，也不读这些微调值。
void ComputeBattleLayoutMobile(int screenW, int screenH, BattleLayout& out);

// 平台选择：PC → ComputeBattleLayout（现行采样表，行为不变）；移动端 → lua 公式+微调
void ComputeBattleLayoutAuto(int screenW, int screenH, BattleLayout& out);

// 移动端站位微调参数（默认 = lua 原值）。仅 ComputeBattleLayoutMobile 读取；
//   「站位微调」页滑块实时写这里，战斗每帧重算布局自然生效；松手/保存落 ini。
struct BattleLayoutAdj
{
    int scalePct = 100;  // 整体缩放 %（30..150）
    int ox       = 0;    // 中心 X 偏移（-300..300）
    int oy       = 0;    // 中心 Y 偏移（-300..300）
    int sx       = 40;   // 排内横步（0..100），lua=40
    int sy       = 80;   // 排内竖步（0..160），lua=80
    int rx       = 100;  // 第二排相对第一排横移（0..200），lua=100
    int ry       = 45;   // 第二排相对第一排竖移（0..100），lua=45
};
BattleLayoutAdj& BattleLayoutAdjust();
