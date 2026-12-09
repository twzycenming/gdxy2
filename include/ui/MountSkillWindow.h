#pragma once
// ============================================================================
//  MountSkillWindow.h -- 坐骑技能窗（lua 界面\窗口\界面\界面_坐骑_技能.lua）
//
//  337x357，背景 gires2/0x5A8AA272.tcp；
//  技能列表 (35,46,266,55)，描述 (36,120,266,178)，
//  熟练度文本 (147,316,125,15)，进度条 (143,316,128,15)。
// ============================================================================

#include <SDL2/SDL.h>
#include <memory>
#include <string>
#include <vector>

#include "UIWindow.h"
#include "Was.h"
#include "MultiSelectButton.h"
#include "ui/RichText.h"
#include "core/MountStore.hpp"

class MountSkillWindow : public UIWindow
{
public:
    static const int kPanelW = 337;
    static const int kPanelH = 357;

    MountSkillWindow();
    ~MountSkillWindow() override;

    bool Init(SDL_Renderer* r, int screenW = 0, int screenH = 0);
    void SetMount(const MountStore::Mount& mount);
    // 实机自检/脚本用：按列表序号选中技能；越界返回 false。
    bool SelectSkillIndex(int index);

    void Toggle(int screenW, int screenH);
    void CenterOn(int screenW, int screenH);
    void RefreshLayout() { Layout(); }

    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;
    void Update() override;

protected:
    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;
    void OnMove() override;

private:
    void Layout();
    void RefreshDescription();
    bool ListHit(int mx, int my, int* index) const;
    const MountStore::Skill* CurrentSkill() const;

private:
    SDL_Renderer* r_ = nullptr;
    int screenW_ = 0;
    int screenH_ = 0;
    bool inited_ = false;
    bool valid_ = false;

    Was panelWas_;
    Was progressWas_;
    std::unique_ptr<MultiSelectButton> closeBtn_;
    MountStore::Mount mount_;
    int selected_ = -1;

    RichText desc_;
};
