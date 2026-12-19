// ============================================================================
//  ChildTalentWindow.cpp -- 孩子天资窗（lua 界面\窗口\界面\孩子天资.lua）
// ============================================================================

#include "ui/ChildTalentWindow.h"

#include "ui/TextRender.h"
#include "core/utils.hpp"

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

ChildTalentWindow::ChildTalentWindow() = default;

ChildTalentWindow::~ChildTalentWindow()
{
    panel_.Destroy();
}

bool ChildTalentWindow::Init(SDL_Renderer* r, int screenW, int screenH)
{
    r_ = r;
    renderer = r;
    screenW_ = screenW;
    screenH_ = screenH;

    std::vector<uint8_t> buf;
    if (!ReadLooseRes("gires2/0x99C6D82D.tcp", buf)) return false;
    if (!panel_.LoadFromMemory(r, buf.data(), buf.size())) return false;

    text_.SetRenderer(r);
    text_.SetWidth(184);
    text_.SetFont(15);
    text_.SetLineSpacing(2);

    windowX = (screenW - kPanelW) / 2;
    windowY = (screenH - kPanelH) / 2;
    Layout();
    return true;
}

void ChildTalentWindow::SetText(const std::string& text)
{
    content_ = text;
    text_.SetText(content_);
}

void ChildTalentWindow::OpenText(const std::string& text, int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    windowX = (screenW - kPanelW) / 2;
    windowY = (screenH - kPanelH) / 2;
    SetText(text);
    Layout();
    Open();
}

void ChildTalentWindow::Layout()
{
    text_.SetWidth(kPanelW - 36);
}

bool ChildTalentWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kPanelW &&
           my >= windowY && my < windowY + kPanelH;
}

bool ChildTalentWindow::IsDragArea(int mx, int my) const
{
    // 全窗空白可拖（lua 窗口口径）
    return IsInWindow(mx, my);
}

void ChildTalentWindow::Render()
{
    if (!isOpen || !r_) return;
    panel_.Render(r_, windowX, windowY);

    TextStyle st;
    st.size = 15;
    st.color = SDL_Color{ 203, 186, 84, 255 };
    SDL_Rect tb = { windowX + 90, windowY + 8, 60, 20 };
    TextRender::Get().DrawIn("天资", tb, st);

    text_.Draw(r_, windowX + 18, windowY + 40);
}

bool ChildTalentWindow::HandleEvent(const SDL_Event& e)
{
    bool consumed = UIWindow::HandleEvent(e);
    if (!IsOpen() || !IsActive()) return consumed;

    // lua 天资窗口点任意处关闭
    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT)
    {
        if (IsInWindow(e.button.x, e.button.y))
        {
            Close();
            return true;
        }
    }
    return consumed;
}
