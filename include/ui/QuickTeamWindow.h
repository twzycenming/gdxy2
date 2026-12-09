#pragma once
// ============================================================================
//  QuickTeamWindow.h -- lua 界面\窗口\界面\界面_队伍_快速加入.lua
//
//  窗口 550x350，底图 ui2/ks_jr.png 拉伸 516x307（保持 lua 原尺寸）。
//  lua 结构：5 列，每列 3 个红木中按钮：
//    切换 y=30 / 召唤 y=240 / 下线 y=270，x=45+i*95-95。
//  单机版没有离线角色 RPC，按钮保留并只做本地日志。
// ============================================================================

#include <SDL2/SDL.h>
#include <functional>
#include <string>

#include "UIWindow.h"
#include "MultiSelectButton.h"
#include "res/Image.h"
#include "ui/WasButton.h"

class QuickTeamWindow : public UIWindow
{
public:
    QuickTeamWindow();
    ~QuickTeamWindow() override;

    bool Init(SDL_Renderer* renderer);
    void Toggle(int screenW, int screenH);
    void SetScreenSize(int w, int h);
    void CenterOn(int w, int h);

    void Update() override;
    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;

    std::function<void(int slot)> OnSwitch;
    std::function<void(int slot)> OnSummon;
    std::function<void(int slot)> OnOffline;

protected:
    bool IsInWindow(int mx, int my) const override;
    void OnMove() override;          // 拖动窗口时子控件跟着走
    bool IsDragArea(int mx, int my) const override;

private:
    void Layout();
    void LayoutWidgets();          // 只摆子控件，不改窗口位置

private:
    static const int kW = 550;
    static const int kH = 350;

    int screenW_ = 0, screenH_ = 0;
    Image* bg_ = nullptr;
    WasButton closeBtn_;
    MultiSelectButton switchBtns_[5];
    MultiSelectButton summonBtns_[5];
    MultiSelectButton offlineBtns_[5];
};
