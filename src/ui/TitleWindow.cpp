#include "ui/TitleWindow.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>

#include "core/DatabaseInit.hpp"
#include "core/TitleStore.hpp"
#include "ui/UiDraw.h"
#include "TextRender.h"
#include "utils.hpp"

namespace
{

const int kPanelW = 294;
const int kPanelH = 404;

const int kListX = 36;
const int kListY = 104;
const int kListW = 196;
const int kListH = 126;
const int kRowH = 18;
const int kRowsVisible = 7;     // 126 / 18

const int kBtnChangeX = 165;
const int kBtnChangeY = 280;
const int kBtnHideX = 165;
const int kBtnHideY = 310;
const int kBtnDeleteX = 45;
const int kBtnDeleteY = 293;

bool ReadLooseRes(const char* rel, std::vector<uint8_t>& out)
{
    std::ifstream in(ResDataPathGbk(rel).c_str(), std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return !out.empty();
}

std::string FitText(const std::string& s, int maxW, int size)
{
    if (TextRender::Get().Width(s, size, false) <= maxW) return s;
    std::string out;
    for (size_t i = 0; i < s.size(); )
    {
        size_t n = 1;
        unsigned char c = (unsigned char)s[i];
        if (c >= 0xF0) n = 4;
        else if (c >= 0xE0) n = 3;
        else if (c >= 0xC0) n = 2;
        if (i + n > s.size()) n = 1;
        std::string next = out + s.substr(i, n);
        if (TextRender::Get().Width(next, size, false) > maxW - 8) break;
        out = next;
        i += n;
    }
    if (out.size() < s.size()) out += "..";
    return out;
}

} // namespace

bool TitleWindow::Init(SDL_Renderer* r, int screenW, int screenH)
{
    renderer_ = r;
    screenW_ = screenW;
    screenH_ = screenH;

    if (!inited_)
    {
        std::vector<uint8_t> bytes;
        if (ReadLooseRes("gires2/0x998C9040.tcp", bytes) &&
            panel_.LoadFromMemory(r, bytes.data(), bytes.size()))
        {
            const WasFrame* f = panel_.GetFrame(0);
            Log("[TITLE] 背景 0x998C9040 帧=%d 尺寸=%dx%d（lua 窗口 %dx%d）\n",
                panel_.GetTotalFrames(), f ? f->width : -1, f ? f->height : -1, kPanelW, kPanelH);
        }
        else
        {
            Log("[TITLE] 背景 gires2/0x998C9040.tcp 读取失败，使用边框兜底\n");
        }

        if (ReadLooseRes("ui/gban.tcp", bytes) &&
            closeWas_.LoadFromMemory(r, bytes.data(), bytes.size()))
        {
            closeBtn_.InitFromSprite(r, &closeWas_);
            closeBtn_.OnClick = [this]() { Close(); };
            closeLoaded_ = true;
        }

        if (ReadLooseRes("gires4/经典红木/元件按钮/按钮.tcp", bytes) &&
            redWas_.LoadFromMemory(r, bytes.data(), bytes.size()))
        {
            changeBtn_.InitFromSprite(r, &redWas_);
            hideBtn_.InitFromSprite(r, &redWas_);
            deleteBtn_.InitFromSprite(r, &redWas_);
            changeBtn_.OnClick = [this]()
            {
                if (!role_ || selected_ < 0) return;
                std::string err;
                if (!ChangeTitle(*role_, selected_ + 1, &err))
                {
                    if (OnToast) OnToast("#R" + err);
                    return;
                }
                Reload();
                if (OnChanged) OnChanged();
                if (OnToast) OnToast("#Y称谓已更改");
                Log("[TITLE] 更换称谓 序号=%d 名称=%s\n", selected_ + 1,
                    selected_ < (int)titles_.size() ? titles_[selected_].c_str() : "");
            };
            hideBtn_.OnClick = [this]()
            {
                if (!role_) return;
                std::string err;
                if (!HideTitle(*role_, &err))
                {
                    if (OnToast) OnToast("#R" + err);
                    return;
                }
                Reload();
                if (OnChanged) OnChanged();
                if (OnToast) OnToast("#Y已隐藏称谓");
                Log("[TITLE] 隐藏称谓\n");
            };
            deleteBtn_.OnClick = [this]()
            {
                if (!role_ || selected_ < 0 || selected_ >= (int)titles_.size()) return;
                const std::string title = titles_[selected_];
                std::string err;
                if (!DeleteTitle(*role_, title, &err))
                {
                    if (OnToast) OnToast("#R" + err);
                    return;
                }
                Reload();
                if (OnChanged) OnChanged();
                if (OnToast) OnToast("#Y已删除称谓：" + title);
                Log("[TITLE] 删除称谓=%s\n", title.c_str());
            };
            redLoaded_ = true;
        }
        else
        {
            Log("[TITLE] 按钮素材读取失败\n");
        }

        inited_ = true;
    }

    CenterOn(screenW, screenH);
    Layout();
    return true;
}

void TitleWindow::SetRole(RoleInfo* role)
{
    role_ = role;
    if (IsOpen()) Reload();
}

void TitleWindow::CenterOn(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    // lua: 人物称谓:置坐标(引擎.宽度 - 人物称谓.宽度 - 362, (引擎.高度 - 人物称谓.高度) // 2)
    windowX = screenW - kPanelW - 362;
    if (windowX < 0) windowX = (screenW - kPanelW) / 2;
    windowY = (screenH - kPanelH) / 2;
    if (windowY < 0) windowY = 0;
    Layout();
}

void TitleWindow::Toggle(int screenW, int screenH)
{
    if (IsOpen())
    {
        Close();
        return;
    }
    CenterOn(screenW, screenH);
    Reload();
    Open();
    Activate();
}

void TitleWindow::Reload()
{
    titles_.clear();
    current_.clear();
    selected_ = -1;
    scroll_ = 0;
    if (role_)
    {
        titles_ = TitleList(*role_);
        current_ = CurrentTitle(*role_);
    }
    if (!titles_.empty()) selected_ = 0;
    Layout();
    Log("[TITLE] 刷新 称谓列表=%d 当前=%s\n", (int)titles_.size(), current_.c_str());
}

void TitleWindow::Layout()
{
    closeBtn_.SetBounds(windowX + kPanelW - 26, windowY + 1, 23, 23);
    changeBtn_.SetBounds(windowX + kBtnChangeX, windowY + kBtnChangeY, 86, 24);
    hideBtn_.SetBounds(windowX + kBtnHideX, windowY + kBtnHideY, 86, 24);
    deleteBtn_.SetBounds(windowX + kBtnDeleteX, windowY + kBtnDeleteY, 50, 24);
}

void TitleWindow::Update()
{
    if (!IsOpen()) return;
    if (closeLoaded_) closeBtn_.Update();
    if (redLoaded_)
    {
        changeBtn_.Update();
        hideBtn_.Update();
        deleteBtn_.Update();
    }
}

void TitleWindow::Render()
{
    if (!IsOpen() || !renderer_) return;

    if (panel_.GetWidth() > 0)
        panel_.Render(renderer_, windowX, windowY);
    else
    {
        UiDraw::Fill(renderer_, windowX, windowY, kPanelW, kPanelH, 35, 25, 18, 245);
        UiDraw::Frame(renderer_, windowX, windowY, kPanelW, kPanelH, 200, 170, 120);
    }

    // 当前称谓：lua '#c80C0FF'
    {
        TextStyle st;
        st.size = 14;
        st.bold = false;
        st.align = TextAlign::Left;
        st.color = SDL_Color{ 128, 192, 255, 255 };
        SDL_Rect box{ windowX + 133, windowY + 48, 133, 15 };
        TextRender::Get().DrawIn(current_, box, st);
    }

    DrawList();
    DrawBar();

    if (closeLoaded_) closeBtn_.Render();

    const char* kLabels[3] = { "更改称谓", "隐藏称谓", "删除" };
    WasButton* kButtons[3] = { &changeBtn_, &hideBtn_, &deleteBtn_ };
    TextStyle st;
    st.size = 15;
    st.bold = true;
    st.align = TextAlign::Center;
    st.color = SDL_Color{ 187, 165, 75, 255 };
    for (int i = 0; i < 3; ++i)
    {
        if (redLoaded_) kButtons[i]->Render();
        const SDL_Rect& r = kButtons[i]->GetRect();
        TextRender::Get().DrawIn(kLabels[i], r, st);
    }
}

void TitleWindow::DrawList()
{
    if (!renderer_) return;
    for (int i = 0; i < kRowsVisible; ++i)
    {
        const int idx = scroll_ + i;
        if (idx < 0 || idx >= (int)titles_.size()) break;
        const int y = windowY + kListY + i * kRowH;

        if (idx == selected_)
        {
            UiDraw::Fill(renderer_, windowX + kListX, y,
                         kListW - 8, kRowH, 45, 85, 140, 170);
            UiDraw::Frame(renderer_, windowX + kListX, y, kListW - 8, kRowH,
                          120, 180, 240);
        }

        TextStyle st;
        st.size = 14;
        st.bold = false;
        st.align = TextAlign::Left;
        st.color = SDL_Color{ 128, 192, 255, 255 };
        TextRender::Get().Draw(FitText(titles_[idx], kListW - 16, 14),
                               windowX + kListX + 4, y + 1, st);
    }
}

void TitleWindow::DrawBar()
{
    if (!renderer_) return;
    const int total = (int)titles_.size();
    if (total <= kRowsVisible)
    {
        // lua 列表仍显示滑块轨道；总数少时只画轨道
        UiDraw::Fill(renderer_, windowX + kListX + kListW - 7, windowY + kListY,
                     5, kListH, 40, 30, 22, 160);
        return;
    }
    const int barX = windowX + kListX + kListW - 7;
    const int barY = windowY + kListY;
    const int trackH = kListH;
    UiDraw::Fill(renderer_, barX, barY, 5, trackH, 40, 30, 22, 180);

    int thumbH = trackH * kRowsVisible / total;
    if (thumbH < 18) thumbH = 18;
    int thumbY = barY;
    const int maxScroll = total - kRowsVisible;
    if (maxScroll > 0)
        thumbY = barY + (trackH - thumbH) * scroll_ / maxScroll;

    UiDraw::Fill(renderer_, barX, thumbY, 5, thumbH, 200, 170, 120, 230);
    UiDraw::Frame(renderer_, barX, thumbY, 5, thumbH, 240, 220, 170);
}

int TitleWindow::MaxScroll() const
{
    return std::max(0, (int)titles_.size() - kRowsVisible);
}

int TitleWindow::RowAt(int mx, int my) const
{
    const int lx = mx - (windowX + kListX);
    const int ly = my - (windowY + kListY);
    if (lx < 0 || lx >= kListW || ly < 0 || ly >= kListH) return -1;
    const int row = ly / kRowH;
    const int idx = scroll_ + row;
    return (idx >= 0 && idx < (int)titles_.size()) ? idx : -1;
}

bool TitleWindow::SelectAt(int index)
{
    if (index < 0 || index >= (int)titles_.size()) return false;
    selected_ = index;
    if (selected_ < scroll_) scroll_ = selected_;
    if (selected_ >= scroll_ + kRowsVisible) scroll_ = selected_ - kRowsVisible + 1;
    if (scroll_ < 0) scroll_ = 0;
    if (scroll_ > MaxScroll()) scroll_ = MaxScroll();
    return true;
}

bool TitleWindow::HandleEvent(const SDL_Event& e)
{
    bool consumed = UIWindow::HandleEvent(e);
    if (!IsOpen() || !IsActive()) return consumed;

    int mx = 0, my = 0;
    if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP)
    {
        mx = e.button.x;
        my = e.button.y;
    }
    else if (e.type == SDL_MOUSEMOTION)
    {
        mx = e.motion.x;
        my = e.motion.y;
    }

