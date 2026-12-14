#include "MapDotTransition.hpp"
#include "core/utils.hpp"

#include <algorithm>
#include <cstdlib>
#include <cmath>

// 诊断：GDXY2_TRANSLOG=1 打印模式/用时/帧数/慢帧，用来分"速度问题"还是"掉帧问题"
static bool  g_transLog = (getenv("GDXY2_TRANSLOG") != nullptr);
static int   g_frames   = 0;
static int   g_stall    = 0;
static float g_maxDtMs  = 0.f;
static int   g_modeNo   = 0;
static bool  g_dumped   = true;

// 指定模式做 A/B：GDXY2_TRANS_MODE=1..4（默认和 Lua 一样随机）
static int EnvMode()
{
    const char* s = getenv("GDXY2_TRANS_MODE");
    if (!s) return 0;
    int m = atoi(s);
    return (m >= 1 && m <= 4) ? m : 0;
}

bool MapDotTransition::Init(
    SDL_Renderer* renderer,
    SDL_Texture* texture,
    int w,
    int h)
{
    Clear();

    mTexture = texture;

    if(mTexture)
        SDL_SetTextureAlphaMod(mTexture, 255);

    // GDXY2_NOTRANS=1：直接硬切，完全照 Lua 现在的切图行为（Lua 切图并没过场）
    if(getenv("GDXY2_NOTRANS") != nullptr)
    {
        return true;
    }

    mWidth  = w;
    mHeight = h;

    int mode = EnvMode();
    if(mode == 0) mode = 1 + rand() % 4;   // Lua: math.random(4)

    mElapsed    = 0.f;
    mFinished   = false;
    mFirstFrame = true;
    mScale      = 1.f;
    mAlpha      = 255.f;

    switch(mode)
    {
        case 1:  mMode = STRIP_DOWN; break;
        case 2:  mMode = SHRINK_BR;  break;
        case 3:  mMode = FADE_OUT;   break;
        default: mMode = ROW_SWEEP;  break;
    }

    //----------------------------------
    // 模式1：切条随机向下（5 像素一条，各条速度 400~800 像素/秒）
    //----------------------------------

    if(mMode == STRIP_DOWN)
    {
        for(int x=0; x<w; x+=5)
        {
            Slice s;

            s.src = { x, 0, std::min(5, w-x), h };

            s.x = (float)x;
            s.y = 0.f;
            s.vx = 0.f;
            s.vy = (float)(40 + rand() % 41) * 10.f;   // Lua: math.random(40,80)*10

            mSlices.push_back(s);
        }
    }

    //----------------------------------
    // 模式4：左右线横条移动（每行 1 像素，奇数行向左、偶数行向右，宽/秒）
    //----------------------------------

    else if(mMode == ROW_SWEEP)
    {
        const float speed = (float)w;   // Lua: 移动(dt * _w, ...)

        for(int y=0; y<h; y++)
        {
            Slice s;

            s.src = { 0, y, w, 1 };

            s.x = 0.f;
            s.y = (float)y;
            s.vx = ((y % 2) == 0) ? -speed : speed;   // Lua 的 i 从 1 开始，i%2==1 → 向左
            s.vy = 0.f;

            mSlices.push_back(s);
        }
    }

    if(g_transLog)
    {
        g_frames  = 0;
        g_stall   = 0;
        g_maxDtMs = 0.f;
        g_modeNo  = mode;
        g_dumped  = false;
    }
    // 常开一行（切图很少发生，不受 GDXY2_TRANSLOG 控制）：
    //   真机上"切图没特效"要么是纹理为 null，要么是没画进当前渲染目标，这行能直接分辨。
    Log("[TRANS] 开始 模式%d 快照纹理=%p 屏幕%dx%d\n", mode, (void*)mTexture, w, h);

    return true;
}

