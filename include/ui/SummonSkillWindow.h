#pragma once
// ============================================================================
//  SummonSkillWindow.h -- 召唤兽技能窗（lua 界面\窗口\召唤\技能.lua）
//
//  尺寸 547x473，背景 gires4/经典红木/窗口底图/召唤兽技能.tcp。
//  天生技能网格 (150,65,500,80)，5 个 54x54 格；佩戴 9 格坐标完全照 lua
//  x{134,69,52,69,136,204,221,204,134} y{180,205,272,339,356,339,272,205,272}。
//  技能图标 magic/icon/%04d.tga；封印 7777 / 未开启 8888 / 类型>5 第9格 9999。
// ============================================================================

#include <SDL2/SDL.h>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "UIWindow.h"
#include "Was.h"
#include "MultiSelectButton.h"
#include "res/Image.h"
#include "core/SummonStore.hpp"

class SummonSkillWindow : public UIWindow
{
public:
    static const int kPanelW = 547;
    static const int kPanelH = 473;

    SummonSkillWindow();
    ~SummonSkillWindow() override;

    bool Init(SDL_Renderer* r, int screenW = 0, int screenH = 0);
    void SetSummon(const SummonStore::Summon& s);
    void Clear();

    void Toggle(int screenW, int screenH);
    void CenterOn(int screenW, int screenH);

    // 自检用：窗口左上角（按钮命中都基于它）
    int PanelX() const { return windowX; }
    int PanelY() const { return windowY; }

    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;

    // lua 支援列表/删除技能：目前只做按钮与提示（脚本本身未绑定逻辑）
    std::function<void()> OnSupportList;
    std::function<void()> OnDeleteSkill;
    std::function<void()> OnOpenResist;

protected:
    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;
    void OnMove() override;

private:
    void Layout();
    void DrawGrid();
    void DrawEquipped();
    void DrawTooltip();
    SDL_Texture* IconTex(int icon, int* w, int* h);
    std::vector<std::string> NaturalSkills() const;

private:
    SDL_Renderer* r_ = nullptr;
    int screenW_ = 0;
    int screenH_ = 0;
    bool inited_ = false;

    Was panelWas_;
    std::unique_ptr<MultiSelectButton> closeBtn_;
    std::unique_ptr<MultiSelectButton> supportBtn_;
    std::unique_ptr<MultiSelectButton> deleteBtn_;

    SummonStore::Summon summon_{};
    bool valid_ = false;

    std::map<int, Image*> icons_;
    std::string toast_;
    uint32_t toastUntil_ = 0;

public:
    // 提示走屏幕中央公共提示框（lua 窗口层:提示窗口），实现见 SummonSkillWindow.cpp
    void ShowToast(const std::string& text, int ms = 1200);
};
