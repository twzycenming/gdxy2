// GraphTransform.h  —— 世界层全局 2D 变换（对应 Lua 的 引擎.置变换矩阵）
#pragma once
#include <SDL2/SDL.h>

namespace GT {

// 以 (cx,cy) 为中心：先按 (hscale,vscale) 缩放，再旋转 rotRad（弧度，屏幕 y 向下时顺时针为正），
// 最后整体平移 (dx,dy)。所有参数为 0 时表示复位成恒等变换（与 Lua 版语义一致）。
void Set(float cx, float cy, float dx, float dy, float rotRad, float hscale, float vscale);
void Reset();
bool Active();

// 变换开启后，视野会比原来多露出多少像素（用来扩大地图块 / NPC / 遮罩的可见范围）
int ExtraMargin(int winW, int winH);

// 世界层(未变换的屏幕坐标) <-> 实际屏幕坐标；未启用变换时原样返回
void MapPoint(float x, float y, float& ox, float& oy);
void UnmapPoint(float x, float y, float& ox, float& oy);

// 世界层绘制统一出口：src 可为 NULL，dst 是"未变换"的屏幕矩形
void Draw(SDL_Renderer* r, SDL_Texture* tex, const SDL_Rect* src, const SDL_Rect* dst,
          SDL_RendererFlip flip = SDL_FLIP_NONE);

} // namespace GT
