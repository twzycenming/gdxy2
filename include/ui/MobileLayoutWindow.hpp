#pragma once
// ============================================================================
//  MobileLayoutWindow.hpp -- 移动端「两侧边距调节」界面（iPhone 刘海屏专用）
//
//  入口：系统设置窗（SystemWindow）里新增的「边距调节」按钮
//        → 打开本界面（系统窗自己关掉，避免两层窗口叠在一起）
//
//  界面内容（照参考图）：
//     拖动滑块，调整两侧 UI 与屏幕边缘的距离
//     （该调整在主界面和战斗界面同时生效）
//     左侧   近 [========o=====] 远
//     右侧   近 [========o=====] 远
//             [ 重置 ]  [ 退出 ]
//
//  滑块值 = 该侧控件离屏幕边缘的总距离（0..120 px）：
//     0   = 贴边（和 PC/安卓完全一致）
//     44  = iPhone 刘海安全区的默认值
//  实际参与布局的是「总距离 - 系统安全区」这个偏移，写进 gdxy2.ini [MobileUI]，
//  下次启动由 main.cpp 读回来；换一台安全区不同的机器也不会跑偏。
//
//  PC / 安卓：ui::IsMobileUI() 为 false，本界面永远不会被打开，坐标行为不变。
//
//  整个类都在头文件里实现（不新增 .cpp），这样 PC 的工程文件不用改。
// ============================================================================

#include <SDL2/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>

#include "MobileSafeArea.hpp"
#include "TextRender.h"
#include "UIWindow.h"
#include "UiDraw.h"

class MobileLayoutWindow : public UIWindow
{
public:

    static const int kPanelW = 460;
    static const int kPanelH = 152;
    static const int kMaxMargin = 120;   // 滑块上限（px）

    // 数值变化时实时回调：(左侧总距离, 右侧总距离)
    std::function<void(int, int)> onApply;
    // 松手/重置/退出时回调（负责落 gdxy2.ini）
    std::function<void(int, int)> onSave;

    // 本窗不需要素材，没有 Init(renderer,...)：由 RunGame 直接把渲染器交进来
    void SetRenderer(SDL_Renderer* r) { renderer = r; }

    void OpenCentered(int screenW, int screenH)
    {        windowX = (screenW - kPanelW) / 2;
        windowY = (screenH - kPanelH) / 2;
        // 打开时把滑块摆到"当前实际值"：系统安全区 + 上次保存的微调
        leftVal_  = Clamp(ui::BaseLeft()  + ui::AdjLeft());
        rightVal_ = Clamp(ui::BaseRight() + ui::AdjRight());
        dragTrack_ = -1;
        Open();
        Activate();
    }

    int LeftValue()  const { return leftVal_; }
    int RightValue() const { return rightVal_; }

    // ---- 自检入口：GDXY2_MOBILEMARGIN="左,右" 直接套用（不用手点滑块）----
    void ApplyForTest(int l, int r)
    {
        leftVal_  = Clamp(l);
        rightVal_ = Clamp(r);
        Apply();
    }

    void Render() override
    {
        if (!IsOpen() || !renderer) return;

        // 面板底：深色半透明 + 金色 1px 边框（和参考图一致）
        UiDraw::Fill(renderer, windowX, windowY, kPanelW, kPanelH, 14, 12, 10, 236);
        UiDraw::Frame(renderer, windowX, windowY, kPanelW, kPanelH, 120, 96, 48, 255);

        TextStyle title;
        title.size   = 15;
        title.bold   = true;
        title.color  = SDL_Color{ 228, 214, 180, 255 };
        title.align  = TextAlign::Center;
        title.shadow = true;
        TextRender::Get().DrawIn("拖动滑块，调整两侧 UI 与屏幕边缘的距离",
                                 SDL_Rect{ windowX, windowY + 10, kPanelW, 20 }, title);

        TextStyle sub = title;
        sub.size   = 12;
        sub.bold   = false;
        sub.color  = SDL_Color{ 168, 156, 132, 255 };
        TextRender::Get().DrawIn("（该调整在主界面和战斗界面同时生效）",
                                 SDL_Rect{ windowX, windowY + 32, kPanelW, 18 }, sub);

        DrawRow(0, "左侧", leftVal_);
        DrawRow(1, "右侧", rightVal_);

        DrawTextButton(ResetRect(), "重置", resetHover_, resetArmed_);
        DrawTextButton(CloseRect(), "退出", closeHover_, closeArmed_);
    }

