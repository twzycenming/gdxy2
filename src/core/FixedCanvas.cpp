#include "core/FixedCanvas.h"

// iOS 构建里 GDXY2_ANDROID 也是定义着的（源码里它代表"移动端 vs PC"），
// 但 iOS SDK 没有 android/log.h，所以这里显式排除 iOS，改走 stderr。
#if (defined(GDXY2_ANDROID) || defined(__ANDROID__)) && !defined(GDXY2_IOS)
#  include <android/log.h>
#  define CANVAS_LOG(...) __android_log_print(ANDROID_LOG_INFO, "gdxy2log", __VA_ARGS__)
#elif defined(GDXY2_IOS)
#  include <cstdio>
#  define CANVAS_LOG(...) do { fprintf(stderr, "[gdxy2] " __VA_ARGS__); fprintf(stderr, "\n"); } while (0)
#else
#  define CANVAS_LOG(...) do {} while (0)
#endif

namespace canvas {

static SDL_Renderer* g_renderer = nullptr;
static SDL_Texture*  g_canvas = nullptr;
// 画布逻辑尺寸（引擎坐标系）。main.cpp 按「屏幕像素 / 密度」写进来的。
static int g_w = GAME_W;
static int g_h = GAME_H;
// 上一帧合成时用的目标矩形（窗口坐标）。输入反算要用同一个矩形，
// 否则真机换分辨率 / 旋转后点击会偏。铺满模式下恒为 (0,0,输出宽,输出高)。
static SDL_Rect g_dst = { 0, 0, 0, 0 };

int GameW() { return g_w; }
int GameH() { return g_h; }

bool Active()
{
    return g_canvas != nullptr;
}

void Init(SDL_Renderer* renderer)
{
    InitEx(renderer, GAME_W, GAME_H);
}

void InitEx(SDL_Renderer* renderer, int w, int h)
{
    if (!renderer || g_canvas) return;
    if (w < 200) w = 200;          // 荒谬尺寸兜底，别让后面除零
    if (h < 150) h = 150;

    g_renderer = renderer;
    g_w = w;
    g_h = h;

    // 缩小/放大都用线性过滤：手机上多是 1.1x~3x 的非整数倍，
    // nearest 会让文字和 UI 边框出现断行、毛边。
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");

    g_canvas = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
                                 SDL_TEXTUREACCESS_TARGET, g_w, g_h);
    if (!g_canvas) {
        CANVAS_LOG("[CANVAS] 建 %dx%d 目标纹理失败：%s", g_w, g_h, SDL_GetError());
        return;
    }
    SDL_SetTextureBlendMode(g_canvas, SDL_BLENDMODE_NONE);
    if (SDL_SetRenderTarget(renderer, g_canvas) != 0) {
        CANVAS_LOG("[CANVAS] 设为渲染目标失败：%s", SDL_GetError());
    }
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    // 自检：画布尺寸和屏幕尺寸都打出来，真机上"有黑边/画面偏"一眼能对上
    {
        int ow = 0, oh = 0;
        SDL_GetRendererOutputSize(renderer, &ow, &oh);
        // 先按当前输出尺寸记一份合成矩形：第一帧之前进来的触摸也能反算对
        if (ow > 0 && oh > 0) { g_dst.x = 0; g_dst.y = 0; g_dst.w = ow; g_dst.h = oh; }
        CANVAS_LOG("[CANVAS] 画布 %dx%d，屏幕输出 %dx%d（铺满，缩放 %.3fx %.3fx）",
                   g_w, g_h, ow, oh,
                   ow > 0 ? (float)ow / (float)g_w : 0.0f,
                   oh > 0 ? (float)oh / (float)g_h : 0.0f);
    }
}

// 由 Composite 计算并缓存：画布 -> 屏幕像素的铺满矩形
static void UpdateDst(SDL_Renderer* renderer)
{
    int ow = 0, oh = 0;
    SDL_GetRendererOutputSize(renderer, &ow, &oh);
    if (ow <= 0 || oh <= 0) return;      // 拿不到就沿用上一次的矩形

    // 铺满而不是"等比留黑边"：画布宽高比就是按屏幕算出来的（像素/密度，横竖同比例），
    // 所以这里两个方向各自铺满＝等比放大。窗口被系统改小（导航栏）时也只是轻微拉伸。
    g_dst.x = 0;
    g_dst.y = 0;
    g_dst.w = ow;
    g_dst.h = oh;
}

void Composite(SDL_Renderer* renderer)
{
    if (!renderer) return;
    static int dbg = 0;
    if (!g_canvas || renderer != g_renderer)
    {
        if (dbg < 3) { dbg++; CANVAS_LOG("[CANVAS] 直画 纹理=%p 渲染器=%p 记录=%p", (void*)g_canvas, (void*)renderer, (void*)g_renderer); }
        SDL_RenderPresent(renderer);
        return;
    }

    // 诊断：正常情况下进到这里时，当前渲染目标必须还是画布。
    // 若被引擎的离屏渲染改成了 nullptr，说明有人没还原，这一帧其实画在后缓冲上。
    SDL_Texture* cur = SDL_GetRenderTarget(renderer);
    static int clearCnt = 0;
    if (cur != g_canvas && clearCnt < 5) {
        clearCnt++;
        CANVAS_LOG("[CANVAS] 警告：合成时渲染目标已被改成 %p（应为 %p）", (void*)cur, (void*)g_canvas);
    }

    SDL_SetRenderTarget(renderer, nullptr);

    // 先量窗口尺寸，再算目标矩形（此时渲染目标为空，拿到的是真实窗口尺寸）
    UpdateDst(renderer);

    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    SDL_RenderCopy(renderer, g_canvas, nullptr, &g_dst);
    SDL_RenderPresent(renderer);

    // 交还给引擎继续画下一帧
    SDL_SetRenderTarget(renderer, g_canvas);
}

bool WindowToGame(int& x, int& y)
{
    if (!g_canvas || g_dst.w <= 0 || g_dst.h <= 0) return false;

    // 铺满：x/y 两个方向各自反算（和 Composite 用同一个矩形）
    const float sx = (float)g_dst.w / (float)g_w;
    const float sy = (float)g_dst.h / (float)g_h;
    if (sx <= 0.0f || sy <= 0.0f) return false;

    float fx = ((float)x - (float)g_dst.x) / sx;
    float fy = ((float)y - (float)g_dst.y) / sy;
    if (fx < 0.0f) fx = 0.0f;
    if (fy < 0.0f) fy = 0.0f;
    if (fx > (float)(g_w - 1)) fx = (float)(g_w - 1);
    if (fy > (float)(g_h - 1)) fy = (float)(g_h - 1);
    x = (int)(fx + 0.5f);
    y = (int)(fy + 0.5f);
    return true;
}

} // namespace canvas
