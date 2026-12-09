#include "ui/InputWindow.h"
#include "InputScale.h"
#include "ui/UiDraw.h"
#include "ui/TextRender.h"
#include "ui/NoticeWindow.h"
#include "utils.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <vector>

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

InputWindow::InputWindow() = default;
InputWindow::~InputWindow() = default;

bool InputWindow::Init(SDL_Renderer* r, int sw, int sh)
{
    renderer = r;
    screenW_ = sw;
    screenH_ = sh;

    std::vector<uint8_t> bytes;
    if (ReadLooseRes("gires2/0xD46384AD.tcp", bytes))
        bg_.LoadFromMemory(r, bytes.data(), bytes.size());

    edit_.reset(new TextBox(TextRender::Get().Font(14),
                            SDL_Color{255, 255, 255, 255}, 347, 15));
    edit_->SetMaxLength(24);

    const std::string btnPath = ResDataPathGbk("gires4/经典红木/元件按钮/按钮.tcp");
    okBtn_.reset(new WasButton(r, btnPath.c_str(), "确定", true));
    cancelBtn_.reset(new WasButton(r, btnPath.c_str(), "取消", true));
    if (okBtn_)     okBtn_->SetStretch(true, 10);
    if (cancelBtn_) cancelBtn_->SetStretch(true, 10);
    if (okBtn_)     okBtn_->SetText("确定", 12);
    if (cancelBtn_) cancelBtn_->SetText("取消", 12);

    prompt_.SetRenderer(r);
    prompt_.SetFont(14, false);
    prompt_.SetWidth(370);

    if (okBtn_) okBtn_->OnClick = [this]() { Confirm(); };
    if (cancelBtn_) cancelBtn_->OnClick = [this]() { Close(); };
    return true;
}

bool InputWindow::Open(const std::string& promptText, const std::string& v)
{
    error_.clear();
    prompt_.SetText(promptText);
    Layout();
    if (edit_)
    {
        edit_->Clear();
        edit_->SetText(v);
        edit_->SetPosition(windowX + 44, windowY + 72);
        edit_->SetFocused(true);
    }
    SDL_StartTextInput();
    UIWindow::Open();
    Activate();
    return true;
}

void InputWindow::Layout()
{
    windowX = (screenW_ > 0 ? (screenW_ - kPanelW) / 2 : 0);
    windowY = (screenH_ > 0 ? (screenH_ - kPanelH) / 2 : 0);
    LayoutWidgets();
}

// 只按当前 windowX/windowY 摆子控件（拖动时用，不重新居中）
void InputWindow::LayoutWidgets()
{
    if (edit_) edit_->SetPosition(windowX + 44, windowY + 72);
    if (okBtn_)     okBtn_->SetBounds(windowX + 156, windowY + 100, 50, 24);
    if (cancelBtn_) cancelBtn_->SetBounds(windowX + 223, windowY + 100, 50, 24);
}

void InputWindow::OnMove()
{
    LayoutWidgets();
}

void InputWindow::ShowError(const std::string& markup)
{
    // lua 输入窗口.lua:44-46：确定按钮校验失败 → 窗口层:提示窗口("#Y…")
    //   → 屏幕中央公共提示弹窗；窗口里不再画那行红字。
    error_.clear();
    if (markup.empty()) return;
    NoticeWindow::Get().Add(markup);
}

bool InputWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kPanelW &&
           my >= windowY && my < windowY + kPanelH;
}

void InputWindow::Confirm()
{
    std::string v = edit_ ? edit_->GetText() : std::string();
    // 去首尾空白
    while (!v.empty() && (v.front() == ' ' || v.front() == '\t')) v.erase(v.begin());
    while (!v.empty() && (v.back() == ' ' || v.back() == '\t')) v.pop_back();
    if (v.empty())
    {
        ShowError("#Y名字不能为空。");
        return;
    }
    Close();
    if (OnConfirm) OnConfirm(v);
}

void InputWindow::Close()
{
    SDL_StopTextInput();
    if (edit_) edit_->SetFocused(false);
    UIWindow::Close();
}

bool InputWindow::HandleEvent(const SDL_Event& e)
{
    if (!isOpen) return false;

    int mx = 0, my = 0;
    inputs::Mouse(&mx, &my);

    // 模态：鼠标点在窗口外也吃掉，避免地图/背包跟着响应
    if (e.type == SDL_MOUSEBUTTONDOWN)
    {
        if (IsInWindow(mx, my)) Activate();
        else return true;
    }

    if (okBtn_)     okBtn_->HandleEventAt(e, mx, my);
    if (cancelBtn_) cancelBtn_->HandleEventAt(e, mx, my);

    // 键盘：回车确定 / ESC 取消
    if (e.type == SDL_KEYDOWN)
    {
        if (e.key.keysym.sym == SDLK_RETURN || e.key.keysym.sym == SDLK_KP_ENTER)
        {
            Confirm();
            return true;
        }
        if (e.key.keysym.sym == SDLK_ESCAPE)
        {
            Close();
            return true;
        }
    }

    if (edit_ && edit_->HandleEvent(e)) return true;
    return true;
}

void InputWindow::Render()
{
    if (!isOpen) return;

    if (bg_.GetFrame(0))
        bg_.Render(renderer, windowX, windowY);
    else
    {
        UiDraw::Fill(renderer, windowX, windowY, kPanelW, kPanelH, 28, 24, 18, 245);
        UiDraw::Frame(renderer, windowX, windowY, kPanelW, kPanelH, 180, 150, 90, 255);
    }

    prompt_.Draw(renderer, windowX + 30, windowY + 18);

    if (edit_) edit_->Draw(renderer, windowX + 44, windowY + 72);
    if (okBtn_)     okBtn_->Render();
    if (cancelBtn_) cancelBtn_->Render();
}
