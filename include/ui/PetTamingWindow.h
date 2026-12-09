#pragma once
// ============================================================================
//  PetTamingWindow.h -- 宠物驯养窗（lua 界面\窗口\界面\界面_宠物驯养.lua）
//
//  319x190，背景 gires/0xD44E3F89.tcp
//    · 关闭按钮   (0,1)
//    · 召唤列表   (25,63,153,103)：文字 __res.F18，行高 20，滑块在右侧
//    · 固定站立动画 外形 4001，显示在 (x+265, y+120)
// ============================================================================

#include <SDL2/SDL.h>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "UIWindow.h"
#include "Was.h"
#include "MultiSelectButton.h"
#include "res/HeroAnim.h"

class PetTamingWindow : public UIWindow
{
public:
    static const int kPanelW = 319;
    static const int kPanelH = 190;

    PetTamingWindow();
    ~PetTamingWindow() override;

    bool Init(SDL_Renderer* r, int screenW = 0, int screenH = 0);

    void Toggle(int screenW, int screenH);
    void CenterOn(int screenW, int screenH);

    // lua 召唤列表:添加召唤(i, t)
    void SetPets(const std::vector<std::string>& names);
    const std::vector<std::string>& Pets() const { return pets_; }

    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;
    void Update() override;

    std::function<void(int)> OnPick;    // 列表点选（lua 左键弹起，目前空实现）

protected:
    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;
    void OnMove() override;

private:
    void Layout();
    void EnsureAnim();
    int  RowAt(int mx, int my) const;

private:
    SDL_Renderer* r_ = nullptr;
    Was panelWas_;

    std::unique_ptr<MultiSelectButton> closeBtn_;

    std::vector<std::string> pets_;
    int scroll_ = 0;
    int selected_ = -1;

    HeroAnim anim_;
    bool animLoaded_ = false;

    int screenW_ = 0, screenH_ = 0;
};
