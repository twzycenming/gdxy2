#pragma once
// ============================================================================
//  DropDown.h -- 公共下拉框（主界面左下角频道菜单 / 系统设置分辨率下拉 共用）
//
//  素材统一用主界面左下角下拉框那张 gires/main/border.tcp（36x36，九宫拉伸，
//  边框 8），配色也对齐频道下拉列表：
//    · 底板：黑底 alpha=205 + border.tcp 九宫边框
//    · 悬停行：(73,133,133)
//    · 选中文字：(255,235,170)  其余：(255,255,255)
//  这样系统窗分辨率下拉不再自己手画金色边框/对勾，和主界面左下角下拉框同源。
//  触发按钮本身仍由各调用方提供（频道是 41x25 精灵按钮，分辨率是宽长条），
//  但宽长条触发框也走同一个 RenderFrame()。
// ============================================================================

#include <SDL2/SDL.h>
#include <string>
#include <vector>

#include "Was.h"

class DropDownMenu
{
public:
    struct Style
    {
        int  textSize     = 12;      // 字号
        bool selectedBold = false;   // 选中项是否加粗
        bool textShadow   = true;
        bool centerText   = true;    // true=文字在行内水平居中（频道菜单）；false=左对齐缩进
        int  textPadLeft  = 0;       // centerText=false 时左边缩进（像素）
    };

    bool Init(SDL_Renderer* r, const char* tcp = "gires/main/border.tcp");
    bool Ready() const { return ready_; }

    void SetStyle(const Style& s) { style_ = s; }
    void SetItems(std::vector<std::string> items) { items_ = std::move(items); }
    int  Count() const { return (int)items_.size(); }

    void SetSelected(int idx) { selected_ = idx; }
    int  Selected() const { return selected_; }
    void SetHover(int idx) { hover_ = idx; }
    int  Hover() const { return hover_; }

    // 依据触发框计算弹出列表矩形；up=true 时从触发框上沿往上弹（gap 为离触发框的距离）
    void LayoutAbove(const SDL_Rect& anchor, int popupW, int rowH,
                     int padTop, int padX, int gap = 5);
    // 直接指定弹窗矩形（频道菜单固定 40x115）
    void SetPopupRect(const SDL_Rect& popup, int rowH, int padTop, int padX);

    const SDL_Rect& PopupRect() const { return popup_; }
    SDL_Rect RowRect(int idx) const;
    int  RowAt(int mx, int my) const;

    // 公共外框：黑底 + border.tcp 九宫拉伸（触发框和弹出层共用）
    void RenderFrame(SDL_Renderer* r, const SDL_Rect& dst, bool hoverHighlight = false) const;
    // 弹出列表：外框 + 悬停行 + 文字
    void RenderPopup(SDL_Renderer* r) const;

private:
    SDL_Renderer* r_ = nullptr;
    Was           bg_;
    bool          ready_ = false;
    Style         style_;
    std::vector<std::string> items_;
    int           selected_ = -1;
    int           hover_ = -1;
    SDL_Rect      popup_{ 0, 0, 0, 0 };
    int           rowH_   = 18;
    int           padTop_ = 5;
    int           padX_   = 2;
};