#include "ui/UiDraw.h"
#include "GraphTransform.h"

#include <algorithm>

namespace UiDraw
{

void Fill(SDL_Renderer* r, int x, int y, int w, int h,
          Uint8 cr, Uint8 cg, Uint8 cb, Uint8 ca)
{
    if (!r || w <= 0 || h <= 0) return;
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, cr, cg, cb, ca);
    SDL_Rect rc{ x, y, w, h };
    SDL_RenderFillRect(r, &rc);
}

void Frame(SDL_Renderer* r, int x, int y, int w, int h,
           Uint8 cr, Uint8 cg, Uint8 cb, Uint8 ca)
{
    Fill(r, x,         y,         w, 1, cr, cg, cb, ca);
    Fill(r, x,         y + h - 1, w, 1, cr, cg, cb, ca);
    Fill(r, x,         y,         1, h, cr, cg, cb, ca);
    Fill(r, x + w - 1, y,         1, h, cr, cg, cb, ca);
}

void NineSlice(SDL_Renderer* r, SDL_Texture* tex, int texW, int texH,
               int x, int y, int w, int h, int border)
{
    if (!r || !tex || texW <= 0 || texH <= 0 || w <= 0 || h <= 0) return;

    // 边框不能超过源图的一半，也不能超过目标的一半
    int b = border;
    b = std::min(b, std::min(texW / 2, texH / 2));
    b = std::min(b, std::min(w / 2, h / 2));
    if (b <= 0)
    {
        SDL_Rect dst{ x, y, w, h };
        GT::Draw(r, tex, nullptr, &dst, SDL_FLIP_NONE);
        return;
    }

    const int mx = texW - b * 2;          // 源图中段宽
    const int my = texH - b * 2;          // 源图中段高
    const int dw = w - b * 2;             // 目标中段宽
    const int dh = h - b * 2;             // 目标中段高

    const int sx[3] = { 0, b, texW - b };
    const int sy[3] = { 0, b, texH - b };
    const int sw[3] = { b, mx, b };
    const int sh[3] = { b, my, b };
    const int dx[3] = { x, x + b, x + w - b };
    const int dy[3] = { y, y + b, y + h - b };
    const int dwid[3] = { b, dw, b };
    const int dhei[3] = { b, dh, b };

    for (int row = 0; row < 3; ++row)
    {
        for (int col = 0; col < 3; ++col)
        {
            if (sw[col] <= 0 || sh[row] <= 0 || dwid[col] <= 0 || dhei[row] <= 0)
                continue;
            SDL_Rect src{ sx[col], sy[row], sw[col], sh[row] };
            SDL_Rect dst{ dx[col], dy[row], dwid[col], dhei[row] };
            GT::Draw(r, tex, &src, &dst, SDL_FLIP_NONE);
        }
    }
}

namespace
{
// 把源图 sw×sh 的区域在 dw×dh 的目标里平铺（最后一列/行裁掉多余部分）
void Tile(SDL_Renderer* r, SDL_Texture* tex,
          int sx, int sy, int sw, int sh,
          int dx, int dy, int dw, int dh)
{
    if (!r || !tex || sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) return;
    for (int yy = 0; yy < dh; yy += sh)
    {
        const int ch = (yy + sh <= dh) ? sh : (dh - yy);
        for (int xx = 0; xx < dw; xx += sw)
        {
            const int cw = (xx + sw <= dw) ? sw : (dw - xx);
            SDL_Rect src{ sx, sy, cw, ch };
            SDL_Rect dst{ dx + xx, dy + yy, cw, ch };
            SDL_RenderCopy(r, tex, &src, &dst);
        }
    }
}
} // namespace

void NineSliceTiled(SDL_Renderer* r, SDL_Texture* tex, int texW, int texH,
                    int x, int y, int w, int h,
                    int p1, int p2, int p3, int p4, int sideY)
{
    if (!r || !tex || texW <= 0 || texH <= 0 || w <= 0 || h <= 0) return;
    // 参数收口：四角不能相互吃掉，也不能超过目标尺寸
    p1 = std::min(p1, std::min(texW / 2, w / 2));
    p2 = std::min(p2, std::min(texW / 2, w / 2));
    p3 = std::min(p3, std::min(texH / 2, h / 2));
    p4 = std::min(p4, std::min(texH / 2, h / 2));
    if (p1 <= 0 || p2 <= 0 || p3 <= 0 || p4 <= 0)
    {
        SDL_Rect dst{ x, y, w, h };
        SDL_RenderCopy(r, tex, nullptr, &dst);
        return;
    }
    sideY = std::max(p1, std::min(sideY, texH - p4 - 1));

    // ① 左上角 / ② 上中（平铺）/ ③ 右上角
    {
        SDL_Rect src{ 0, 0, p1, p1 };
        SDL_Rect dst{ x, y, p1, p1 };
        SDL_RenderCopy(r, tex, &src, &dst);
    }
    Tile(r, tex, p1, 0, texW - p1 - p2, p1, x + p1, y, w - p1 - p2, p1);
    {
        SDL_Rect src{ texW - p2, 0, p2, p2 };
        SDL_Rect dst{ x + w - p2, y, p2, p2 };
        SDL_RenderCopy(r, tex, &src, &dst);
    }

    // ④ 左中（平铺，起始行 sideY）
    Tile(r, tex, 0, sideY, p1, texH - sideY - p3, x, y + sideY, p1, h - sideY - p3);

    // ⑤ 中心（平铺）
    Tile(r, tex, p1, p1, texW - p1 - p2, texH - p1 - p3,
         x + p1, y + p1, w - p1 - p2, h - p1 - p3);

    // ⑥ 右中（平铺，起始行 sideY）
    Tile(r, tex, texW - p2, sideY, p2, texH - sideY - p4,
         x + w - p2, y + sideY, p2, h - sideY - p4);

    // ⑦ 左下角 / ⑧ 下中（平铺）/ ⑨ 右下角
    {
        SDL_Rect src{ 0, texH - p3, p3, p3 };
        SDL_Rect dst{ x, y + h - p3, p3, p3 };
        SDL_RenderCopy(r, tex, &src, &dst);
    }
    Tile(r, tex, p3, texH - p3, texW - p3 - p4, p3,
         x + p3, y + h - p3, w - p3 - p4, p3);
    {
        SDL_Rect src{ texW - p4, texH - p4, p4, p4 };
        SDL_Rect dst{ x + w - p4, y + h - p4, p4, p4 };
        SDL_RenderCopy(r, tex, &src, &dst);
    }
}

