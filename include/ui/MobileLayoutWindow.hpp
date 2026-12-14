#pragma once
// ============================================================================
//  MobileLayoutWindow.hpp -- 移动端调节界面（iPhone 刘海屏 / 安卓挖孔屏）
//
//  入口：系统设置窗（SystemWindow）里的「边距调节」按钮
//        → 打开本界面（系统窗自己关掉，避免两层窗口叠在一起）
//
//  两页（底部按钮切换）：
//   [边距页]（原有功能，行为不变）
//     拖动滑块，调整两侧 UI 与屏幕边缘的距离（主界面和战斗界面同时生效）
//     滑块值 = 该侧控件离屏幕边缘的总距离（0..120 px），写 gdxy2.ini [MobileUI]
//   [站位微调页]（2026-12-14 新增）
//     7 个滑块调战斗 30 格站位（lua 位置.lua 公式的参数）：
//       缩放% / X偏移 / Y偏移 / 横步 / 竖步 / 排横移 / 排竖移
//     默认 = lua 原值（100/0/0/40/80/100/45）；拖动实时生效（战斗每帧重算布局），
//     松手/保存/退出 写 gdxy2.ini [BattleLayout]，下次启动读回。
//     调好后把面板上 7 个数值（截图或抄录）交给开发做最终固化。
//
//  PC：ui::IsMobileUI() 为 false，本界面永远不会被打开，坐标行为不变。
//
//  整个类都在头文件里实现（不新增 .cpp），这样 PC 的工程文件不用改。
// ============================================================================

#include <SDL2/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include "MobileSafeArea.hpp"
#include "TextRender.h"
#include "UIWindow.h"
#include "UiDraw.h"
#include "war/BattleLayout.h"

class MobileLayoutWindow : public UIWindow
{
public:

    static const int kPanelW = 460;
    static const int kMaxMargin = 120;   // 边距滑块上限（px）

    // 边距页数值变化时实时回调：(左侧总距离, 右侧总距离)
    std::function<void(int, int)> onApply;
    // 边距页松手/重置/退出时回调（负责落 gdxy2.ini [MobileUI]）
    std::function<void(int, int)> onSave;
    // 站位页实时回调（布局每帧重算，这里只做日志等）
    std::function<void()> onApplyBattle;
    // 站位页松手/保存/重置/退出时回调（负责落 gdxy2.ini [BattleLayout]）
    std::function<void()> onSaveBattle;

    // 本窗不需要素材，没有 Init(renderer,...)：由 RunGame 直接把渲染器交进来
    void SetRenderer(SDL_Renderer* r) { renderer = r; }

    void OpenCentered(int screenW, int screenH)
    {
        SyncFromGlobal();
        CenterOnScreen(screenW, screenH);
        dragTrack_ = -1;
        fingerTrack_ = -1;
        armedBtn_ = -1;
        Open();
        Activate();
    }

    int LeftValue()  const { return leftVal_; }
    int RightValue() const { return rightVal_; }

    // ---- 自检入口：GDXY2_MOBILEMARGIN="左,右" 直接套用（不用手点滑块）----
    void ApplyForTest(int l, int r)
    {
        leftVal_  = ClampMargin(l);
        rightVal_ = ClampMargin(r);
        ApplyMargin();
    }

