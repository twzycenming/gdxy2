#pragma once
// ============================================================================
//  BagWindow.h -- 道具窗（lua 界面\窗口\道具\道具.lua）
//
//  363x468，gires2/0x83084DEB.tcp，坐标照 lua：
//    · 现金/师贡 按钮 (16,205) 宽 44
//    · 银子文本 (68,208) / 存款文本 (243,208)
//    · 装备网格 (11,33) 195x165（12 个格子，lua 里的坐标）
//    · 物品网格 (15,238) 305x203（6 列 x 4 行 = 24 格，格 50x50）
//  数据：Inventory（最小背包），装备暂无数据源（存档里没有装备表）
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
#include "WasButton.h"
#include "ui/MultiSelectButton.h"
#include "res/Image.h"
#include "core/DatabaseInit.hpp"
#include "core/ItemStore.hpp"
#include "war/Inventory.h"

class BagWindow : public UIWindow
{
public:
    BagWindow();
    ~BagWindow() override;

    bool Init(SDL_Renderer* r, const RoleInfo* role, int screenW = 0, int screenH = 0);

    void SetRole(const RoleInfo* role) { role_ = role; }

    // 重新从 Inventory 拉一遍（拆完/用药后刷新）
    void Refresh();
    void RefreshEquips();      // 读「物品」表 位置&256 的装备行（lua 装备栏）

    // lua 窗口层:提示窗口 的等价物（画在窗口底部一行的短提示）
    void ShowToast(const std::string& utf8Text, int ms = 1800);

    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;
    void Close() override;

    // 自检用：强制把提示框挂到某一格（不依赖真实鼠标事件）
    void DebugHoverSlot(int slotIndex, int mx, int my)
    {
        hoverSlot_ = slotIndex;
        hoverEquip_ = -1;
        hoverX_ = mx;
        hoverY_ = my;
        debugHoverHold_ = true;
    }
    // 自检：按 nid 找当前背包里的格号（0 基，-1 没找到）
    int DebugFindSlotByNid(const std::string& nid) const
    {
        for (size_t i = 0; i < slots_.size(); ++i)
            if (slots_[i].nid == nid) return (int)i;
        return -1;
    }
    // 自检：把提示框挂到装备位（part 1..12）；实现里按 kEqSlots 算格子中心
    void DebugHoverEquip(int part);
    // 自检：当前"手上拿着的"物品 nid（lua 鼠标层.附加），空了说明拿起态丢了
    const std::string& DebugDragNid() const { return dragNid_; }

    int  BgWidth()  const { return kPanelW; }
    int  BgHeight() const { return kPanelH; }

    // 事件：某个格子要求拆分（调用方负责弹拆分窗并回调 Inventory::Split）
    std::function<void(int slotIndex, int count)> OnRequestSplit;
    // 事件：Shift+左键道具 = 把 [道具名] 插入聊天输入框（lua 道具网格:左键弹起 → 界面层:输入对象）
    std::function<void(int itemId, const std::string& name)> OnRequestItemToChat;
    // 事件：图标上右键 = 使用物品（lua 道具网格:右键弹起 → 角色_物品使用）
    std::function<void(int slotIndex)> OnUseSlot;
    // 事件：背包格子里的"装备"右键 = 穿上（lua 角色_物品使用 返回 3 到装备）
    std::function<void(int slotPos)> OnEquipItem;
    // 事件：装备位上右键 = 脱下（lua 装备网格:右键弹起 → 角色_脱下装备）
    std::function<void(int part)> OnUnequipSlot;

    // 事件：点「丢弃」按钮 → 调用方弹 lua 确认窗口；确定后调 DropSlotByNid
    //   lua 道具.lua:285-293 丢弃按钮只认当前选中道具，先确认再 角色_物品丢弃
    std::function<void(int slotIndex, const std::string& name, const std::string& nid)>
        OnRequestDrop;
    // 事件：点「摆摊」按钮（lua 角色_摆摊出摊 → 窗口层:打开摆摊盘点）
    std::function<void()> OnStall;
    // 确认丢弃：按 nid 从「物品」表删整堆（等价 lua 物品:丢弃() 无 N → 删除整行）
    bool DropSlotByNid(const std::string& nid);
    // 当前选中的背包格（-1 无）
    int  SelectedSlot() const { return selected_; }

