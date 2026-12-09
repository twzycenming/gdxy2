#pragma once
// ============================================================================
//  WorkshopWindow -- 作坊窗口（lua 界面\窗口\作坊\作坊.lua + 炼化装备.lua + 炼器.lua）
//
//  536×542，经典红木窗口；顶部 炼化装备 / 炼器 两个标签。
//  · 左侧作坊列表（炼化 tab）/ 炼器坊说明（炼器 tab）
//  · 中部 6 个提交格（炼器 tab 为 5 个，含神功笔录位）
//  · 底部 6×4 背包格（点击物品提交）
//  · 现金/体力/好心值、消耗、价值、提交按钮、保留属性
//  数据：WorkshopStore（作坊数组、银子、体力、炼化/炼器属性）
// ============================================================================

#include <SDL2/SDL.h>
#include <array>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "UIWindow.h"
#include "Was.h"
#include "WasButton.h"
#include "MultiSelectButton.h"
#include "core/ItemStore.hpp"
#include "core/WorkshopStore.hpp"
#include "res/Image.h"
#include "ui/TextRender.h"

class RoleInfo;

class WorkshopWindow : public UIWindow
{
public:
    ~WorkshopWindow() override;

    bool Init(SDL_Renderer* r, int screenW, int screenH);
    void SetRole(RoleInfo* role);
    void Toggle(int screenW, int screenH);
    void CenterOn(int screenW, int screenH);
    void Reload();
    void Close() override;

    // lua 作坊秘籍: 打开作坊窗口(数据) —— 用秘籍里的数值覆盖左侧作坊信息
    void SetPreset(const std::string& name, const std::string& achievement,
                   const std::string& rank, const std::string& proficiency,
                   const std::string& level);

    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;

    std::function<void()> OnBagChanged;
    std::function<void()> OnChanged;
    std::function<void(const std::string&)> OnToast;

protected:
    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;
    void OnMove() override;

private:
    void LoadAssets();
    void LayoutControls();
    void ReloadBag();
    void RebuildBagMap();
    void LayoutBagTabs();
    int  PageCount() const;
    void SetBagPage(int page);
    void SetTab(int tab);
    void SelectShop(int actualIndex);
    void RefreshPreview();
    void AddBagItem(int bagIndex);
    void RemoveSubmit(int slot);
    void DoSubmit();
    void DrawPanel();
    void DrawTabs();
    void DrawShopList();
    void DrawStats();
    void DrawSubmitGrid();
    void DrawBagGrid();
    void DrawFormula();
    void DrawFormulaPopup();
    void DrawPreviewTexts();
    void DrawTooltip(int bagIndex);
    void DrawListBox(int x, int y, int w, int h);

    // 公式查询 文本组合（lua 界面\自定义.lua 创建文本组合 + 炼化装备.lua 选中事件）
    bool HandleFormulaEvent(const SDL_Event& e);
    void ApplyFormula(int idx);
    bool InFormulaCombo(int mx, int my) const;
    bool InFormulaPopup(int mx, int my) const;
    int  FormulaRowAt(int mx, int my) const;
    int  FormulaCount() const;
    int  FormulaVisibleRows() const;
    int  FormulaMaxScroll() const;
    const char* FormulaName(int idx) const;
    const char* FormulaCellLabel(int idx, int slot) const;
    void DrawFormulaCellGhost(int slot, int x, int y, int w, int h);

    SDL_Texture* FrameTex(Was& w);
    SDL_Texture* IconTexture(int itemId);
    WorkshopStore::SubmitItem* SubmitAt(int slot);
    int  SubmitCount() const;
    int  SubmittedSameNid(const std::string& nid) const;
    int  SlotCount() const { return tab_ == 0 ? 6 : 5; }
    int  ShopForExec() const { return tab_ == 1 ? 5 : selectedShop_; }
    void SubmitRect(int slot, int* x, int* y, int* w, int* h) const;
    void BagCellRect(int cell, int* x, int* y, int* w, int* h) const;
    int  BagCellAt(int mx, int my) const;
    int  SubmitSlotAt(int mx, int my) const;
    int  ShopRowAt(int mx, int my) const;

    SDL_Renderer* renderer_ = nullptr;
    RoleInfo*     role_ = nullptr;
    int screenW_ = 0;
    int screenH_ = 0;

    Was panelBase_;
    Was panelFlower_;
    Was listBg_;
    Was listTitle_;
    Was tagBar_;
    Was animBox_;
    Was cellBg_;
    Was cellFrame_;
    Was submitCell_;
    Was closeWas_;
    std::unique_ptr<WasButton> closeBtn_;
    std::unique_ptr<WasButton> submitBtn_;
    std::unique_ptr<WasButton> retainBtn_;
    Was tabWas_;
    Was smallBtn_;
    Was checkWas_;
    Was tipWas_;
    Was downWas_;
    bool downLoaded_ = false;

    // 公式查询 组合框：lua 文本组合 at (345,71) 155x16，弹出 155x120
    int  formulaIdx_ = 0;        // 当前选中的公式（每个标签页各自的组合框，切页时归 1）
    bool formulaOpen_ = false;
    bool formulaArrowHover_ = false;
    bool formulaArrowDown_ = false;
    int  formulaHover_ = -1;
    int  formulaScroll_ = 0;

    bool assetsLoaded_ = false;
    bool closeLoaded_ = false;
    bool tipLoaded_ = false;

    std::unique_ptr<MultiSelectButton> tabBtn_[4];   // 右侧物品栏 1..4（与 BagWindow 同逻辑）

    int tab_ = 0;
    int selectedShop_ = 0;
    int selectedBag_ = -1;
    int hoverBag_ = -1;
    bool retain_ = false;

    std::vector<WorkshopStore::Entry> shops_;
    std::vector<DbItem> bag_;
    std::array<int, 24> cellBag_{};   // 当前页固定格 → bag_ 下标，空格 -1
    int tabPage_ = 1;                // 当前物品栏页 1..4（角色转生+1）
    std::array<WorkshopStore::SubmitItem, 6> submit_;
    std::array<bool, 6> submitUsed_{};
    WorkshopStore::Result preview_;
    long long silver_ = 0;
    long long stamina_ = 0;
    long long good_ = 0;

    bool        preset_ = false;
    std::string presetName_, presetAchievement_, presetRank_, presetProficiency_, presetLevel_;

    std::map<int, Image*> icons_;
    std::map<int, bool> iconMissing_;
};

