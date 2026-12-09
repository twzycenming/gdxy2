#pragma once
#include <SDL2/SDL.h>
#include <vector>

// 切图过场 —— 对齐 Lua 客户端 辅助/精灵_转场.lua 的四模式实现
//
//   Lua 原文（lua-Client\辅助\精灵_转场.lua）：
//     self.mode = math.random(4)
//     mode1 切条随机向下：x=0,5,10… 每条 5 像素宽，v.dt = math.random(40,80)*10，
//          即 400~800 像素/秒向下，目标 y = 高度+50，全部条子 y >= 高度 才算完
//     mode2 向右下角缩小：s = s - dt（1 秒从 1 缩到 0），锚在右下角
//                        置坐标(宽 - 区域宽度, 高 - 区域高度)
//     mode3 透明渐变：    a = a - dt*500（0.51 秒淡没）
//     mode4 左右线横条移动：每行 1 像素高一条，奇数行向左、偶数行向右，
//                          v.xy:移动(dt * 宽, toxy) → 宽/秒，1 秒扫完一屏
//     更新(dt) 用的是 坐标:移动(dt * 速度, 目标)，即"按像素/秒推进"，与帧率无关。
//
//   原来 C++ 版本是"四角外扩/整屏收缩/像素点/竖条"，每帧固定步进（x-=6、y+=speed），
//   速度直接挂在渲染帧率上；而且四个模式都和 Lua 对不上。这里按 Lua 原文重写。
class MapDotTransition
{
public:

    struct Slice
    {
        SDL_Rect src;
        float x, y;         // 当前位置（浮点，画的时候四舍五入）
        float vx, vy;       // 速度，像素/秒（正负表示方向）
    };

    enum Mode
    {
        STRIP_DOWN = 1, // Lua 模式1：切条随机向下
        SHRINK_BR  = 2, // Lua 模式2：向右下角缩小
        FADE_OUT   = 3, // Lua 模式3：透明渐变
        ROW_SWEEP  = 4  // Lua 模式4：左右线横条移动
    };

    bool Init(SDL_Renderer* renderer,
              SDL_Texture* texture,
              int w,
              int h);

    // dt：秒。内部夹上限，切图那个长帧不会把过场冲过去。
    void Update(float dt);

    void Render(SDL_Renderer* renderer);

    bool IsFinished() const;

    void Clear();

private:

    SDL_Texture* mTexture = nullptr;

    int mWidth  = 0;
    int mHeight = 0;

    float mElapsed = 0.f;   // 已播时间（秒）

    float mScale = 1.f;     // 模式2
    float mAlpha = 255.f;   // 模式3

    Mode mMode = FADE_OUT;

    std::vector<Slice> mSlices;

    bool mFinished   = true;
    bool mFirstFrame = true;
};
