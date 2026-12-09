#pragma once
// ============================================================================
//  SummonRefineWindow.h -- 召唤兽炼妖窗（lua 界面\窗口\召唤\炼妖.lua）
//
//  lua 坐标：
//    485x457，背景 gires2/0x16829301.tcp
//    召唤列表 (21,253,114,184)
//    提交格   (216,65,56,56)
//    道具网格 (156,233,310,207)，6 列 4 行，50x50、1px 间距
//    炼妖按钮 (220,165) 50x24
//    左侧模型 (x+100,y+170)，右侧 动画2 (x+360,y+200)
//  物品栏 4 个标签与角色背包同一套逻辑（按转生 1~4 页、每页 24 格）。
//
//  窗口只做选择/展示，真正的炼妖判定与落库在 SummonStore::Refine。
// ============================================================================

#include <SDL2/SDL.h>

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "UIWindow.h"
#include "Was.h"
#include "WasButton.h"
#include "MultiSelectButton.h"
#include "res/HeroAnim.h"
#include "res/Image.h"
#include "core/SummonStore.hpp"
#include "war/Inventory.h"

class SummonRefineWindow : public UIWindow
{
public:
    static const int kPanelW = 485;
    static const int kPanelH = 457;

    SummonRefineWindow();
    ~SummonRefineWindow() override;

    bool Init(SDL_Renderer* r, int screenW = 0, int screenH = 0);
    void SetRole(long long roleId) { roleId_ = roleId; }
    void Refresh();
    void Toggle(int screenW, int screenH);
    void CenterOn(int screenW, int screenH);

    void ShowToast(const std::string& text, int ms = 1400);

    // 自检用：窗口左上角（按钮/网格命中都基于它）
    int PanelX() const { return windowX; }
    int PanelY() const { return windowY; }

    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;
    void Update() override;

    // lua __rpc 召唤炼妖：bagSlotIndex 是 Inventory 0 基格子
    std::function<void(const std::string& nid, int bagSlotIndex)> OnRefine;

protected:
    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;
    void OnMove() override;

private:
    void Layout();
    void ClearIcons();
    SDL_Texture* IconTexture(int itemId);
    void EnsureAnim();
    void DrawList();
    void DrawGrid();
    void DrawSubmit();
    bool ListHit(int mx, int my, int* index) const;
    bool GridHit(int mx, int my, int* slot) const;
    bool SubmitHit(int mx, int my) const;
    const SummonStore::Summon* Current() const;
    int PageCount() const;
    void SelectPage(int page);

private:
    SDL_Renderer* r_ = nullptr;
    int  screenW_ = 0;
    int  screenH_ = 0;
    bool inited_ = false;
    long long roleId_ = 0;

    Was panelWas_;

    std::unique_ptr<MultiSelectButton> closeBtn_;
    std::unique_ptr<MultiSelectButton> refineBtn_;

    std::vector<SummonStore::Summon> list_;
    int selected_ = -1;
    int scroll_ = 0;

    std::vector<InvSlot> slots_;
    int tabPage_ = 1;
    std::vector<std::unique_ptr<MultiSelectButton>> tabBtn_;

    int selectedSlot_ = -1;   // Inventory 0 基
    int selectedLocal_ = -1;  // 当前页 0..23，用于提交格显示

    std::map<int, Image*> icons_;
    std::map<int, bool>   iconMissing_;

    HeroAnim anim_;
    int animShape_ = 0;
    uint32_t animDye_ = 0;
    bool animLoaded_ = false;

    std::string toast_;
    uint32_t toastUntil_ = 0;
};