    bool HandleEvent(const SDL_Event& e) override
    {
        if (!IsOpen()) return false;

        int mx = 0, my = 0;
        bool hasPt = true;
        if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP)
        {
            mx = e.button.x; my = e.button.y;
        }
        else if (e.type == SDL_MOUSEMOTION)
        {
            mx = e.motion.x; my = e.motion.y;
        }
        else
        {
            hasPt = false;
        }

        if (hasPt && e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT)
        {
            const int ti = TrackAt(mx, my);
            if (ti >= 0) { dragTrack_ = ti; SetFromX(ti, mx); return true; }
            if (Hit(ResetRect(), mx, my)) { resetArmed_ = true; return true; }
            if (Hit(CloseRect(), mx, my)) { closeArmed_ = true; return true; }
        }
        else if (hasPt && e.type == SDL_MOUSEMOTION)
        {
            if (dragTrack_ >= 0) { SetFromX(dragTrack_, mx); return true; }
            resetHover_ = Hit(ResetRect(), mx, my);
            closeHover_ = Hit(CloseRect(), mx, my);
        }
        else if (hasPt && e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT)
        {
            if (dragTrack_ >= 0)
            {
                dragTrack_ = -1;
                Save();
                return true;
            }
            if (resetArmed_)
            {
                resetArmed_ = false;
                if (Hit(ResetRect(), mx, my)) { DoReset(); return true; }
            }
            if (closeArmed_)
            {
                closeArmed_ = false;
                if (Hit(CloseRect(), mx, my)) { Save(); Close(); return true; }
            }
        }

        // 其它情况（含空白处按住拖动窗口）交给基类
        return UIWindow::HandleEvent(e);
    }

    // iOS 手指事件：滑块必须吃掉手指拖动，否则基类会把"位移 >16px"当成拖窗口，
    //   手指一滑就把整个面板拖走了，滑块反而动不了。
    bool HandleFingerDrag(const SDL_Event& e, int screenW, int screenH) override
    {
        if (!IsOpen() || screenW <= 0 || screenH <= 0) return false;

        const int x = (int)std::lround(e.tfinger.x * (float)screenW);
        const int y = (int)std::lround(e.tfinger.y * (float)screenH);

        if (e.type == SDL_FINGERDOWN)
        {
            const int ti = TrackAt(x, y);
            if (ti >= 0) { fingerTrack_ = ti; SetFromX(ti, x); return true; }
        }
        else if (e.type == SDL_FINGERMOTION && fingerTrack_ >= 0)
        {
            SetFromX(fingerTrack_, x);
            return true;
        }
        else if (e.type == SDL_FINGERUP && fingerTrack_ >= 0)
        {
            fingerTrack_ = -1;
            Save();
            return true;
        }
        return UIWindow::HandleFingerDrag(e, screenW, screenH);
    }

protected:

    bool IsInWindow(int mx, int my) const override
    {
        return mx >= windowX && mx < windowX + kPanelW &&
               my >= windowY && my < windowY + kPanelH;
    }

    // 空白处（不压滑块/按钮）也能拖窗口 —— 用户反馈"只想点窗口顶部才能拖"太别扭
    bool IsDragArea(int mx, int my) const override
    {
        if (!IsInWindow(mx, my)) return false;
        if (TrackAt(mx, my) >= 0) return false;
        if (Hit(ResetRect(), mx, my) || Hit(CloseRect(), mx, my)) return false;
        return true;
    }

