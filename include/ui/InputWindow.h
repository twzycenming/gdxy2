#pragma once
// ============================================================================
//  InputWindow.h -- lua 界面\窗口\界面\输入窗口.lua
//    430x130，gires2/0xD46384AD.tcp；
//    描述文本 (30,18,435,60)，文本输入 (44,72,347,15)；
//    红木中按钮「确定」(156,100,50) /「取消」(223,100,50)。
//  更名卡等需要文本输入的物品走这个模态窗。
// ============================================================================

#include <SDL2/SDL.h>
#include <functional>
#include <memory>
#include <string>

#include "UIWindow.h"
#include "Was.h"
#include "WasButton.h"
#include "TextBox.h"
#include "RichText.h"

class InputWindow : public UIWindow
{
public:
    InputWindow();
    ~InputWindow() override;

    bool Init(SDL_Renderer* r, int screenW, int screenH);

    // v = 输入框初始内容；prompt 支持 lua 富文本标记
    bool Open(const std::string& prompt, const std::string& v = std::string());

    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;
    void Close() override;

    void ShowError(const std::string& markup);

    std::function<void(const std::string&)> OnConfirm;

protected:
    bool IsInWindow(int mx, int my) const override;
    void OnMove() override;          // 拖动窗口时子控件跟着走

private:
    void Confirm();
    void Layout();
    void LayoutWidgets();          // 只摆子控件，不改窗口位置

private:
    static const int kPanelW = 430;
    static const int kPanelH = 130;

    Was bg_;
    std::unique_ptr<TextBox> edit_;
    std::unique_ptr<WasButton> okBtn_;
    std::unique_ptr<WasButton> cancelBtn_;
    RichText prompt_;
    std::string error_;

    int screenW_ = 0;
    int screenH_ = 0;
};
