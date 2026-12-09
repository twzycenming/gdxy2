// ============================================================================
//  InputScale.h —— 渲染逻辑分辨率与输入坐标的换算
//
//  背景：安卓端用 SDL_RenderSetLogicalSize(800x600) 把画面缩放到整屏，
//  但 SDL2 只缩放【绘制】，不缩放【输入】——SDL_GetMouseState 和事件里的
//  x/y 仍是窗口像素（如 1280x720）。引擎所有 UI 判定都按 800x600 算，
//  于是 1280x720 的点击落到 800x600 的逻辑里就点不中按钮（y 直接越界）。
//
//  用法：
//    SetRenderer(renderer);   渲染器建好后调一次
//    Mouse(&x, &y);           替代 SDL_GetMouseState（返回值同样是按键掩码）
//    FixEvent(e);             事件循环里 PollEvent 之后立刻调，就地改坐标
//
//  PC 上 SetRenderer 可以传 nullptr，Mouse/FixEvent 原样返回，行为零变化。
// ============================================================================
#ifndef GDXY2_INPUT_SCALE_H
#define GDXY2_INPUT_SCALE_H

#include <SDL.h>

namespace inputs {

// 记录用于换算的渲染器（安卓端需要在创建 renderer 后调用）
void SetRenderer(SDL_Renderer* renderer);

// 窗口坐标 -> 游戏逻辑坐标（安卓）；PC 上等于 SDL_GetMouseState
Uint32 Mouse(int* x, int* y);

// 就地把鼠标类事件的坐标换算到逻辑坐标（安卓）；PC 上空操作
void FixEvent(SDL_Event& e);

} // namespace inputs

#endif // GDXY2_INPUT_SCALE_H