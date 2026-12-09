#include "Inventory.h"
#include "BattleItems.h"
#include "core/ItemLibrary.hpp"
#include "core/ItemStore.hpp"
#include "utils.hpp"
#include <algorithm>
#include <cstdio>

Inventory& Inventory::Get()
{
    static Inventory inst;
    return inst;
}

void Inventory::SetRole(long long rid)
{
    rid_ = rid;
    maxSlots_ = ItemStore::BagMaxSlotsForRole(rid);
}

void Inventory::Clear()
{
    slots_.clear();
}

bool Inventory::ReloadFromDb()
{
    if (rid_ <= 0) return false;

    std::vector<DbItem> rows;
    if (!ItemStore::LoadBag(rid_, rows))
    {
        Log("[INV] 读物品表失败: %s\n", ItemStore::LastError().c_str());
        return false;
    }

    slots_.clear();
    for (const DbItem& r : rows)
    {
        const ItemDef* def = ItemByName(r.name.c_str());
        if (!def)
        {
            Log("[INV] 物品表里有未知物品名：%s（跳过）\n", r.name.c_str());
            continue;
        }
        InvSlot s;
        s.itemId = def->id;
        s.name   = r.name;               // 同 id 多名字（默认/香草）时以「物品」表 名称 为准
        s.count  = r.count;
        s.nid    = r.nid;
        s.pos    = r.pos;
        slots_.push_back(s);
    }
    Log("[INV] 读档 rid=%lld 背包 %d 格\n", rid_, (int)slots_.size());
    return true;
}

std::string Inventory::AddNamed(const std::string& utf8Name, int count)
{
    if (count <= 0) return "数量不合法";

    // 绑定角色：真正落库（服务端 商城购买 → 物品_添加 → 存档写 物品 表）
    if (rid_ > 0)
    {
        const std::string err = ItemStore::AddNamed(rid_, utf8Name, count);
        if (!err.empty()) return err;
        ReloadFromDb();
        return std::string();
    }

    // 未绑定（战斗演示）：纯内存
    const ItemDef* def = ItemByName(utf8Name.c_str());
    if (!def) return "物品库里没有这个物品";
    Add(def->id, count);
    return std::string();
}

// 按名字统计数量（任务链 分类3「送物品」要判 items[1].名称 == self.物品）
int Inventory::CountNamed(const std::string& utf8Name) const
{
    int total = 0;
    for (const InvSlot& s : slots_)
        if (s.name == utf8Name) total += s.count;
    return total;
}

// 按名字扣数量：先查够不够，再按该名字对应的 itemId 走 Take（落库/合并规则都在 Take 里）
bool Inventory::TakeNamed(const std::string& utf8Name, int n)
{
    if (n <= 0) return true;
    int total = 0;
    int itemId = 0;
    for (const InvSlot& s : slots_)
    {
        if (s.name != utf8Name) continue;
        total += s.count;
        itemId = s.itemId;
    }
    if (itemId <= 0 || total < n) return false;
    return Take(itemId, n);
}

void Inventory::Add(int itemId, int count)
{
    if (itemId <= 0 || count <= 0) return;
    // 绑定角色时走库（合并/开新格都由 ItemStore 的叠加规则处理）
    if (rid_ > 0)
    {
        const ItemDef* d = ItemById(itemId);
        if (d)
        {
            const std::string err = AddNamed(d->name, count);
            if (!err.empty()) Log("[INV] Add(%d,%d) 入库失败: %s\n", itemId, count, err.c_str());
            return;
        }
    }

    // 叠加上限走 lua 物品库.lua 的 叠加 字段（默认 1）：先填满同类格子，再开新格
    const ItemDef* nd = ItemById(itemId);
    int stack = (nd && nd->stack > 0) ? nd->stack : 1;
    if (stack > 999999) stack = 999999;

    for (size_t i = 0; i < slots_.size() && count > 0; ++i)
    {
        if (slots_[i].itemId != itemId) continue;
        if (slots_[i].count >= stack) continue;
        int room = stack - slots_[i].count;
        int put  = std::min(room, count);
        slots_[i].count += put;
        count -= put;
    }

    while (count > 0 && (int)slots_.size() < maxSlots_)
    {
        InvSlot s;
        s.itemId = itemId;
        s.name   = nd ? nd->name : "";
        s.count  = std::min(count, stack);
        slots_.push_back(s);
        count -= s.count;
    }
}

int Inventory::Count(int itemId) const
{
    int total = 0;
    for (size_t i = 0; i < slots_.size(); ++i)
        if (slots_[i].itemId == itemId) total += slots_[i].count;
    return total;
}

bool Inventory::Take(int itemId, int n)
{
    if (n <= 0) return true;
    for (size_t i = 0; i < slots_.size(); ++i) {
        if (slots_[i].itemId != itemId) continue;
        if (slots_[i].count < n) return false;

        const int left = slots_[i].count - n;
        if (rid_ > 0 && !slots_[i].nid.empty())
        {
            if (left > 0) { if (!ItemStore::UpdateCount(slots_[i].nid, left)) return false; }
            else          { if (!ItemStore::Delete(slots_[i].nid))             return false; }
        }

        if (left <= 0) slots_.erase(slots_.begin() + i);
        else           slots_[i].count = left;
        return true;
    }
    return false;
}

bool Inventory::TakeAt(int index, int n)
{
    if (n <= 0) return true;
    if (index < 0 || index >= (int)slots_.size()) return false;

    InvSlot& s = slots_[index];
    if (s.count < n) return false;

    const int left = s.count - n;
    if (rid_ > 0 && !s.nid.empty())
    {
        if (left > 0) { if (!ItemStore::UpdateCount(s.nid, left)) return false; }
        else          { if (!ItemStore::Delete(s.nid))             return false; }
    }

    if (left <= 0) slots_.erase(slots_.begin() + index);
    else           s.count = left;
    return true;
}

