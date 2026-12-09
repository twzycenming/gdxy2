
#include "InputScale.h"
#include "FixedCanvas.h"

// 移动端（安卓 / iOS）都要走 800x600 固定画布 + 坐标反算；
// iOS 构建里 GDXY2_ANDROID 同样定义着（它代表"移动端 vs PC"）。
#if defined(GDXY2_ANDROID) || defined(__ANDROID__)
#  define INPUT_SCALE_ON 1
#else
#  define INPUT_SCALE_ON 0
#endif

// android/log.h 只在安卓 SDK 里有；本文件其实没用到日志，iOS 跳过即可，
// 但 INPUT_SCALE_ON 必须保持 1，否则 iOS 上触摸坐标就不做反算了。
#if INPUT_SCALE_ON && !defined(GDXY2_IOS)
#  include <android/log.h>
#endif

namespace inputs {

static SDL_Renderer* g_renderer = nullptr;

void SetRenderer(SDL_Renderer* renderer)
{
    g_renderer = renderer;
}

#if INPUT_SCALE_ON
// 窗口像素坐标 -> 800x600 逻辑坐标。SDL 的换算函数自己处理缩放和黑边居中。
static void ToLogical(int& x, int& y)
{
    // 固定画布模式下，窗口坐标和引擎坐标差一个等比缩放 + 居中偏移，
    // 用 FixedCanvas 里同一个目标矩形反算，保证和 Composite 的缩放严格同源。
    if (canvas::WindowToGame(x, y)) return;

    // 没有画布时（PC / 未启用）再走 SDL 自己的逻辑分辨率换算
    if (!g_renderer) return;
    int lw = 0, lh = 0;
    SDL_RenderGetLogicalSize(g_renderer, &lw, &lh);
    if (lw <= 0 || lh <= 0) return;
    float lx = 0.0f, ly = 0.0f;
    SDL_RenderWindowToLogical(g_renderer, x, y, &lx, &ly);
    x = (int)(lx + 0.5f);
    y = (int)(ly + 0.5f);
}
#endif

Uint32 Mouse(int* x, int* y)
{
    int mx = 0, my = 0;
    Uint32 mask = SDL_GetMouseState(&mx, &my);   // 真实 SDL 调用，别改成 inputs::Mouse
#if INPUT_SCALE_ON
    ToLogical(mx, my);
#endif
    if (x) *x = mx;
    if (y) *y = my;
    return mask;
}

void FixEvent(SDL_Event& e)
{
#if INPUT_SCALE_ON
    switch (e.type)
    {
    case SDL_MOUSEMOTION:
    {
        int x = e.motion.x, y = e.motion.y;
        ToLogical(x, y);
        e.motion.x = x; e.motion.y = y;
        break;
    }
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP:
    {
        int x = e.button.x, y = e.button.y;
        ToLogical(x, y);
        e.button.x = x; e.button.y = y;
        break;
    }
    case SDL_MOUSEWHEEL:
    {
        int x = e.wheel.mouseX, y = e.wheel.mouseY;
        ToLogical(x, y);
        e.wheel.mouseX = x; e.wheel.mouseY = y;
        break;
    }
    default:
        break;
    }
#else
    (void)e;
#endif
}

} // namespace inputs