    consumed |= closeLoaded_ && closeBtn_.HandleEventAt(e, mx, my);
    consumed |= redLoaded_ && changeBtn_.HandleEventAt(e, mx, my);
    consumed |= redLoaded_ && hideBtn_.HandleEventAt(e, mx, my);
    consumed |= redLoaded_ && deleteBtn_.HandleEventAt(e, mx, my);

    if (e.type == SDL_MOUSEWHEEL && IsInWindow(mx, my))
    {
        scroll_ -= e.wheel.y;
        if (scroll_ < 0) scroll_ = 0;
        if (scroll_ > MaxScroll()) scroll_ = MaxScroll();
        return true;
    }

    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT)
    {
        const int row = RowAt(mx, my);
        if (row >= 0)
        {
            SelectAt(row);
            return true;
        }
    }

    return consumed;
}

bool TitleWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kPanelW &&
           my >= windowY && my < windowY + kPanelH;
}

bool TitleWindow::IsDragArea(int mx, int my) const
{
    if (!IsInWindow(mx, my)) return false;
    if (closeBtn_.IsHovered() || changeBtn_.IsHovered() ||
        hideBtn_.IsHovered() || deleteBtn_.IsHovered()) return false;
    if (RowAt(mx, my) >= 0) return false;
    return true;
}

void TitleWindow::OnMove()
{
    Layout();
}
