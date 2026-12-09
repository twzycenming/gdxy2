#pragma once
// ============================================================================
//  GiveWindow.h -- 给予窗（lua 界面\窗口\界面\界面_给予.lua）
//
//  345x385，背景 gires2/0x0FE0F4C4.tcp
//    · 关闭按钮    (0,1) → lua 创建关闭按钮(0,1) = 右上角 -26+0, +1
//    · 道具网格    (19,44,309,207)：6 列 x 4 行，格 50，间距 1
//    · 数量输入    (139,272,139,15) 数字输入
//    · 银两输入    (139,306,139,15) 数字输入
//    · 对象文本    (20,340,300,20)  "NPC: xx" / "玩家: xx"
//    · 给予按钮    (147,340,'给予',w=50) 红木中按钮
//
//  交互照 lua：
//    左键格子 → 数量最大值=该格数量；同格再点数量+1；换格数量重置为 1
//    右键格子 → 数量 = 该格数量
//    给予     → 收集 {选中位置, 数量} + 银两 → OnGive(目标, ...)，随后关窗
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
#include "TextBox.h"
#include "res/Image.h"
#include "war/Inventory.h"

struct RoleInfo;

class GiveWindow : public UIWindow
{
public:
    static const int kPanelW = 345;
    static const int kPanelH = 385;

    GiveWindow();
    ~GiveWindow() override;

    bool Init(SDL_Renderer* r, const RoleInfo* role, int screenW = 0, int screenH = 0);

    void SetRole(const RoleInfo* role) { role_ = role; }
    void CenterOn(int screenW, int screenH);
    void SetTarget(const std::string& name, bool isNpc)
    {
        targetName_ = name;
        targetIsNpc_ = isNpc;
    }
    const std::string& TargetName() const { return targetName_; }
    bool TargetIsNpc() const { return targetIsNpc_; }

    // lua 窗口层:打开给予(P)：开关窗口；打开时按目标刷新对象文本、清空输入、重读背包
    void ToggleFor(int screenW, int screenH, const std::string& name, bool isNpc);

    void Refresh();

    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;

    // 给予回调：返回给 NPC 的台词（空串=不说话），由调用方决定后续对话/扣物
    std::function<std::string(const std::string& target, bool isNpc,
                              int slotIndex, int qty, long long silver)> OnGive;

protected:
    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;
    void OnMove() override;

private:
    void Layout();
    void LayoutTabs();
    void RebuildCellMap();
    int  PageCount() const;
    void SetPage(int page);
    int  SlotAt(int mx, int my) const;
    SDL_Texture* IconTexture(int itemId);
    void         ClearIcons();
    int  QtyValue() const;
    long long SilverValue() const;
    void DrawGrid();
    void DrawTargetText();

private:
    SDL_Renderer* r_ = nullptr;
    const RoleInfo* role_ = nullptr;

    Was panelWas_;

    std::unique_ptr<MultiSelectButton> closeBtn_;
    std::unique_ptr<MultiSelectButton> giveBtn_;
    std::unique_ptr<MultiSelectButton> tabBtn_[4];   // 右侧物品栏 1..4（与 BagWindow 同口径）
    std::unique_ptr<TextBox> qtyBox_;
    std::unique_ptr<TextBox> silverBox_;

    std::vector<InvSlot> slots_;
    std::array<int, 24> cellSlots_{};   // 当前页固定格 → slots_ 下标，空格 -1
    int tabPage_ = 1;                   // 0转1页……3转4页
    std::unordered_map<int, Image*> icons_;
    std::unordered_map<int, bool>   iconMissing_;

    std::string targetName_;
    bool        targetIsNpc_ = true;

    int selected_ = -1;       // 选中格子（-1 无）
    int hover_ = -1;

    // 网格几何照 lua 道具网格(19,44,309,207)
    static const int kGridX = 19, kGridY = 44, kGridW = 309, kGridH = 207;
    static const int kCell = 51;   // 50 图 + 1 间距

    int screenW_ = 0, screenH_ = 0;
};
