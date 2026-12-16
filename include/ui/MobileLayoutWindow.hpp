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
//   [站位微调页]（2026-12-15 重构，几何 1:1 迁自 无调用资源\站位微调程序.py）
//     5 个滑块，口径和那个 Python 工具完全一致（画布宽度/高度两个控件按要求排除，屏幕自己决定画布）：
//       斜线角度(0.1°) / 每节长度 / 中间水平间距 / 整体水平偏移 / 整体垂直偏移
//     ★ 第 5 点 = 每条斜线的底部锚点 = 不动：改角度/改节长只让 1~4 号位绕它转，
//       锚点本身一格都不挪；只有「中间水平间距」（两组对称推）和「偏移」会平移它。
//     默认 = 2026-12-15 真机微调采纳值（52.1° / 132 / 486 / -51 / -99），
//     拖动实时生效（战斗每帧重算布局），松手/保存/退出 写 gdxy2.ini [BattleLayout]。
//     调好后把面板上 5 个数值（截图或抄录）交给开发做最终固化。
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
        //   站位页调的是「身后的战斗站位」，所以更透一点，能直接看到拖动后的效果
        const Uint8 bgA = (page_ == 1) ? 196 : 236;
        UiDraw::Fill(renderer, windowX, windowY, kPanelW, ph, 14, 12, 10, bgA);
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
            TextRender::Get().DrawIn("战斗站位微调（第5点固定，拖动实时生效）",
                                     SDL_Rect{ windowX, windowY + 8, kPanelW, 20 }, title);
            // 汇总行：调好后截图这一行 + 各滑块值即可交给开发固化
            char sum[128];
            snprintf(sum, sizeof(sum), "角度%.1f° 节长%d 间距%d 排距%d 偏移%d,%d",
                     bVal_[0] / 10.0, bVal_[1], bVal_[2], bVal_[3], bVal_[4], bVal_[5]);
            TextStyle sub = title;
            sub.size   = 12;
            sub.bold   = false;
            sub.color  = SDL_Color{ 150, 200, 170, 255 };
            TextRender::Get().DrawIn(sum, SDL_Rect{ windowX, windowY + 28, kPanelW, 18 }, sub);
            static const char* kLab[6] = { "角度", "节长", "间距", "排距", "水平", "垂直" };
            for (int i = 0; i < 6; ++i) DrawRow(i, kLab[i], bVal_[i]);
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

    static int PageH(int page) { return page == 0 ? 152 : 276; }
    int PanelH() const { return PageH(page_); }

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
        const int cy = windowY + PageH(1 - page_) / 2;  // 换页前那一页的高度
        windowX = cx - kPanelW / 2;
        windowY = cy - PanelH() / 2;
    }

    // ---- 滑块 --------------------------------------------------------------
    static int ClampMargin(int v) { return std::max(0, std::min(kMaxMargin, v)); }

    static bool Hit(const SDL_Rect& r, int mx, int my)
    {
        return mx >= r.x && mx < r.x + r.w && my >= r.y && my < r.y + r.h;
    }

    int TrackCount() const { return page_ == 0 ? 2 : 6; }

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
        // 和站位微调程序.py 的 specs 一致（角度按 0.1° 存整数，其余整数 px）；
        // 工具的「画布宽度/高度」两个控件按要求排除，屏幕自己决定画布
        static const int kLo[6] = { 50, 20, 100, -90, -500, -300 };
        static const int kHi[6] = { 850, 180, 1600, 200, 500, 300 };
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
        bVal_[0] = a.angleTenths; bVal_[1] = a.step; bVal_[2] = a.gap;
        bVal_[3] = a.rowSpacing;  bVal_[4] = a.ox;   bVal_[5] = a.oy;
    }

    void ApplyMargin()
    {
        ui::SetSideAdjust(leftVal_ - ui::BaseLeft(), rightVal_ - ui::BaseRight());
        if (onApply) onApply(leftVal_, rightVal_);
    }

    void ApplyBattle()
    {
        BattleLayoutAdj& a = BattleLayoutAdjust();
        a.angleTenths = bVal_[0]; a.step = bVal_[1]; a.gap = bVal_[2];
        a.rowSpacing = bVal_[3];  a.ox = bVal_[4];   a.oy = bVal_[5];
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
            const BattleLayoutAdj d;   // 默认 = 2026-12-15 真机微调采纳值（52.1°/132/486/-51/-99）
            bVal_[0] = d.angleTenths; bVal_[1] = d.step; bVal_[2] = d.gap;
            bVal_[3] = d.rowSpacing;  bVal_[4] = d.ox;   bVal_[5] = d.oy;
            ApplyBattle();
        }
        Save();
    }

    // ---- 绘制 --------------------------------------------------------------
    void DrawRow(int i, const char* label, int val)
    {
        const SDL_Rect t = TrackRect(i);
        const bool angleRow = (page_ == 1 && i == 0);   // 角度按 0.1° 显示

        TextStyle lab;
        lab.size   = 14;
        lab.bold   = true;
        lab.color  = SDL_Color{ 226, 212, 176, 255 };
        lab.shadow = true;
        TextRender::Get().DrawIn(label, SDL_Rect{ windowX + 18, t.y - 2, 52, 18 }, lab);

        char buf[24];
        if (angleRow) snprintf(buf, sizeof(buf), "%.1f°", val / 10.0);
        else          snprintf(buf, sizeof(buf), "%d", val);
        TextStyle num = lab;
        num.bold  = false;
        num.size  = 13;
        num.color = SDL_Color{ 150, 200, 170, 255 };
        TextRender::Get().DrawIn(buf, SDL_Rect{ windowX + 66, t.y - 1, 44, 18 }, num);

        int lo = 0, hi = 0;
        RangeOf(i, lo, hi);
        char lob[24], hib[24];
        if (angleRow)
        {
            snprintf(lob, sizeof(lob), "%.1f", lo / 10.0);
            snprintf(hib, sizeof(hib), "%.1f", hi / 10.0);
        }
        else
        {
            snprintf(lob, sizeof(lob), "%d", lo);
            snprintf(hib, sizeof(hib), "%d", hi);
        }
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
    // 站位页 6 个值：角度(0.1°) / 节长 / 间距 / 排距 / 水平偏移 / 垂直偏移
    //   初值跟 BattleLayoutAdj 的默认值一致（真机微调采纳值），打开时会 SyncBattleFromGlobal 覆盖
    int  bVal_[6]  = { 521, 132, 486, 0, -51, -99 };

    int  dragTrack_  = -1;     // 鼠标/触摸正在拖的滑块
    int  fingerTrack_ = -1;    // iOS 手指正在拖的滑块

    int  hoverBtn_ = -1;
    int  armedBtn_ = -1;       // 在按钮内按下，抬起才触发（避免拖窗口误触）
};
