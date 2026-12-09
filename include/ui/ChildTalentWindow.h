#pragma once
// ============================================================================
//  ChildTalentWindow.h -- 孩子天资窗（lua 界面\窗口\界面\孩子天资.lua，220x200）
//
//  底图 gires2/0x99C6D82D.tcp；标题 (90,8) "#cbba54b天资"；正文 (18,40)。
//  正文是 孩子.lua 的 技能描述（#Y名称 + #W说明，%s 已替换成几率）。
// ============================================================================

#include <SDL2/SDL.h>
#include <string>

#include "UIWindow.h"
#include "Was.h"
#include "ui/RichText.h"

class ChildTalentWindow : public UIWindow
{
public:
    static const int kPanelW = 220;
    static const int kPanelH = 200;

    ChildTalentWindow();
    ~ChildTalentWindow() override;

    bool Init(SDL_Renderer* r, int screenW = 0, int screenH = 0);
    void SetText(const std::string& text);
    void OpenText(const std::string& text, int screenW, int screenH);

    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;

protected:
    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;

private:
    void Layout();

    SDL_Renderer* r_ = nullptr;
    Was panel_;
    RichText text_;
    std::string content_;
    int screenW_ = 0;
    int screenH_ = 0;
};