void StretchWidth(SDL_Renderer* r, SDL_Texture* tex, int texW, int texH,
                  int x, int y, int w, int p1, int p2)
{
    if (!r || !tex || texW <= 0 || texH <= 0 || w <= 0) return;
    if (w == texW)
    {
        SDL_Rect dst{ x, y, texW, texH };
        SDL_RenderCopy(r, tex, nullptr, &dst);
        return;
    }
    p1 = std::min(p1, std::min(texW, w));
    p2 = std::min(p2, std::min(texW, w));
    if (p1 + p2 > w) p2 = std::max(0, w - p1);
    if (p1 + p2 > texW) p1 = std::max(0, texW - p2);
    const int swMid = texW - p1 - p2;
    const int dwMid = w - p1 - p2;
    if (p1 > 0)
    {
        SDL_Rect src{ 0, 0, p1, texH };
        SDL_Rect dst{ x, y, p1, texH };
        SDL_RenderCopy(r, tex, &src, &dst);
    }
    if (p2 > 0)
    {
        SDL_Rect src{ texW - p2, 0, p2, texH };
        SDL_Rect dst{ x + w - p2, y, p2, texH };
        SDL_RenderCopy(r, tex, &src, &dst);
    }
    if (swMid <= 0 || dwMid <= 0) return;
    if (dwMid <= swMid)
    {
        // lua：目标比源窄时直接裁中间段
        SDL_Rect src{ p1, 0, dwMid, texH };
        SDL_Rect dst{ x + p1, y, dwMid, texH };
        SDL_RenderCopy(r, tex, &src, &dst);
    }
    else
    {
        // lua：目标比源宽时中间段平铺
        for (int xx = 0; xx < dwMid; xx += swMid)
        {
            const int cw = (xx + swMid <= dwMid) ? swMid : (dwMid - xx);
            SDL_Rect src{ p1, 0, cw, texH };
            SDL_Rect dst{ x + p1 + xx, y, cw, texH };
            SDL_RenderCopy(r, tex, &src, &dst);
        }
    }
}

void StretchWidthHeight(SDL_Renderer* r, SDL_Texture* tex, int texW, int texH,
                        int x, int y, int w, int h, int p1, int p2)
{
    if (!r || !tex || texW <= 0 || texH <= 0 || w <= 0 || h <= 0) return;
    p1 = std::min(p1, std::min(texW, w));
    p2 = std::min(p2, std::min(texW, w));
    if (p1 + p2 > w) p2 = std::max(0, w - p1);
    if (p1 + p2 > texW) p1 = std::max(0, texW - p2);
    const int swMid = texW - p1 - p2;
    const int dwMid = w - p1 - p2;
    auto drawPart = [&](int sx, int sw, int dx, int dw, bool tileW) {
        if (sw <= 0 || dw <= 0) return;
        if (!tileW)
        {
            SDL_Rect src{ sx, 0, sw, texH };
            SDL_Rect dst{ dx, y, dw, h };
            SDL_RenderCopy(r, tex, &src, &dst);
            return;
        }
        for (int xx = 0; xx < dw; xx += sw)
        {
            const int cw = (xx + sw <= dw) ? sw : (dw - xx);
            SDL_Rect src{ sx, 0, cw, texH };
            SDL_Rect dst{ dx + xx, y, cw, h };
            SDL_RenderCopy(r, tex, &src, &dst);
        }
    };
    drawPart(0, p1, x, p1, false);
    drawPart(texW - p2, p2, x + w - p2, p2, false);
    if (swMid > 0 && dwMid > 0)
    {
        if (dwMid <= swMid)
            drawPart(p1, dwMid, x + p1, dwMid, false);
        else
            drawPart(p1, swMid, x + p1, dwMid, true);
    }
}

void Blit(SDL_Renderer* r, SDL_Texture* tex, const SDL_Rect* src, const SDL_Rect* dst)
{
    if (!r || !tex || !dst) return;
    SDL_RenderCopy(r, tex, src, dst);
}

int TipX(int mx, int w, int screenW, int gap)
{
    // 完整放在指针左侧最优先（指针向右下伸，左边永远不会压住提示）
    int x = (mx - w - gap >= 0) ? (mx - w - gap) : (mx + gap);
    if (x + w > screenW) x = screenW - w;
    if (x < 0) x = 0;
    return x;
}

int TipY(int my, int h, int screenH, bool preferBelow, int gap, int belowOffset)
{
    int y;
    if (preferBelow)
    {
        y = my + (belowOffset > 0 ? belowOffset : gap);
        if (y + h > screenH) y = my - h - gap;    // 底部放不下 → 指针上方
    }
    else
    {
        y = my - h - gap;
        if (y < 0) y = my + gap;                  // 顶部放不下 → 指针下方
    }
    if (y < 0) y = 0;
    if (y + h > screenH) y = screenH - h;
    return y;
}

} // namespace UiDraw