    // ---- 战斗中当"战斗道具"面板用 -------------------------------------------
    //   lua 战斗_人物菜单.lua:31-35  道具按钮 → 窗口层:打开战斗道具
    //   lua 道具.lua:480 打开战斗道具 = 打开同一个道具窗（道具网格就是背包 6x4）
    //   lua 道具.lua:218-230 右键弹起：__rol.是否战斗 → 不是「战斗是否可用」的直接 return，
    //                        是的话 道具:置可见(false) + 鼠标层.道具 = m + coroutine.resume(...,m.I)
    //   即：战斗中这个窗口只用来选药，选完立刻关窗，由主循环把道具 id 交给 BattleMenu 选目标。
    void SetBattleMode(bool on);
    bool BattleMode() const { return battleMode_; }
    // 战斗选中药 → 回调道具 id（调用方负责关窗 + 切到"选目标"）
    std::function<void(int itemId)> OnBattlePick;

    // 指针层：鼠标是否压在可点的物品格 / 装备格上（lua 界面\鼠标\物品.lua 悬停 → 手指形状）
    //   窗口打开时才算；调用方用它把自绘指针切成 手指(c)，避免战场的"攻击"形状从窗口底下透上来
    bool HoverItemAt(int mx, int my) const;

    // lua 鼠标层.附加：手上拿着道具时，指针跑到窗口外（地图上）的按下/抬起
    //   也得先交给道具窗 —— 地图上抬起 = 物品:丢弃()，抬起前那次按下不能去寻路
    bool HoldsMouseAttachment() const override { return !dragNid_.empty(); }

protected:
    bool IsInWindow(int mx, int my) const override;
    void OnMove() override;      // 拖动窗口时 7 个按钮 + 右侧页签跟着走
    bool IsDragArea(int mx, int my) const override;

private:
    void Layout();
    int  CellAt(int mx, int my) const;     // 命中物品网格第几格（0..23，-1 未命中）
    int  SlotAt(int mx, int my) const;     // 命中物品网格的 slots_ 下标（-1 未命中/空格）
    int  CellOfSlot(int slot) const;       // slots_ 下标 → 固定 UI 格子（0..23）
    void RebuildCellMap();                 // 按数据库「位置」重建 24 格固定映射
    int  FindSlotByNid(const std::string& nid) const;   // nid → slots_ 下标（-1 无）
    void SyncDragSlot();                   // 按 dragNid_ 重新定位拿起的物品（切页/刷新后用）
    bool SortBag();                        // lua 角色_物品整理：按物品 id 升序，位置 1..N
    int  PageCount() const;                // lua 角色_包裹数量()：转生+1（1..4 页）
    int  EquipSlotAt(int mx, int my) const; // 命中装备网格部位（1..12，-1 未命中/隐藏格）
    void BattlePick(int slotIndex);        // 战斗选药（只有"战斗是否可用"能选）

    // lua 道具.lua:19-28（前显示 / 置动画模型）
    //   前显示 → self.动画:显示(x + 280, y + 140)
    //   置动画模型(原形) → 动作{外形=原形, 模型='attack'} + 置循环(true)
    void EnsureAttackAnim();               // 按当前角色外形装载/切换 attack.tcp（失败/同形不重读）
    void DrawRoleAttackAnim();             // 前显示：窗口内 (280,140) 画一帧

    // lua 图标：item/item120/<编号>.tga（120x120），按需装载并缓存；
    // 背包最多 24 格，缓存量有界，关窗口时统一释放
    SDL_Texture* IconTexture(int itemId);
    void         ClearIcons();

    // lua 物品提示（界面\鼠标\物品.lua）：名称 + 描述 + 装备取描述，
    // 描述里的 #r 换行、#Y/#R/#G/#W/#B/#cRRGGBB 颜色按 lua 口径渲染
    void DrawTooltip(int slotIndex, int mx, int my);
    void DrawEquipTooltip(int part, int mx, int my);
    void DrawTipPanel(const std::string& name, const std::string& desc,
                      const std::string& attr, int iconItemId, int mx, int my,
                      const std::string& category = std::string());

private:
    static const int kPanelW = 363;
    static const int kPanelH = 468;

