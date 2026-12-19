#include "DropDown.h"
#include "TextRender.h"
#include "UiDraw.h"
#include "utils.hpp"

#include <fstream>
#include <iterator>

namespace
{
bool ReadLooseTcp(const char* rel, std::vector<uint8_t>& out)
{
    std::ifstream in(ResDataPathGbk(rel).c_str(), std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return !out.empty();
}

const int kBorder = 8;                         // border.tcp 九宫边距（与频道下拉一致）
const SDL_Color kBackColor{   0,   0,   0, 205 };
const SDL_Color kBackHover{  28,  22,  16, 232 };
const SDL_Color kRowHover {  73, 133, 133, 255 };
const SDL_Color kSelText  { 255, 235, 170, 255 };
const SDL_Color kNorText  { 255, 255, 255, 255 };
} // namespace

bool DropDownMenu::Init(SDL_Renderer* r, const char* tcp)
{
    r_ = r;
    ready_ = false;
    std::vector<uint8_t> bytes;
    if (!r || !ReadLooseTcp(tcp, bytes) ||
        !bg_.LoadFromMemory(r, bytes.data(), bytes.size()))
    {
        Log("[DROPDOWN] 公共下拉框素材缺失: %s（用纯黑底兜底）\n", tcp);
        return false;
    }
    ready_ = true;
    return true;
}

void DropDownMenu::LayoutAbove(const SDL_Rect& anchor, int popupW, int rowH,
                               int padTop, int padX, int gap)
{
    const int n = (int)items_.size();
    const int padBottom = 2;
    int h = padTop + n * rowH + padBottom;
    // 频道菜单固定 40x115：6 行 *18=108 + 5 + 2 =115，正好等于原来手算的高度。
    // 分辨率 5 档 *24=120 + 0 + 0（另行用 SetPopupRect 给精确高度）。
    popup_.w = popupW;
    popup_.h = h;
    popup_.x = anchor.x;
    popup_.y = anchor.y - h - gap;
    rowH_ = rowH;
    padTop_ = padTop;
    padX_ = padX;
}

void DropDownMenu::SetPopupRect(const SDL_Rect& popup, int rowH, int padTop, int padX)
{
    popup_ = popup;
    rowH_ = rowH;
    padTop_ = padTop;
    padX_ = padX;
}

SDL_Rect DropDownMenu::RowRect(int idx) const
{
    return SDL_Rect{
        popup_.x + padX_,
        popup_.y + padTop_ + idx * rowH_,
        popup_.w - padX_ * 2,
        rowH_
    };
}

int DropDownMenu::RowAt(int mx, int my) const
{
    if (popup_.w <= 0 || popup_.h <= 0 || items_.empty()) return -1;
    if (mx < popup_.x || mx >= popup_.x + popup_.w ||
        my < popup_.y || my >= popup_.y + popup_.h) return -1;
    const int rel = my - (popup_.y + padTop_);
    if (rel < 0) return -1;
    const int i = rel / rowH_;
    return (i >= 0 && i < (int)items_.size()) ? i : -1;
}

void DropDownMenu::RenderFrame(SDL_Renderer* r, const SDL_Rect& dst, bool hoverHighlight) const
{
    if (!r || dst.w <= 0 || dst.h <= 0) return;

    const SDL_Color& bg = hoverHighlight ? kBackHover : kBackColor;
    UiDraw::Fill(r, dst.x, dst.y, dst.w, dst.h, bg.r, bg.g, bg.b, bg.a);

    const WasFrame* f = ready_ ? bg_.GetFrame(0) : nullptr;
    if (f && f->tex && f->width > 0 && f->height > 0)
        UiDraw::NineSlice(r, f->tex, f->width, f->height,
                          dst.x, dst.y, dst.w, dst.h, kBorder);
}

void DropDownMenu::RenderPopup(SDL_Renderer* r) const
{
    if (!r || popup_.w <= 0 || popup_.h <= 0 || items_.empty()) return;

    RenderFrame(r, popup_, false);

    TextStyle st;
    st.size   = style_.textSize;
    st.shadow = style_.textShadow;

    for (int i = 0; i < (int)items_.size(); ++i)
    {
        const SDL_Rect row = RowRect(i);
        if (i == hover_)
            UiDraw::Fill(r, row.x, row.y, row.w, row.h,
                         kRowHover.r, kRowHover.g, kRowHover.b, kRowHover.a);

        st.bold  = (i == selected_) && style_.selectedBold;
        st.color = (i == selected_) ? kSelText : kNorText;

        SDL_Rect textRect = row;
        if (style_.centerText)
        {
            st.align = TextAlign::Center;
        }
        else
        {
            st.align = TextAlign::Left;
            textRect.x   += style_.textPadLeft;
            textRect.w   -= style_.textPadLeft;
        }
        TextRender::Get().DrawIn(items_[i], textRect, st);
    }
}