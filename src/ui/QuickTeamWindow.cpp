#include "QuickTeamWindow.h"

#include <algorithm>
#include <cstdio>

#include "core/utils.hpp"
#include "res/ImageRenderer.h"
#include "ui/TextRender.h"
#include "ui/UiDraw.h"

QuickTeamWindow::QuickTeamWindow() = default;
QuickTeamWindow::~QuickTeamWindow()
{
    if (bg_) { bg_->Release(); bg_ = nullptr; }
}

bool QuickTeamWindow::Init(SDL_Renderer* renderer)
{
    this->renderer = renderer;

    bg_ = Image::CreateFromFile(ResDataPathGbk("ui2/ks_jr.png").c_str());

    closeBtn_.Init(renderer, ResDataPathGbk("gires3/button/close.tcp").c_str());
    closeBtn_.OnClick = [this]() { Close(); };

    for (int i = 0; i < 5; ++i)
    {
        switchBtns_[i].Init(renderer, MultiSelectButton::Style::Button,
                            "gires4/经典红木/元件按钮/按钮.tcp", "切换", "切换", 50, 24);
        switchBtns_[i].OnClick = [this, i]() {
            Log("[QUICKTEAM] 切换槽位 %d\n", i);
            if (OnSwitch) OnSwitch(i);
        };

        summonBtns_[i].Init(renderer, MultiSelectButton::Style::Button,
                            "gires4/经典红木/元件按钮/按钮.tcp", "召唤", "召唤", 50, 24);
        summonBtns_[i].OnClick = [this, i]() {
            Log("[QUICKTEAM] 召唤槽位 %d\n", i);
            if (OnSummon) OnSummon(i);
        };

        offlineBtns_[i].Init(renderer, MultiSelectButton::Style::Button,
                             "gires4/经典红木/元件按钮/按钮.tcp", "下线", "下线", 50, 24);
        offlineBtns_[i].OnClick = [this, i]() {
            Log("[QUICKTEAM] 下线槽位 %d\n", i);
            if (OnOffline) OnOffline(i);
        };
    }

    Log("[QUICKTEAM] 初始化 底图=%d 按钮=15\n", bg_ ? 1 : 0);
    return bg_ != nullptr;
}

void QuickTeamWindow::SetScreenSize(int w, int h)
{
    screenW_ = w;
    screenH_ = h;
}

void QuickTeamWindow::CenterOn(int w, int h)
{
    screenW_ = w;
    screenH_ = h;
    Layout();
}

void QuickTeamWindow::Layout()
{
    windowX = (screenW_ - kW) / 2;
    windowY = (screenH_ - kH) / 2;
    windowX = std::max(0, windowX);
    windowY = std::max(0, windowY);

    LayoutWidgets();
}

// 只按当前 windowX/windowY 摆子控件（拖动时用，不重新居中）
void QuickTeamWindow::LayoutWidgets()
{
    // lua 快速加入队伍:创建关闭按钮(-33, 1) → 550-33=517
    closeBtn_.SetBounds(windowX + 517, windowY + 1, 20, 20);

    for (int i = 0; i < 5; ++i)
    {
        const int bx = windowX + 45 + i * 95;   // 45/140/235/330/425
        switchBtns_[i].SetBounds(bx, windowY + 30, 50, 24);
        summonBtns_[i].SetBounds(bx, windowY + 240, 50, 24);
        offlineBtns_[i].SetBounds(bx, windowY + 270, 50, 24);
    }
}

void QuickTeamWindow::OnMove()
{
    LayoutWidgets();
}

void QuickTeamWindow::Toggle(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    if (IsOpen()) { Close(); return; }
    Layout();
    Open();
    Log("[QUICKTEAM] 打开快速加入队伍窗口 %dx%d @ %d,%d\n", kW, kH, windowX, windowY);
}

void QuickTeamWindow::Update()
{
    if (!IsOpen()) return;
    closeBtn_.Update();
    for (int i = 0; i < 5; ++i)
    {
        switchBtns_[i].Update();
        summonBtns_[i].Update();
        offlineBtns_[i].Update();
    }
}

void QuickTeamWindow::Render()
{
    if (!IsOpen() || !renderer) return;

    if (bg_)
        ImageRenderer::Draw(renderer, bg_, (float)windowX, (float)windowY, 1.0f, 0);
    else
    {
        UiDraw::Fill(renderer, windowX, windowY, 516, 307, 38, 30, 20, 245);
        UiDraw::Frame(renderer, windowX, windowY, 516, 307, 180, 150, 90, 255);
    }

    TextStyle st;
    st.size = 13;
    st.color = SDL_Color{235, 225, 190, 255};
    st.shadow = true;

    // 5 列：每列一个离线槽位。没有服务端离线数据时显示占位。
    for (int i = 0; i < 5; ++i)
    {
        const int bx = windowX + 45 + i * 95;
        TextRender::Get().Draw("离线角色", bx + 4, windowY + 84, st);

        char num[8];
        snprintf(num, sizeof(num), "%d", i + 1);
        TextRender::Get().Draw(num, bx + 40, windowY + 84, st);

        st.color = SDL_Color{180, 170, 140, 255};
        TextRender::Get().Draw("未加入", bx + 14, windowY + 130, st);
        st.color = SDL_Color{235, 225, 190, 255};

        switchBtns_[i].Render();
        summonBtns_[i].Render();
        offlineBtns_[i].Render();
    }

    closeBtn_.Render();
}

bool QuickTeamWindow::HandleEvent(const SDL_Event& e)
{
    bool consumed = UIWindow::HandleEvent(e);
    if (!IsOpen()) return consumed;
    if (!IsActive()) return consumed;

    consumed |= closeBtn_.HandleEvent(e);

    const int mx = (e.type == SDL_MOUSEMOTION) ? e.motion.x :
                   (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) ? e.button.x : -1;
    const int my = (e.type == SDL_MOUSEMOTION) ? e.motion.y :
                   (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) ? e.button.y : -1;
    if (mx >= 0 && my >= 0)
    {
        for (int i = 0; i < 5; ++i)
        {
            consumed |= switchBtns_[i].HandleEventAt(e, mx, my);
            consumed |= summonBtns_[i].HandleEventAt(e, mx, my);
            consumed |= offlineBtns_[i].HandleEventAt(e, mx, my);
        }
    }
    return consumed;
}

bool QuickTeamWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kW &&
           my >= windowY && my < windowY + kH;
}

bool QuickTeamWindow::IsDragArea(int mx, int my) const
{
    // 全窗空白可拖（lua 窗口口径）
    return IsInWindow(mx, my);
}