    const RoleInfo* role_ = nullptr;

    Was panelWas_;
    Was closeWas_;
    Was cashWas_;
    SDL_Texture* panelTex_ = nullptr;
    int panelTexW_ = 0;
    int panelTexH_ = 0;

    std::unique_ptr<WasButton> closeBtn_;
    std::unique_ptr<MultiSelectButton> cashBtn_;
    std::unique_ptr<MultiSelectButton> unlockBtn_;
    std::unique_ptr<MultiSelectButton> useBtn_;
    std::unique_ptr<MultiSelectButton> sortBtn_;
    std::unique_ptr<MultiSelectButton> dropBtn_;
    std::unique_ptr<MultiSelectButton> stallBtn_;
    std::vector<std::unique_ptr<MultiSelectButton>> tabBtn_;

    std::vector<InvSlot> slots_;
    std::array<int, 24>  cellSlot_;   // UI 固定格 0..23 → slots_ 下标；-1 空格
    std::vector<DbItem>  equips_;      // 装备（pos = 部位|256）
    bool showShiGong_ = false;
    bool moneyLogged_ = false;   // 金额只在本次打开时打一条日志，避免每帧刷屏
    long long lastSilver_ = -1;  // 上次绘制的银子（变化时打一条，便于实测金额实时刷新）
    long long lastDeposit_ = -1;
    int  selected_ = -1;
    int  dragSlot_ = -1;          // lua 鼠标层.附加：已拿起、跟随鼠标的物品（slots_ 下标）
    int  dragCell_ = -1;          // 拿起物品在当前页的固定 UI 格（0..23；不在当前页为 -1）
    std::string dragNid_;         // 拿起物品 nid（lua m.self 的稳定标识，切页不清）
    int  dragPos_ = 0;            // 拿起物品的绝对位置 1..96（lua m.I），跨页判断/交换都用它
    bool suppressPick_ = false;   // 换格那一下的鼠标抬起不要再把目标格拿起
    int  tabPage_ = 1;           // lua 物品栏 1..4：0转1页24格，1转2页……3转4页96格

    std::unordered_map<int, Image*> icons_;   // itemId -> 120x120 图标（含缺失标记）
    std::unordered_map<int, bool>   iconMissing_;

    // lua 拿起物品时的选中框 gires2/dialog/selectframe.tcp（画在 (x-1,y-1)）
    Was selWas_;
    SDL_Texture* selTex_ = nullptr;
    int selW_ = 0, selH_ = 0;

    int hoverSlot_ = -1;                       // 鼠标悬停的格子（-1 无）
    int hoverEquip_ = -1;                      // 鼠标悬停的装备位（part 1..12，-1 无）
    bool debugHoverHold_ = false;              // 自检：锁住 hoverSlot_，别被真实鼠标移动清掉
    int hoverX_ = 0, hoverY_ = 0;              // 鼠标位置（给提示框定位）

    // lua 界面\鼠标\物品.lua 的提示底框 gires4/经典红木/元件按钮/透明框_2.tcp（310 宽九宫格拉伸）
    Was tipWas_;
    // 装备「取描述」文本缓存：nid → 文本（悬停时读一次「物品」表数据 blob，别每帧查库）
    std::unordered_map<std::string, std::string> attrCache_;

    std::string toast_;                        // 底部短提示（"你已经满血！"/"该物品无法使用。"）
    uint32_t    toastUntil_ = 0;

    bool battleMode_ = false;                  // true = 战斗中的"战斗道具"面板（只能选药）

    int screenW_ = 0;
    int screenH_ = 0;

    // 道具窗右上角的角色攻击动画（lua 道具:置动画模型 → 对象/基类/动作 模型='attack'）
    //   animShape_ > 0 = 已按该外形装好；< 0 = 该外形读不到/解析失败，别再每帧重读盘
    std::unique_ptr<Was> animWas_;
    int  animShape_  = 0;
    bool animNoteLogged_ = false;
};