bool Inventory::Split(int index, int n)
{
    if (index < 0 || index >= (int)slots_.size()) return false;
    if (n <= 0 || n > slots_[index].count) return false;       // 拆 0 / 超过持有量不合法
    if (n == slots_[index].count)
    {
        // lua: 数量 == n 时走 物品_交换合并（整堆移到空位，不产生新行）
        if (rid_ > 0 && !slots_[index].nid.empty())
        {
            const int slot = ItemStore::FindFreeBagSlot(rid_);
            if (slot <= 0) return false;
            if (!ItemStore::MoveToBag(slots_[index].nid, slot)) return false;
            ReloadFromDb();
            return true;
        }
        return false;
    }

    if (rid_ > 0)
    {
        // 走库：扣原行 + 插一行到空位（服务端 角色_物品拆分 同口径）
        // 名字必须用源行真实名字（同 id 可能对应多个名字）
        InvSlot& src = slots_[index];
        if (src.nid.empty()) return false;
        const std::string nm = src.name.empty()
                             ? (ItemById(src.itemId) ? ItemById(src.itemId)->name : "")
                             : src.name;
        if (nm.empty()) return false;
        if (!ItemStore::UpdateCount(src.nid, src.count - n)) return false;
        const int slot = ItemStore::FindFreeBagSlot(rid_);
        if (slot <= 0)
        {
            ItemStore::UpdateCount(src.nid, src.count);   // 回滚
            Log("[INV] 拆分失败：没有空背包位\n");
            return false;
        }
        // 插到指定空位：不参与"同类合并"（否则刚扣掉的量又被合并回原行，等于没拆）
        const std::string err = ItemStore::AddNamedAt(rid_, nm, n, slot);
        if (!err.empty())
        {
            ItemStore::UpdateCount(src.nid, src.count);   // 回滚
            Log("[INV] 拆分入库失败: %s\n", err.c_str());
            return false;
        }
        ReloadFromDb();
        return true;
    }

    if ((int)slots_.size() >= maxSlots_) return false;
    InvSlot s;
    s.itemId = slots_[index].itemId;
    s.count  = n;
    slots_[index].count -= n;
    slots_.push_back(s);
    return true;
}

bool Inventory::SwapSlots(int from, int to)
{
    if (from < 0 || from >= (int)slots_.size()) return false;
    if (to < 0 || to >= maxSlots_) return false;
    if (from == to) return true;

    // 拾取/换格只在绑定角色的库里做；内存演示也允许同 vector 交换
    if (rid_ <= 0)
    {
        if (to >= (int)slots_.size()) return false;
        std::swap(slots_[from], slots_[to]);
        return true;
    }

    const InvSlot& src = slots_[from];
    if (src.nid.empty()) return false;

    // 目标格：优先按 UI 格子序号找已占用的行；否则按 位置 = to+1 找。
    int targetIndex = -1;
    int targetPos = to + 1;
    if (to < (int)slots_.size())
    {
        targetIndex = to;
        targetPos = slots_[to].pos;
    }
    else
    {
        for (int i = 0; i < (int)slots_.size(); ++i)
        {
            if (slots_[i].pos == to + 1)
            {
                targetIndex = i;
                targetPos = slots_[i].pos;
                break;
            }
        }
    }
    if (targetIndex == from) return true;

    const bool ok = (targetIndex < 0)
        ? ItemStore::MoveToBag(src.nid, targetPos)
        : ItemStore::SwapBagSlots(src.nid, src.pos,
                                  slots_[targetIndex].nid, targetPos);
    if (!ok)
    {
        Log("[INV] 换格失败 %d→%d: %s\n", from + 1, to + 1,
            ItemStore::LastError().c_str());
        return false;
    }

    ReloadFromDb();
    Log("[INV] 换格成功 %d→%d nid=%s\n", from + 1, to + 1, src.nid.c_str());
    return true;
}

std::vector<InvSlot> Inventory::BattleList() const
{
    std::vector<InvSlot> out;
    for (size_t i = 0; i < slots_.size(); ++i) {
        const BattleItemDef* d = BattleItemById(slots_[i].itemId);
        if (!d || !d->battle || d->kind == 0 || d->custom) continue;   // 战斗不可用 / 无效果 / 专属脚本未移植
        out.push_back(slots_[i]);
    }
    // 效果值从大到小：气血类在前、魔法类在后（和原来菜单的排序口径一致）
    std::sort(out.begin(), out.end(), [](const InvSlot& a, const InvSlot& b) {
        const BattleItemDef* da = BattleItemById(a.itemId);
        const BattleItemDef* db = BattleItemById(b.itemId);
        if (da->kind != db->kind) return da->kind < db->kind;
        if (da->value != db->value) return da->value > db->value;
        return a.itemId < b.itemId;
    });
    return out;
}

// 演示库存：香草/金针/灵芝（气血）、黑山药/羊脂仙露/九花玉露丸（魔法）
// 只在没有绑定角色、库里也没有物品时使用
void Inventory::GiveStarterKit()
{
    if (rid_ > 0) return;      // 有档案就别塞演示数据
    if (!slots_.empty()) return;

    Add(1,  10);   // 香草       +HP100
    Add(4,  10);   // 金针       +HP400
    Add(18, 5);    // 灵芝       +HP1000（desc）
    Add(6,  10);   // 黑山药     +MP100
    Add(23, 5);    // 羊脂仙露   +MP1000
    Add(5,  3);    // 九花玉露丸 +MP17500
}
