#include "ui/PetTamingWindow.h"

#include "ui/UiDraw.h"
#include "ui/TextRender.h"
#include "utils.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>

namespace
{

bool ReadLooseRes(const char* rel, std::vector<uint8_t>& out)
{
    std::ifstream in(ResDataPathGbk(rel).c_str(), std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return !out.empty();
}

} // namespace

PetTamingWindow::PetTamingWindow() = default;

PetTamingWindow::~PetTamingWindow()
{
    closeBtn_.reset();
    anim_.anims[0].Destroy();
    panelWas_.Destroy();
}

bool PetTamingWindow::Init(SDL_Renderer* r, int screenW, int screenH)
{
    r_ = r;
    screenW_ = screenW;
    screenH_ = screenH;

    std::vector<uint8_t> buf;
    if (!ReadLooseRes("gires/0xD44E3F89.tcp", buf)) return false;
    if (!panelWas_.LoadFromMemory(r, buf.data(), buf.size())) return false;

    closeBtn_.reset(new MultiSelectButton());
    closeBtn_->Init(r, MultiSelectButton::Style::Button,
                    "gires4/经典红木/窗口底图/关闭按钮.tcp", "", "", 23, 23);
    closeBtn_->OnClick = [this]() { Close(); };

    const WasFrame* f0 = panelWas_.GetFrame(0);
    windowX = (screenW > 0 && f0) ? (screenW - f0->width) / 2 : 0;
    windowY = (screenH > 0 && f0) ? (screenH - f0->height) / 2 : 0;

    EnsureAnim();
    Layout();
    return true;
}

void PetTamingWindow::CenterOn(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    windowX = (screenW - kPanelW) / 2;
    windowY = (screenH - kPanelH) / 2;
    Layout();
}

void PetTamingWindow::Toggle(int screenW, int screenH)
{
    if (IsOpen())
    {
        Close();
        return;
    }
    CenterOn(screenW, screenH);
    EnsureAnim();
    Open();
}

void PetTamingWindow::Layout()
{
    if (closeBtn_)
        closeBtn_->SetBounds(windowX + kPanelW - 26, windowY + 1, 23, 23);
}

bool PetTamingWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kPanelW &&
           my >= windowY && my < windowY + kPanelH;
}

bool PetTamingWindow::IsDragArea(int mx, int my) const
{
    // 全窗空白可拖（lua 窗口口径）；列表/按钮会认领按下
    return IsInWindow(mx, my);
}

void PetTamingWindow::OnMove()
{
    Layout();
}

void PetTamingWindow::EnsureAnim()
{
    if (animLoaded_ || !r_) return;
    animLoaded_ = anim_.LoadFromMemory(r_, 4001);   // lua 外形 = 4001
    if (animLoaded_)
        anim_.Play(HeroAnim::Action::Stand);
    else
        Log("[TAMING] 外形 4001 站立动画缺失\n");
}

void PetTamingWindow::SetPets(const std::vector<std::string>& names)
{
    pets_ = names;
    scroll_ = 0;
    selected_ = -1;
}

void PetTamingWindow::Update()
{
    if (animLoaded_) anim_.Update();
}

int PetTamingWindow::RowAt(int mx, int my) const
{
    const int lx = windowX + 25, ly = windowY + 63, lw = 153, lh = 103;
    if (mx < lx || mx >= lx + lw || my < ly || my >= ly + lh) return -1;
    const int row = (my - ly) / 20 + scroll_;
    if (row < 0 || row >= (int)pets_.size()) return -1;
    return row;
}

void PetTamingWindow::Render()
{
    if (!IsOpen() || !r_) return;

    const WasFrame* f0 = panelWas_.GetFrame(0);
    if (f0 && f0->tex)
    {
        const SDL_Rect dst{ windowX, windowY, f0->width, f0->height };
        UiDraw::Blit(r_, f0->tex, nullptr, &dst);
    }

    // 召唤列表：lua 列表(25,63,153,103)，F18 文字、行高 20、行内精灵中心(0,-2)
    {
        const int lx = windowX + 25, ly = windowY + 63, lw = 153, lh = 103;
        SDL_Rect clip{ lx, ly, lw, lh };
        SDL_RenderSetClipRect(r_, &clip);

        TextStyle st;
        st.size = 18;
        st.bold = false;
        st.color = SDL_Color{ 240, 230, 190, 255 };

        const int rows = lh / 20;
        for (int i = 0; i < rows; ++i)
        {
            const int idx = scroll_ + i;
            if (idx >= (int)pets_.size()) break;
            const int y = ly + i * 20;
            if (idx == selected_)
            {
                SDL_Rect hl{ lx, y, lw, 20 };
                UiDraw::Fill(r_, hl.x, hl.y, hl.w, hl.h, 255, 230, 120, 60);
            }
            TextRender::Get().DrawIn(pets_[idx], SDL_Rect{ lx + 4, y, lw - 8, 20 }, st);
        }
        SDL_RenderSetClipRect(r_, nullptr);

        // 我的滑块：右侧细槽 + 手柄
        if ((int)pets_.size() > rows)
        {
            SDL_Rect track{ lx + lw - 6, ly, 4, lh };
            UiDraw::Fill(r_, track.x, track.y, track.w, track.h, 40, 30, 20, 200);
            int knobH = std::max(12, lh * rows / (int)pets_.size());
            int maxScroll = (int)pets_.size() - rows;
            int ky = ly + (lh - knobH) * (maxScroll ? scroll_ / (float)maxScroll : 0);
            SDL_Rect knob{ lx + lw - 8, ky, 8, knobH };
            UiDraw::Fill(r_, knob.x, knob.y, knob.w, knob.h, 180, 150, 90, 255);
        }
    }

    // 固定站立动画：显示在 (x+265, y+120)
    if (animLoaded_) anim_.Render(r_, windowX + 265, windowY + 120);

    if (closeBtn_) closeBtn_->Render();
}

bool PetTamingWindow::HandleEvent(const SDL_Event& e)
{
    bool consumed = UIWindow::HandleEvent(e);
    if (!IsOpen()) return consumed;

    int mx = 0, my = 0;
    if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP)
    {
        mx = e.button.x; my = e.button.y;
    }
    else if (e.type == SDL_MOUSEMOTION)
    {
        mx = e.motion.x; my = e.motion.y;
    }

    if (closeBtn_) consumed |= closeBtn_->HandleEventAt(e, mx, my);

    const int rows = 103 / 20;
    if (e.type == SDL_MOUSEWHEEL && IsInWindow(mx, my))
    {
        const int maxScroll = std::max(0, (int)pets_.size() - rows);
        if (e.wheel.y > 0) scroll_ = std::max(0, scroll_ - 1);
        else if (e.wheel.y < 0) scroll_ = std::min(maxScroll, scroll_ + 1);
        return true;
    }

    if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT)
    {
        const int row = RowAt(mx, my);
        if (row >= 0)
        {
            selected_ = row;
            if (OnPick) OnPick(row);
            return true;
        }
    }

    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT &&
        IsInWindow(mx, my))
    {
        if (!consumed) KeepPendingDrag();      // 空白处：这一下照样能拖窗
        consumed = true;
    }

    return consumed;
}