void MapDotTransition::Update(float dt)
{
    if(mFinished)
        return;

    if(dt <= 0.f) return;

    // Init 紧跟切图那个长帧（载入新图的时间），第一帧不推进
    if(mFirstFrame)
    {
        mFirstFrame = false;
        return;
    }

    if(g_transLog)
    {
        const float ms = dt * 1000.f;
        g_frames++;
        if(ms > g_maxDtMs) g_maxDtMs = ms;
        if(ms > 33.f)     g_stall++;
    }

    // 卡顿保护：单帧最多按 50ms 推进
    if(dt > 0.05f) dt = 0.05f;

    mElapsed += dt;

    //----------------------------------
    // 模式1：全部条子都落到屏幕下沿以外才算完（Lua 的判定）
    //----------------------------------

    if(mMode == STRIP_DOWN)
    {
        bool allOut = true;

        for(auto& s : mSlices)
        {
            if(s.y < (float)(mHeight + 50))
                s.y += s.vy * dt;      // Lua: 坐标:移动(dt * v.dt, (x, 高度+50))

            if(s.y < (float)mHeight)
                allOut = false;
        }

        mFinished = allOut;
    }

    //----------------------------------
    // 模式2：s = s - dt，1 秒缩到 0
    //----------------------------------

    else if(mMode == SHRINK_BR)
    {
        mScale -= dt;

        if(mScale <= 0.f)
        {
            mScale    = 0.f;
            mFinished = true;
        }
    }

    //----------------------------------
    // 模式3：a = a - dt * 500
    //----------------------------------

    else if(mMode == FADE_OUT)
    {
        mAlpha -= dt * 500.f;

        if(mAlpha <= 0.f)
        {
            mAlpha    = 0.f;
            mFinished = true;
        }
    }

    //----------------------------------
    // 模式4：横条扫出屏幕（Lua 判定看第一条）
    //----------------------------------

    else if(mMode == ROW_SWEEP)
    {
        for(auto& s : mSlices)
        {
            s.x += s.vx * dt;

            if(s.vx < 0.f && s.x < -(float)mWidth)  s.x = -(float)mWidth;
            if(s.vx > 0.f && s.x >  (float)mWidth)  s.x =  (float)mWidth;
        }

        if(!mSlices.empty() && mSlices[0].x <= -(float)mWidth)
            mFinished = true;
    }

    if(mFinished && g_transLog && !g_dumped)
    {
        g_dumped = true;
        Log("[TRANS] 模式%d 用时%.0fms 帧数%d 慢帧(dt>33ms)%d 最大帧%.0fms\n",
            g_modeNo, mElapsed * 1000.f, g_frames, g_stall, g_maxDtMs);
    }
}

void MapDotTransition::Render(SDL_Renderer* renderer)
{
    if(mFinished || !mTexture)
        return;

    // 首帧自检：确认真的画了一刀（画在哪个目标上、纹理是不是空）
    {
        static const void* s_drawnFor = nullptr;
        if (s_drawnFor != (const void*)mTexture)
        {
            s_drawnFor = (const void*)mTexture;
            Log("[TRANS] 首帧绘制 模式%d 纹理=%p 渲染目标=%p\n", (int)mMode,
                (void*)mTexture, (void*)SDL_GetRenderTarget(renderer));
        }
    }

    //----------------------------------
    // 模式1 / 模式4：按条子画
    //----------------------------------

    if(mMode == STRIP_DOWN || mMode == ROW_SWEEP)
    {
        SDL_SetTextureAlphaMod(mTexture, 255);

        for(auto& s : mSlices)
        {
            SDL_Rect dst =
            {
                (int)std::lround(s.x),
                (int)std::lround(s.y),
                s.src.w,
                s.src.h
            };

            SDL_RenderCopy(renderer, mTexture, &s.src, &dst);
        }
    }

    //----------------------------------
    // 模式2：锚在右下角缩放
    //----------------------------------

    else if(mMode == SHRINK_BR)
    {
        if(mScale <= 0.f)
            return;

        SDL_SetTextureAlphaMod(mTexture, 255);

        int nw = (int)(mWidth  * mScale);
        int nh = (int)(mHeight * mScale);

        SDL_Rect dst =
        {
            mWidth  - nw,
            mHeight - nh,
            nw,
            nh
        };

        SDL_RenderCopy(renderer, mTexture, nullptr, &dst);
    }

    //----------------------------------
    // 模式3：整屏淡出
    //----------------------------------

    else if(mMode == FADE_OUT)
    {
        Uint8 a = (Uint8)std::lround(mAlpha);

        SDL_SetTextureAlphaMod(mTexture, a);

        SDL_Rect dst = { 0, 0, mWidth, mHeight };

        SDL_RenderCopy(renderer, mTexture, nullptr, &dst);
    }
}

bool MapDotTransition::IsFinished() const
{
    return mFinished;
}

void MapDotTransition::Clear()
{
    mSlices.clear();
    mTexture    = nullptr;
    mWidth      = 0;
    mHeight     = 0;
    mElapsed    = 0.f;
    mScale      = 1.f;
    mAlpha      = 255.f;
    mFinished   = true;
    mFirstFrame = true;
}