private:

    static int Clamp(int v) { return std::max(0, std::min(kMaxMargin, v)); }

    static bool Hit(const SDL_Rect& r, int mx, int my)
    {
        return mx >= r.x && mx < r.x + r.w && my >= r.y && my < r.y + r.h;
    }

    SDL_Rect TrackRect(int i) const
    {
        return SDL_Rect{ windowX + 110, windowY + (i == 0 ? 56 : 92), 230, 14 };
    }

    // 手指/鼠标命中判定放宽到 34 高，手机上不用瞄得那么准
    int TrackAt(int mx, int my) const
    {
        for (int i = 0; i < 2; ++i)
        {
            SDL_Rect t = TrackRect(i);
            if (mx >= t.x - 6 && mx < t.x + t.w + 6 &&
                my >= t.y - 10 && my < t.y + t.h + 10)
                return i;
        }
        return -1;
    }

    SDL_Rect ResetRect() const { return SDL_Rect{ windowX + 112, windowY + 118, 96, 26 }; }
    SDL_Rect CloseRect() const { return SDL_Rect{ windowX + 252, windowY + 118, 96, 26 }; }

    void SetFromX(int track, int mx)
    {
        const SDL_Rect t = TrackRect(track);
        const int usable = std::max(1, t.w - 1);
        const int rel = std::max(0, std::min(usable, mx - t.x));
        const int v = (int)((long long)rel * kMaxMargin / usable + 0.5);
        if (track == 0) { if (v == leftVal_) return; leftVal_ = v; }
        else            { if (v == rightVal_) return; rightVal_ = v; }
        Apply();
    }

    void Apply()
    {
        ui::SetSideAdjust(leftVal_ - ui::BaseLeft(), rightVal_ - ui::BaseRight());
        if (onApply) onApply(leftVal_, rightVal_);
    }

    void Save()
    {
        if (onSave) onSave(leftVal_, rightVal_);
    }

    void DoReset()
    {
        leftVal_  = Clamp(ui::BaseLeft());
        rightVal_ = Clamp(ui::BaseRight());
        Apply();
        Save();
    }

    void DrawRow(int i, const char* label, int val)
    {
        const SDL_Rect t = TrackRect(i);

        TextStyle lab;
        lab.size   = 14;
        lab.bold   = true;
        lab.color  = SDL_Color{ 226, 212, 176, 255 };
        lab.shadow = true;
        TextRender::Get().DrawIn(label, SDL_Rect{ windowX + 18, t.y - 2, 52, 18 }, lab);

        char buf[16];
        snprintf(buf, sizeof(buf), "%d", val);
        TextStyle num = lab;
        num.bold  = false;
        num.size  = 13;
        num.color = SDL_Color{ 150, 200, 170, 255 };
        TextRender::Get().DrawIn(buf, SDL_Rect{ windowX + 64, t.y - 1, 40, 18 }, num);

        TextStyle side = lab;
        side.bold  = false;
        side.size  = 13;
        side.color = SDL_Color{ 172, 160, 136, 255 };
        TextRender::Get().DrawIn("近", SDL_Rect{ t.x - 30, t.y - 1, 24, 18 }, side);
        TextRender::Get().DrawIn("远", SDL_Rect{ t.x + t.w + 6, t.y - 1, 24, 18 }, side);

        // 槽
        UiDraw::Fill(renderer, t.x, t.y, t.w, t.h, 58, 50, 38, 255);
        UiDraw::Frame(renderer, t.x, t.y, t.w, t.h, 104, 88, 56, 255);

        // 滑钮（圆角够不着，用"方块 + 内高光"凑，尺寸按手指友好来）
        const int knobW = 18, knobH = 22;
        const int kx = t.x + (int)((long long)(t.w - knobW) * val / kMaxMargin);
        const int ky = t.y + (t.h - knobH) / 2;
        UiDraw::Fill(renderer, kx, ky, knobW, knobH, 206, 172, 104, 255);
        UiDraw::Frame(renderer, kx, ky, knobW, knobH, 240, 214, 150, 255);
        UiDraw::Fill(renderer, kx + 4, ky + 8, knobW - 8, 2, 120, 98, 56, 255);
        UiDraw::Fill(renderer, kx + 4, ky + 12, knobW - 8, 2, 120, 98, 56, 255);
    }

    void DrawTextButton(const SDL_Rect& r, const char* text, bool hover, bool armed)
    {
        const bool on = hover || armed;
        UiDraw::Fill(renderer, r.x, r.y, r.w, r.h,
                     on ? 96 : 58, on ? 44 : 26, on ? 22 : 15, 236);

        const Uint8 er = on ? 226 : 146;
        const Uint8 eg = on ? 196 : 124;
        const Uint8 eb = on ? 96  : 58;
        UiDraw::Fill(renderer, r.x, r.y, r.w, 1, er, eg, eb, 255);
        UiDraw::Fill(renderer, r.x, r.y + r.h - 1, r.w, 1, er, eg, eb, 255);
        UiDraw::Fill(renderer, r.x, r.y, 1, r.h, er, eg, eb, 255);
        UiDraw::Fill(renderer, r.x + r.w - 1, r.y, 1, r.h, er, eg, eb, 255);

        TextStyle st;
        st.size   = 14;
        st.bold   = true;
        st.align  = TextAlign::Center;
        st.shadow = true;
        st.color  = on ? SDL_Color{ 255, 246, 205, 255 } : SDL_Color{ 238, 222, 170, 255 };
        TextRender::Get().DrawIn(text, r, st);
    }

private:

    int  leftVal_  = 0;
    int  rightVal_ = 0;

    int  dragTrack_  = -1;     // 鼠标/触摸正在拖的滑块：0=左 1=右
    int  fingerTrack_ = -1;    // iOS 手指正在拖的滑块

    bool resetHover_  = false;
    bool closeHover_  = false;
    bool resetArmed_  = false;
    bool closeArmed_  = false;
};
