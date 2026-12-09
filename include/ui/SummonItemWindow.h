#pragma once
// ============================================================================
//  SummonItemWindow.h -- 召唤兽物品窗（lua 界面\窗口\召唤\物品.lua）
//
//  lua 原文口径：
//    创建我的窗口('召唤兽物品', 0, 0, 365, 315)
//    置精灵 gires2/0x6E7274CB.tcp
//    打开：置可见(not 可见)（开关式）；置坐标(410, (引擎.高度 - 315) // 2)
//    道具网格 '道具网格' (30, 40, 305, 203)
//        创建格子(50, 50, 1, 1, 4, 6)  → 6 列 × 4 行，格 50、间距 1
//        数据源 __rpc:角色_物品列表(1, true)（整页背包，24 格）
//        召唤是否可用=false 的格子盖一层 50x50 黑 (0,0,0,180) 禁止精灵
//        右键弹起 → __rpc:召唤_物品使用(_数据.nid, m.I)
//    放生按钮 (63, 265) 宽 86 → 确认后 召唤_放生，成功后关窗
//    使用按钮 (207, 265) 宽 86 → 对当前选中格执行右键那一套
//    close 按钮（lua 创建关闭按钮() 默认右上）
//
//  数据/落库由 main 回调（SummonStore::UseItemOnSummon / Release）负责。
// ============================================================================

#include <SDL2/SDL.h>
#include <array>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "UIWindow.h"
#include "Was.h"
#include "MultiSelectButton.h"
#include "res/Image.h"
#include "war/Inventory.h"

class SummonItemWindow : public UIWindow
{
public:
    static const int kPanelW = 365;
    static const int kPanelH = 315;

    SummonItemWindow();
    ~SummonItemWindow() override;

    bool Init(SDL_Renderer* r, int screenW = 0, int screenH = 0);

    // lua 的 _数据（召唤窗口层里当前那只）
    void SetRole(long long rid) { roleId_ = rid; }
    void SetBagPages(int pages);   // 角色_包裹数量：转生+1（1..4 页）
    void SetSummon(const std::string& nid, const std::string& name);
    const std::string& SummonNid() const { return summonNid_; }
    int PanelX() const { return windowX; }
    int PanelY() const { return windowY; }

    void Toggle(int screenW, int screenH);
    void CenterRight(int screenW, int screenH);
    void Refresh();          // 道具网格:打开() → 角色_物品列表(1,true)
    void ShowToast(const std::string& text, int ms = 1600);
    void RefreshLayout() { Layout(); }

    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;
    void Update() override;

    // ---- 动作回调（对应 lua __rpc / 窗口层）----
    std::function<void(const std::string& nid, int slotIndex)> OnUseItem;
    std::function<void(const std::string& nid)> OnRelease;

protected:
    void OnMove() override { Layout(); }   // 拖动窗口时关闭/放生/使用按钮和右侧页签一起走
    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;

private:
    void Layout();
    void LayoutTabs();
    void RebuildCellMap();
    int  PageCount() const { return bagPages_; }
    void SetPage(int page);
    int  SlotAt(int mx, int my) const;
    bool SlotUsable(int idx) const;
    SDL_Texture* IconTexture(int itemId);
    void ClearIcons();
    void DrawGrid();
    void DrawTooltip(int idx, int mx, int my);

private:
    SDL_Renderer* r_ = nullptr;
    int screenW_ = 0;
    int screenH_ = 0;
    bool inited_ = false;
    long long roleId_ = 0;

    std::string summonNid_;
    std::string summonName_;

    Was panelWas_;
    int panelW_ = kPanelW;
    int panelH_ = kPanelH;
    SDL_Texture* panelTex_ = nullptr;

    Was tipWas_;             // gires4/经典红木/元件按钮/透明框_2.tcp（与 BagWindow 同一提示底框）

    Was selWas_;             // gires2/dialog/selectframe.tcp（当前选中）
    SDL_Texture* selTex_ = nullptr;
    int selW_ = 0, selH_ = 0;
    Was hiWas_;              // gires2/dialog/high_light_frame.tcp（悬停高亮）
    SDL_Texture* hiTex_ = nullptr;
    int hiW_ = 0, hiH_ = 0;

    std::unique_ptr<MultiSelectButton> closeBtn_;
    std::unique_ptr<MultiSelectButton> releaseBtn_;
    std::unique_ptr<MultiSelectButton> useBtn_;
    std::unique_ptr<MultiSelectButton> tabBtn_[4];   // 右侧物品栏 1..4

    std::vector<InvSlot> slots_;
    std::array<int, 24> cellSlots_{};   // 当前页固定格 → slots_ 下标，空格 -1
    int tabPage_ = 1;
    int bagPages_ = 1;                  // 0转1页……3转4页
    std::unordered_map<int, Image*> icons_;
    std::unordered_map<int, bool> iconMissing_;

    int selected_ = -1;
    int hover_ = -1;
    int rightDown_ = -1;      // 右键按下时命中的格子（弹起时才真正使用，同 lua 右键弹起）

    std::string toast_;
    uint32_t toastUntil_ = 0;
};