    void Render() override
    {
        if (!IsOpen() || !renderer) return;

        const int ph = PanelH();
        // 面板底：深色半透明 + 金色 1px 边框（和参考图一致）
        UiDraw::Fill(renderer, windowX, windowY, kPanelW, ph, 14, 12, 10, 236);
        UiDraw::Frame(renderer, windowX, windowY, kPanelW, ph, 120, 96, 48, 255);

        TextStyle title;
        title.size   = 15;
        title.bold   = true;
        title.color  = SDL_Color{ 228, 214, 180, 255 };
        title.align  = TextAlign::Center;
        title.shadow = true;

        if (page_ == 0)
        {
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
        }
        else
        {
            TextRender::Get().DrawIn("战斗站位微调（默认=lua原值，拖动实时生效）",
                                     SDL_Rect{ windowX, windowY + 8, kPanelW, 20 }, title);
            // 汇总行：调好后截图这一行 + 各滑块值即可交给开发固化
            char sum[128];
            snprintf(sum, sizeof(sum), "缩放%d%% X%+d Y%+d 横步%d 竖步%d 排横%d 排竖%d",
                     bVal_[0], bVal_[1], bVal_[2], bVal_[3], bVal_[4], bVal_[5], bVal_[6]);
            TextStyle sub = title;
            sub.size   = 12;
            sub.bold   = false;
            sub.color  = SDL_Color{ 150, 200, 170, 255 };
            TextRender::Get().DrawIn(sum, SDL_Rect{ windowX, windowY + 28, kPanelW, 18 }, sub);
            static const char* kLab[7] = { "缩放", "X偏移", "Y偏移", "横步", "竖步", "排横移", "排竖移" };
            for (int i = 0; i < 7; ++i) DrawRow(i, kLab[i], bVal_[i]);
        }

        const auto btns = Buttons();
        for (size_t i = 0; i < btns.size(); ++i)
            DrawTextButton(btns[i].r, BtnText(btns[i].id), hoverBtn_ == btns[i].id, armedBtn_ == btns[i].id);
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
            const int bi = BtnAt(mx, my);
            if (bi >= 0) { armedBtn_ = bi; return true; }
        }
        else if (hasPt && e.type == SDL_MOUSEMOTION)
        {
            if (dragTrack_ >= 0) { SetFromX(dragTrack_, mx); return true; }
            hoverBtn_ = BtnAt(mx, my);
        }
        else if (hasPt && e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT)
        {
            if (dragTrack_ >= 0)
            {
                dragTrack_ = -1;
                Save();
                return true;
            }
            if (armedBtn_ >= 0)
            {
                const int id = armedBtn_;
                armedBtn_ = -1;
                if (BtnAt(mx, my) == id) { DoButton(id); return true; }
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
               my >= windowY && my < windowY + PanelH();
    }

    // 空白处（不压滑块/按钮）也能拖窗口 —— 用户反馈"只想点窗口顶部才能拖"太别扭
    bool IsDragArea(int mx, int my) const override
    {
        if (!IsInWindow(mx, my)) return false;
        if (TrackAt(mx, my) >= 0) return false;
        if (BtnAt(mx, my) >= 0) return false;
        return true;
    }

private:

    // ---- 页与按钮 ----------------------------------------------------------
    // 按钮 id：0=重置 1=退出 2=去站位页 3=去边距页 4=保存
    struct Btn { SDL_Rect r; int id; };

    int PanelH() const { return page_ == 0 ? 152 : 322; }

    void CenterOnScreen(int sw, int sh)
    {
        windowX = (sw - kPanelW) / 2;
        windowY = (sh - PanelH()) / 2;
    }

    std::vector<Btn> Buttons() const
    {
        std::vector<Btn> v;
        const int y = windowY + PanelH() - 36;
        if (page_ == 0)
        {
            v.push_back({ SDL_Rect{ windowX + 20,  y, 96, 26 }, 0 });
            v.push_back({ SDL_Rect{ windowX + 128, y, 96, 26 }, 1 });
            v.push_back({ SDL_Rect{ windowX + 236, y, 204, 26 }, 2 });
        }
        else
        {
            v.push_back({ SDL_Rect{ windowX + 20,  y, 96, 26 }, 3 });
            v.push_back({ SDL_Rect{ windowX + 128, y, 96, 26 }, 0 });
            v.push_back({ SDL_Rect{ windowX + 236, y, 96, 26 }, 4 });
            v.push_back({ SDL_Rect{ windowX + 344, y, 96, 26 }, 1 });
        }
        return v;
    }

    static const char* BtnText(int id)
    {
        switch (id)
        {
        case 0: return "重置";
        case 1: return "退出";
        case 2: return "站位微调";
        case 3: return "边距";
        default: return "保存";
        }
    }

    int BtnAt(int mx, int my) const
    {
        const auto v = Buttons();
        for (size_t i = 0; i < v.size(); ++i)
            if (Hit(v[i].r, mx, my)) return v[i].id;
        return -1;
    }

    void DoButton(int id)
    {
        switch (id)
        {
        case 0: DoReset(); break;
        case 1: Save(); Close(); break;
        case 2: page_ = 1; SyncBattleFromGlobal(); CenterKeep(); break;
        case 3: page_ = 0; SyncMarginFromGlobal(); CenterKeep(); break;
        default: Save(); break;   // 4=保存
        }
    }

    // 换页时保持面板中心不跳（用当前屏幕尺寸重居中）
    void CenterKeep()
    {
        const int cx = windowX + kPanelW / 2;
        const int cy = windowY + (page_ == 0 ? 322 : 152) / 2;  // 换页前的中心
        windowX = cx - kPanelW / 2;
        windowY = cy - PanelH() / 2;
    }

    // ---- 滑块 --------------------------------------------------------------
    static int ClampMargin(int v) { return std::max(0, std::min(kMaxMargin, v)); }

    static bool Hit(const SDL_Rect& r, int mx, int my)
    {
        return mx >= r.x && mx < r.x + r.w && my >= r.y && my < r.y + r.h;
    }

    int TrackCount() const { return page_ == 0 ? 2 : 7; }

    SDL_Rect TrackRect(int i) const
    {
        if (page_ == 0)
            return SDL_Rect{ windowX + 110, windowY + (i == 0 ? 56 : 92), 230, 14 };
        return SDL_Rect{ windowX + 110, windowY + 52 + i * 32, 230, 14 };
    }

    // 手指/鼠标命中判定放宽，手机上不用瞄得那么准
    int TrackAt(int mx, int my) const
    {
        for (int i = 0; i < TrackCount(); ++i)
        {
            SDL_Rect t = TrackRect(i);
            if (mx >= t.x - 6 && mx < t.x + t.w + 6 &&
                my >= t.y - 8 && my < t.y + t.h + 8)
                return i;
        }
        return -1;
    }

    void RangeOf(int track, int& lo, int& hi) const
    {
        if (page_ == 0) { lo = 0; hi = kMaxMargin; return; }
        static const int kLo[7] = { 30, -300, -300, 0, 0, 0, 0 };
        static const int kHi[7] = { 150, 300, 300, 100, 160, 200, 100 };
        lo = kLo[track]; hi = kHi[track];
    }

    void SetFromX(int track, int mx)
    {
        const SDL_Rect t = TrackRect(track);
        int lo = 0, hi = 0;
        RangeOf(track, lo, hi);
        const int usable = std::max(1, t.w - 1);
        const int rel = std::max(0, std::min(usable, mx - t.x));
        const int v = lo + (int)((long long)rel * (hi - lo) / usable + 0.5);
        if (page_ == 0)
        {
            if (track == 0) { if (v == leftVal_) return; leftVal_ = v; }
            else            { if (v == rightVal_) return; rightVal_ = v; }
            ApplyMargin();
        }
        else
        {
            if (v == bVal_[track]) return;
            bVal_[track] = v;
            ApplyBattle();
        }
    }

    // ---- 全局值同步 / 应用 / 保存 ------------------------------------------
    void SyncFromGlobal()
    {
        SyncMarginFromGlobal();
        SyncBattleFromGlobal();
    }

    void SyncMarginFromGlobal()
    {
        leftVal_  = ClampMargin(ui::BaseLeft()  + ui::AdjLeft());
        rightVal_ = ClampMargin(ui::BaseRight() + ui::AdjRight());
    }

    void SyncBattleFromGlobal()
    {
        const BattleLayoutAdj& a = BattleLayoutAdjust();
        bVal_[0] = a.scalePct; bVal_[1] = a.ox; bVal_[2] = a.oy;
        bVal_[3] = a.sx;       bVal_[4] = a.sy; bVal_[5] = a.rx; bVal_[6] = a.ry;
    }

    void ApplyMargin()
    {
        ui::SetSideAdjust(leftVal_ - ui::BaseLeft(), rightVal_ - ui::BaseRight());
        if (onApply) onApply(leftVal_, rightVal_);
    }

    void ApplyBattle()
    {
        BattleLayoutAdj& a = BattleLayoutAdjust();
        a.scalePct = bVal_[0]; a.ox = bVal_[1]; a.oy = bVal_[2];
        a.sx = bVal_[3];       a.sy = bVal_[4]; a.rx = bVal_[5]; a.ry = bVal_[6];
        if (onApplyBattle) onApplyBattle();
    }

    void Save()
    {
        if (page_ == 0) { if (onSave) onSave(leftVal_, rightVal_); }
        else            { if (onSaveBattle) onSaveBattle(); }
    }

    void DoReset()
    {
        if (page_ == 0)
        {
            leftVal_  = ClampMargin(ui::BaseLeft());
            rightVal_ = ClampMargin(ui::BaseRight());
            ApplyMargin();
        }
        else
        {
            const BattleLayoutAdj d;   // 默认 = lua 原值
            bVal_[0] = d.scalePct; bVal_[1] = d.ox; bVal_[2] = d.oy;
            bVal_[3] = d.sx;       bVal_[4] = d.sy; bVal_[5] = d.rx; bVal_[6] = d.ry;
            ApplyBattle();
        }
        Save();
    }

    // ---- 绘制 --------------------------------------------------------------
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
        TextRender::Get().DrawIn(buf, SDL_Rect{ windowX + 70, t.y - 1, 38, 18 }, num);

        int lo = 0, hi = 0;
        RangeOf(i, lo, hi);
        char lob[16], hib[16];
        snprintf(lob, sizeof(lob), "%d", lo);
        snprintf(hib, sizeof(hib), "%d", hi);
        TextStyle side = lab;
        side.bold  = false;
        side.size  = 11;
        side.color = SDL_Color{ 172, 160, 136, 255 };
        if (page_ == 0)
        {
            TextRender::Get().DrawIn("近", SDL_Rect{ t.x - 26, t.y - 1, 24, 18 }, side);
            TextRender::Get().DrawIn("远", SDL_Rect{ t.x + t.w + 6, t.y - 1, 24, 18 }, side);
        }
        else
        {
            TextRender::Get().DrawIn(lob, SDL_Rect{ t.x - 34, t.y - 1, 32, 18 }, side);
            TextRender::Get().DrawIn(hib, SDL_Rect{ t.x + t.w + 4, t.y - 1, 32, 18 }, side);
        }

        // 槽
        UiDraw::Fill(renderer, t.x, t.y, t.w, t.h, 58, 50, 38, 255);
        UiDraw::Frame(renderer, t.x, t.y, t.w, t.h, 104, 88, 56, 255);

        // 滑钮（圆角够不着，用"方块 + 内高光"凑，尺寸按手指友好来）
        const int knobW = 18, knobH = 22;
        const int kx = t.x + (int)((long long)(t.w - knobW) * (val - lo) / std::max(1, hi - lo));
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

    int  page_ = 0;          // 0=边距页 1=站位微调页
    int  leftVal_  = 0;
    int  rightVal_ = 0;
    int  bVal_[7]  = { 100, 0, 0, 40, 80, 100, 45 };

    int  dragTrack_  = -1;     // 鼠标/触摸正在拖的滑块
    int  fingerTrack_ = -1;    // iOS 手指正在拖的滑块

    int  hoverBtn_ = -1;
    int  armedBtn_ = -1;       // 在按钮内按下，抬起才触发（避免拖窗口误触）
};
