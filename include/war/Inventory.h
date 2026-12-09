#pragma once
// ============================================================================
//  Inventory.h  --  背包（单机版）
//
//  2026-11 商城任务起：背包不再只是内存，绑定到 sqlite「物品」表
//    · SetRole(rid) 之后，Add/Split/Take 都会同步写库（口径同 lua 服务端）
//    · ReloadFromDb() 从库里重建（位置 1..24 的原样落位）
//    · 未绑定角色（rid_==0）时退回纯内存，战斗演示照样能用
// ============================================================================

#include <string>
#include <vector>

struct InvSlot
{
    int         itemId = 0;
    int         count  = 0;
    std::string name;    // 真实物品名（「物品」表 名称 列；同 id 多名字时以它为准）
    std::string nid;     // 库里主键（内存模式下为空）
    int         pos    = 0;   // 库里「位置」（内存模式下为 0）
};

class Inventory
{
public:
    static Inventory& Get();

    // ---- 角色绑定 / 读档 ----
    void      SetRole(long long rid);
    void      SetMaxSlots(int n) { maxSlots_ = (n > 0 ? n : 24); }
    long long RoleId() const { return rid_; }
    bool      ReloadFromDb();          // 清空并读「物品」表；失败保留原内容并返回 false

    void Clear();
    void Add(int itemId, int count);
    // 商城/掉落用：按名字入库（可叠加则合并），返回失败原因（空串=成功）
    std::string AddNamed(const std::string& utf8Name, int count);

    int  Count(int itemId) const;
    // 按名字查/扣（任务链的「送装备」要判名字，lua 任务NPC给予 只认 items[1].名称）
    //   同 id 多名字时按 id 数量扣，任务链装备名字唯一，够用
    int  CountNamed(const std::string& utf8Name) const;
    bool TakeNamed(const std::string& utf8Name, int n = 1);
    bool Take(int itemId, int n = 1);          // 扣数量，不够返回 false
    // 指定格子扣数量（lua 角色_物品使用(i) 用的是 物品[i] 这一格，不是"同名第一格"）
    bool TakeAt(int index, int n = 1);

    // 拆分：原格留 count-n，新格 count=n（落库时新行用下一个空位）
    bool Split(int index, int n);
    // lua 道具网格:左键弹起 → 角色_物品交换(m.I, 页*24+i)
    //   两格都有物品 → 交换数据库「位置」；目标格空 → 移到目标格。
    //   from/to 都是 0 基的 UI 格子序号（0..23）。
    bool SwapSlots(int from, int to);
    static int MaxSlots() { return 24; }   // 单页格数；实际页数见 BagWindow/ItemStore
    int  MaxBagSlots() const { return maxSlots_; }
    int  EmptySlotCount() const { return maxSlots_ - (int)slots_.size(); }

    const std::vector<InvSlot>& Slots() const { return slots_; }

    // 战斗可用列表（有货 + 表里可用 + 有数值效果），按效果值从大到小
    std::vector<InvSlot> BattleList() const;

    // 单机演示库存（只在没有库、没有角色时用）
    void GiveStarterKit();

private:
    std::vector<InvSlot> slots_;
    int                  maxSlots_ = 24;
    long long            rid_ = 0;
};
