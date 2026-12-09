#pragma once
// ============================================================================
//  PawnWindow -- 当铺（lua 界面\窗口\npc\当铺.lua，393×481）
//
//  上部仓库网格 6×4 @(36,36)、下部背包网格 6×4 @(37,247)，右上整理按钮；
//  两网格右侧各有 4 个竖排分页签（15×49，步进 49）。
//  右键仓库物品 → 取出到背包；右键背包物品 → 存入仓库（同类自动堆叠）。
//  数据：PawnStore（角色 数据.blob「当铺栏」+ 物品 位置|512）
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
#include "core/PawnStore.hpp"
#include "core/ItemStore.hpp"

class RoleInfo;
struct Image;

class PawnWindow : public UIWindow
{
public:
    ~PawnWindow() override;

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
    void ReloadWarehouse();
    void ReloadBag();

    void DrawPanel();
    void DrawGrid(int gx, int gy, const std::vector<DbItem>& items, int page,
                  int maxPages, int tabX);
    void DrawTabs(int x, int y, int page, int maxPages);
    SDL_Texture* IconTexture(const std::string& name, int fallbackId);

    int  CellAt(int mx, int my, int gx, int gy, int baseSlot, DbItem** out);
    int  TabAt(int mx, int my, int x, int y, int maxPages) const;

    SDL_Renderer* renderer_ = nullptr;
    RoleInfo* role_ = nullptr;
    int screenW_ = 0;
    int screenH_ = 0;

    Was panelBase_;
    Was panelFlower_;
    Was cellWas_;
    Was tabWas_;
    Was smallBtn_;
    Was closeWas_;
    Was tipWas_;
    bool assetsLoaded_ = false;

    std::unique_ptr<WasButton> closeBtn_;
    std::unique_ptr<WasButton> sortBtn_;

    std::vector<DbItem> warehouse_;
    std::vector<DbItem> bag_;
    int warePage_ = 1;
    int bagPage_ = 1;
    int warePages_ = 1;
    int bagPages_ = 1;
    int hoverWhich_ = -1;
    int hoverIndex_ = -1;

    std::map<int, std::unique_ptr<Image>> icons_;
    std::map<int, bool> iconMissing_;
};

