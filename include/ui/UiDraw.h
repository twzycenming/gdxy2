#pragma once
// ============================================================================
//  UiDraw.h -- 窗口层公用绘制小工具
//  · NineSlice：把 lua 的"拉伸图像_宽高"（九宫拉伸）搬到 SDL，保住四角不糊
//    （lua 抗性.lua / 道具.lua 的背景都是 生成精灵(宽,高, 取拉伸图像_宽高(...)) 这一套）
//  · Frame：无贴图时的 1px 边框兜底（素材缺失也不至于窗口全看不见）
// ============================================================================

#include <SDL2/SDL.h>

namespace UiDraw
{
// 用贴图做九宫拉伸：四角原样，四边单轴拉伸，中心平铺拉伸
void NineSlice(SDL_Renderer* r, SDL_Texture* tex, int texW, int texH,
               int x, int y, int w, int h, int border = 12);

// lua 取拉伸图像_宽高 的 1:1 版本（资源.lua 的 p1/p2/p3/p4）：
//   p1=左上角边长、p2=右上角边长、p3=左下角边长、p4=右下角边长；
//   比源图大时中段按“平铺”重复，不是拉伸；sideY = 左右两条中段从源图哪一行开始取
//   （普通界面底.tcp 的 p1=110，但左右中段是从 y=45 开始平铺，lua 里有专门分支）。
void NineSliceTiled(SDL_Renderer* r, SDL_Texture* tex, int texW, int texH,
                    int x, int y, int w, int h,
                    int p1, int p2, int p3, int p4, int sideY);

// lua 取拉伸图像_宽度（资源.lua）：保持源图高度，仅左右 p1/p2 原样、中间按宽度裁切或平铺
//   （列表框标题.tcp p1=p2=25 高 20；标签栏底图.tcp p1=p2=13 高 10）
void StretchWidth(SDL_Renderer* r, SDL_Texture* tex, int texW, int texH,
                  int x, int y, int w, int p1, int p2);

// 同上，但目标高度 h 与源图高度不同时先把整张图缩放到 h（lua 红木中按钮：按钮.tcp 先拉伸(85,26) 再按宽度拉伸）
void StretchWidthHeight(SDL_Renderer* r, SDL_Texture* tex, int texW, int texH,
                        int x, int y, int w, int h, int p1, int p2);

// 直接缩放贴图（窗口层用，不经过 GT 地图变换）：src 为 NULL 表示整张
void Blit(SDL_Renderer* r, SDL_Texture* tex, const SDL_Rect* src, const SDL_Rect* dst);

// 边框（四边 1px），用于素材缺失时的兜底/输入框
void Frame(SDL_Renderer* r, int x, int y, int w, int h,
           Uint8 cr, Uint8 cg, Uint8 cb, Uint8 ca = 255);

// 半透明填充
void Fill(SDL_Renderer* r, int x, int y, int w, int h,
          Uint8 cr, Uint8 cg, Uint8 cb, Uint8 ca = 255);

// ---- 悬停提示定位（lua 提示控件在鼠标层之上；这里再保证指针不压住提示框）----
//   横向：鼠标左侧放得下整框 → 放左侧（右边缘贴鼠标）；否则放右侧；最后夹在屏幕内。
int TipX(int mx, int w, int screenW, int gap = 8);

//   纵向：preferBelow=true 先放鼠标下方（belowOffset 是 lua 给的下方偏移），
//         下方放不下 → 翻到鼠标上方；preferBelow=false 先放上方，上方放不下 → 翻到下方。
int TipY(int my, int h, int screenH, bool preferBelow, int gap = 8, int belowOffset = 0);
}
