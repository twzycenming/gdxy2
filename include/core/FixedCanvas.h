// ============================================================================
//  FixedCanvas.h —— 安卓端「固定 800x600 画布 + 等比放大铺满整屏」
//
//  为什么需要它：
//    安卓的 SDL2 后端在 Android_CreateWindow 里强制把窗口尺寸改成 Surface 尺寸
//    （SDL_androidwindow.c: window->w = Android_SurfaceWidth），所以
//    SDL_GetWindowSize / SDL_GetRendererOutputSize 在手机上返回的是物理分辨率
//    （如 1280x684、2400x1080）。而引擎所有 UI 坐标、地图视口、点击判定都是按
//    800x600 写的 —— 绘制被摆到左上角一坨、点击按 800x600 去判，坐标自然全乱。
//
//  做法：
//    1) Init()     建一张 800x600 的渲染目标纹理，并把它设为当前渲染目标。
//                  此后引擎看到的输出尺寸恒为 800x600，绘制坐标与判定坐标一致。
//    2) Composite()每帧把这张纹理等比缩放（居中留黑边）画到屏幕再 Present，
//                  随后把渲染目标设回纹理，等下一帧继续画。
//    3) WindowToGame()  用同一个缩放矩形把触摸坐标反算回 800x600。
//
//  PC 上 Init 不会被调用，Composite 直接透传 SDL_RenderPresent，行为零变化。
// ============================================================================
#ifndef GDXY2_FIXED_CANVAS_H
#define GDXY2_FIXED_CANVAS_H

#include <SDL.h>

namespace canvas {

// 画布逻辑尺寸（引擎的坐标系）
constexpr int GAME_W = 800;
constexpr int GAME_H = 600;

// 安卓：建 800x600 目标纹理并设为当前渲染目标。PC 不要调用。
void Init(SDL_Renderer* renderer);

// 合成一帧并 Present：等比缩放居中，黑边填充。未 Init 时等价于 SDL_RenderPresent。
void Composite(SDL_Renderer* renderer);

// 是否已经启用固定画布
bool Active();

// 窗口（触摸）坐标 -> 800x600 画布坐标。返回 false 表示点在黑边里。
bool WindowToGame(int& x, int& y);

} // namespace canvas

#endif // GDXY2_FIXED_CANVAS_H