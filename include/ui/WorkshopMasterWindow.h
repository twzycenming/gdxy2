#pragma once
// ============================================================================
//  WorkshopMasterWindow -- 作坊总管（lua 界面\窗口\npc\作坊总管.lua，456×511）
//
//  左列 5 个作坊按钮（步摇坊/湛卢坊/七巧坊/生莲坊/同心坊，lua 仅创建 5 个）；
//  右侧显示 段位/等级/熟练、提升熟练（1/5/10/50 次下拉）、提升等级、提升段位。
//  数据：WorkshopStore::Load/Save（角色 数据.blob 的「作坊」数组 + 体力 + 银子）
// ============================================================================

#include <SDL2/SDL.h>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "UIWindow.h"
#include "Was.h"
#include "WasButton.h"
#include "core/WorkshopStore.hpp"

class RoleInfo;

class WorkshopMasterWindow : public UIWindow
{
public:
    ~WorkshopMasterWindow() override;

    bool Init(SDL_Renderer* r, int screenW, int screenH);
    void SetRole(RoleInfo* role);
    void Toggle(int screenW, int screenH);
    void CenterOn(int screenW, int screenH);

    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;

    std::function<void(const std::string&)> OnToast;
    std::function<void()> OnChanged;

protected:
    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;
    void OnMove() override;

private:
    void LoadAssets();
    void LayoutControls();
    void Reload();
    const WorkshopStore::Entry* Cur() const;
    int  CurIndex() const { return selected_; }
    void ActionProficiency();
    void ActionLevel();
    void ActionRank();

    void DrawPanel();
    void DrawShops();
    void DrawStats();
    void DrawButtons();
    int  ShopAt(int mx, int my) const;
    int  TimesAt(int mx, int my) const;
    bool InTimesCombo(int mx, int my) const;
    int  TimesDropAt(int mx, int my) const;
    void DrawTimesCombo();

    SDL_Renderer* renderer_ = nullptr;
    RoleInfo* role_ = nullptr;
    int screenW_ = 0;
    int screenH_ = 0;

    Was panelBase_;
    Was panelFlower_;
    Was boxWas_;
    Was titleWas_;
    Was smallBtn_;
    Was closeWas_;
    bool assetsLoaded_ = false;

    std::unique_ptr<WasButton> closeBtn_;
    std::unique_ptr<WasButton> profBtn_;
    std::unique_ptr<WasButton> levelBtn_;
    std::unique_ptr<WasButton> rankBtn_;

    std::vector<WorkshopStore::Entry> shops_;
    long long silver_ = 0;
    long long stamina_ = 0;
    int selected_ = 0;
    int times_ = 1;
    bool timesDrop_ = false;
};
