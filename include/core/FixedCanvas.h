// ============================================================================
//  FixedCanvas.h —— 安卓端「DPI 画布 + 等比铺满整屏」
//
//  为什么需要它：
//    安卓的 SDL2 后端在 Android_CreateWindow 里强制把窗口尺寸改成 Surface 尺寸
//    （SDL_androidwindow.c: window->w = Android_SurfaceWidth），所以
//    SDL_GetWindowSize / SDL_GetRendererOutputSize 在手机上返回的是物理分辨率
//    （如 2400x1080）。而引擎所有 UI 坐标、地图视口、点击判定都是按
//    "800x600 那个量级" 写的 —— 直接用物理像素，字和按钮会小到看不清；
//    用固定 800x600 又会在 20:9 全面屏上留出左右两条大黑边。
//
//  做法（2026-12 与 iOS 对齐）：
//    1) InitEx(w,h)  建一张 w x h 的渲染目标纹理，并把它设为当前渲染目标。
//                    w/h 由 main.cpp 按「屏幕像素 / 屏幕密度」算出来（≈ 手机上
//                    的 dp，例如 1080x2400 / 2.75 = 873x393），和 iOS 那套
//                    pt 坐标（852x393）是同一量级 → 两边 UI 大小/排版一致。
//    2) Composite()  每帧把这张纹理按屏幕像素铺满（画布宽高比 = 屏幕宽高比，
//                    所以是等比放大、不留黑边），随后把渲染目标设回纹理。
//    3) WindowToGame()  用同一套比例把触摸坐标反算回画布坐标。
//
//  Init() 仍然保留：600x600 以前的老口径，等价于 InitEx(800, 600)。
//  PC 上两者都不会被调用，Composite 直接透传 SDL_RenderPresent，行为零变化。
// ============================================================================
#ifndef GDXY2_FIXED_CANVAS_H
#define GDXY2_FIXED_CANVAS_H

#include <SDL.h>

namespace canvas {

// 画布默认逻辑尺寸（没算密度时的老口径）
constexpr int GAME_W = 800;
constexpr int GAME_H = 600;

// 当前画布逻辑尺寸（InitEx 之后才是最终值；Init/未 Init 时等于上面的默认值）
int GameW();
int GameH();

// 安卓：建 800x600 目标纹理并设为当前渲染目标。PC 不要调用。
void Init(SDL_Renderer* renderer);

// 安卓：按指定逻辑尺寸建画布（宽高比应与屏幕一致，Composite 会铺满整屏）
void InitEx(SDL_Renderer* renderer, int w, int h);

// 合成一帧并 Present：按屏幕像素铺满。未 Init 时等价于 SDL_RenderPresent。
void Composite(SDL_Renderer* renderer);

// 是否已经启用固定画布
bool Active();

// 窗口（触摸）坐标 -> 画布坐标。返回 false 表示还没建画布。
bool WindowToGame(int& x, int& y);

} // namespace canvas

#endif // GDXY2_FIXED_CANVAS_H
