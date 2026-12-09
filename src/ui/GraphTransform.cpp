// GraphTransform.cpp
#include "GraphTransform.h"

#include <cmath>
#include <algorithm>

namespace
{
bool  gActive = false;
float gCx = 0.0f, gCy = 0.0f;      // 变换中心
float gDx = 0.0f, gDy = 0.0f;      // 中心偏移
float gRot = 0.0f;                 // 弧度
float gSx = 1.0f, gSy = 1.0f;      // 缩放

inline float RAD2DEG(float r) { return r * 57.2957795f; }
}

namespace GT {

void Set(float cx, float cy, float dx, float dy, float rotRad, float hscale, float vscale)
{
    if (cx == 0 && cy == 0 && dx == 0 && dy == 0 && rotRad == 0 && hscale == 0 && vscale == 0)
    {
        Reset();
        return;
    }
    gCx = cx; gCy = cy;
    gDx = dx; gDy = dy;
    gRot = rotRad;
    gSx = (hscale == 0) ? 1.0f : hscale;
    gSy = (vscale == 0) ? 1.0f : vscale;
    gActive = true;
}

void Reset()
{
    gActive = false;
    gCx = gCy = gDx = gDy = gRot = 0.0f;
    gSx = gSy = 1.0f;
}

bool Active()
{
    return gActive;
}

void MapPoint(float x, float y, float& ox, float& oy)
{
    if (!gActive) { ox = x; oy = y; return; }
    float rx = (x - gCx) * gSx;
    float ry = (y - gCy) * gSy;
    float c = (float)cos(gRot);
    float s = (float)sin(gRot);
    ox = gCx + gDx + rx * c - ry * s;
    oy = gCy + gDy + rx * s + ry * c;
}

void UnmapPoint(float x, float y, float& ox, float& oy)
{
    if (!gActive) { ox = x; oy = y; return; }
    float rx = x - (gCx + gDx);
    float ry = y - (gCy + gDy);
    float c = (float)cos(gRot);
    float s = (float)sin(gRot);
    float qx =  rx * c + ry * s;     // 逆旋转
    float qy = -rx * s + ry * c;
    ox = gCx + (gSx == 0.0f ? qx : qx / gSx);
    oy = gCy + (gSy == 0.0f ? qy : qy / gSy);
}

int ExtraMargin(int winW, int winH)
{
    if (!gActive) return 0;
    float x0, y0, x1, y1;
    UnmapPoint(0.0f, 0.0f, x0, y0);
    UnmapPoint((float)winW, (float)winH, x1, y1);
    if (x0 > x1) std::swap(x0, x1);
    if (y0 > y1) std::swap(y0, y1);
    int m = 0;
    if (x0 < 0.0f)                  m = std::max(m, (int)ceil(-x0));
    if (y0 < 0.0f)                  m = std::max(m, (int)ceil(-y0));
    if (x1 > (float)winW)           m = std::max(m, (int)ceil(x1 - (float)winW));
    if (y1 > (float)winH)           m = std::max(m, (int)ceil(y1 - (float)winH));
    return m;
}

void Draw(SDL_Renderer* r, SDL_Texture* tex, const SDL_Rect* src, const SDL_Rect* dst, SDL_RendererFlip flip)
{
    if (!r || !tex || !dst)
        return;

    if (!gActive)
    {
        SDL_RenderCopyEx(r, tex, src, dst, 0.0, nullptr, flip);
        return;
    }

    if (gRot == 0.0f)
    {
        // 无旋转：按四条边精确映射，保证相邻地图块之间不会出现 1px 缝
        float ax, ay, bx, by;
        MapPoint((float)dst->x, (float)dst->y, ax, ay);
        MapPoint((float)(dst->x + dst->w), (float)(dst->y + dst->h), bx, by);
        int x0 = (int)lround(ax), y0 = (int)lround(ay);
        int x1 = (int)lround(bx), y1 = (int)lround(by);
        SDL_Rect nd = { x0, y0, std::max(1, x1 - x0), std::max(1, y1 - y0) };
        SDL_RenderCopyEx(r, tex, src, &nd, 0.0, nullptr, flip);
        return;
    }

    // 有旋转：把精灵中心搬到变换后的位置，尺寸按缩放，再绕自身中心旋转
    float scx = dst->x + dst->w * 0.5f;
    float scy = dst->y + dst->h * 0.5f;
    float px, py;
    MapPoint(scx, scy, px, py);
    int w2 = std::max(1, (int)lround(dst->w * gSx));
    int h2 = std::max(1, (int)lround(dst->h * gSy));
    SDL_Rect nd = { (int)lround(px - w2 * 0.5f), (int)lround(py - h2 * 0.5f), w2, h2 };
    SDL_Point ctr = { w2 / 2, h2 / 2 };
    SDL_RenderCopyEx(r, tex, src, &nd, RAD2DEG(gRot), &ctr, flip);
}

} // namespace GT
