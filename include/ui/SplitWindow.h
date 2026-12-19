#pragma once
// ============================================================================
//  SplitWindow.h -- 拆分窗（lua 界面\窗口\道具\拆分.lua）
//  281x70、居中、数字输入 60x18 @(21,42)、+ @(100,40)、- @(81,40)、确定 @(130,37)
//  模态：打开时吃掉所有输入；确定后回调数量（1..上限）。
// ============================================================================

#include <SDL2/SDL.h>
#include <functional>
#include <memory>
#include <string>

#include "UIWindow.h"
#include "Was.h"
#include "WasButton.h"
#include "TextBox.h"      // 与主程序底部聊天框 / 商城数量框同一个输入框接口

class SplitWindow : public UIWindow
{
public:
    SplitWindow();
    ~SplitWindow() override;

    bool Init(SDL_Renderer* r, int screenW = 0, int screenH = 0);

    // 打开并设定上限（lua: 窗口层:打开拆分窗口(n)）
    void OpenFor(int maxCount);

    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;

    int  BgWidth()  const { return kPanelW; }
    int  BgHeight() const { return kPanelH; }

    int  Value() const { return CurrentValue(); }
    bool IsInited() const { return inited_; }
    std::function<void(int)> OnConfirm;

protected:
    bool IsInWindow(int mx, int my) const override;
    void OnMove() override;          // 拖动窗口时子控件跟着走
    bool IsDragArea(int mx, int my) const override;

private:
    void SetValue(int v);
    int  CurrentValue() const;   // 从输入框读数量并裁剪到 1..上限
    void Confirm();
    void Layout();
    void LayoutWidgets();          // 只摆子控件，不改窗口位置

private:
    static const int kPanelW = 281;
    static const int kPanelH = 70;   // 只有标题+输入框一行控件，高度收到刚好容纳这一行

    Was panelWas_;
    SDL_Texture* panelTex_ = nullptr;
    int  panelTexW_ = 0;
    int  panelTexH_ = 0;

    Was plusWas_, minusWas_, okWas_;
    std::unique_ptr<WasButton> plusBtn_;
    std::unique_ptr<WasButton> minusBtn_;
    std::unique_ptr<WasButton> okBtn_;
    std::unique_ptr<WasButton> closeBtn_;
    Was closeWas_;

    int value_ = 1;              // 兼容保留：输入框为空时的兜底值
    int maxCount_ = 1;
    std::unique_ptr<TextBox> countBox_;   // 数量输入（统一输入框接口，带光标竖线）
    int screenW_ = 0;
    int screenH_ = 0;
    bool focused_ = false;
    bool inited_ = false;
};
