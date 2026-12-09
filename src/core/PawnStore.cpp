#include "core/PawnStore.hpp"

#include <algorithm>
#include <set>
#include <vector>

#include "core/DatabaseInit.hpp"
#include "core/ItemLibrary.hpp"
#include "core/WorkshopStore.hpp"
#include "SQLiteDB.h"

namespace
{
const int kWarehouseFlag = 512;
const int kPageSize = 24;

int ToIntOf(const SQLiteDB::Row& r, const char* k)
{
    auto it = r.find(U(k));
    return it == r.end() ? 0 : SQLiteDB::ToInt(it->second);
}

std::string ToStrOf(const SQLiteDB::Row& r, const char* k)
{
    auto it = r.find(U(k));
    return it == r.end() ? std::string() : SQLiteDB::ToString(it->second);
}

LuaValue UnpackOf(const SQLiteDB::Row& r, const char* k)
{
    auto it = r.find(U(k));
    if (it == r.end()) return LuaValue::Nil();
    const SQLiteDB::Blob blob = SQLiteDB::ToBlob(it->second);
    if (blob.empty()) return LuaValue::Nil();
    return LuaValue::Unpack(blob);
}

int BankSlotsOf(const RoleInfo& role)
{
    long long n = role.DataNumDefault("当铺栏", 0);
    if (n < 0) n = 0;
    if (n > 3) n = 3;
    return (int)n;
}

bool IsWarehousePos(int pos) { return (pos & kWarehouseFlag) != 0; }

int GlobalSlot(int pos) { return pos & 0xFF; }

int PageOfPos(int pos)
{
    const int g = GlobalSlot(pos);
    if (g <= 0) return 0;
    return (g - 1) / kPageSize + 1;
}

int IndexOfPos(int pos)
{
    const int g = GlobalSlot(pos);
    if (g <= 0) return 0;
    return (g - 1) % kPageSize + 1;
}

// 仓库第 page 页（从 1 起）第一个空位对应的全局格号
int FirstFreeGlobal(long long rid, int page, const std::set<int>& used)
{
    const int base = (page - 1) * kPageSize;
    for (int i = 1; i <= kPageSize; ++i)
        if (!used.count(base + i)) return base + i;
    return 0;
}

bool UpdatePos(const std::string& nid, int pos)
{
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str())) return false;
    SQLiteDB::Params p;
    p.push_back((long long)pos);
    p.push_back(nid);
    const bool ok = db.Execute("UPDATE \"物品\" SET 位置 = ? WHERE nid = ?", p);
    db.Close();
    return ok;
}

} // namespace

namespace PawnStore
{

int PageCount(const RoleInfo& role)
{
    return BankSlotsOf(role) + 1;
}

int Bar(const RoleInfo& role)
{
    return BankSlotsOf(role);
}

int Pages(const RoleInfo& role)
{
    return PageCount(role);
}

bool LoadPage(long long rid, int page, std::vector<DbItem>& out)
{
    out.clear();
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str(), true)) return false;
    SQLiteDB::Params p;
    p.push_back(rid);
    SQLiteDB::Rows rows;
    if (!db.Query("SELECT nid, 名称, 数量, 位置, 数据 FROM \"物品\" WHERE rid = ? ORDER BY 位置", p, rows))
    {
        db.Close();
        return false;
    }
    for (const auto& r : rows)
    {
        DbItem it;
        it.nid = ToStrOf(r, "nid");
        it.name = ToStrOf(r, "名称");
        it.count = ToIntOf(r, "数量");
        it.pos = ToIntOf(r, "位置");
        it.data = UnpackOf(r, "数据");
        if (!IsWarehousePos(it.pos) || it.name.empty()) continue;
        if (PageOfPos(it.pos) != page) continue;
        out.push_back(std::move(it));
    }
    std::sort(out.begin(), out.end(), [](const DbItem& a, const DbItem& b) { return a.pos < b.pos; });
    db.Close();
    return true;
}

bool Deposit(long long rid, const std::string& nid, int page)
{
    std::vector<DbItem> bag;
    if (!ItemStore::LoadBag(rid, bag)) return false;
    const DbItem* item = nullptr;
    for (const auto& it : bag)
        if (it.nid == nid) { item = &it; break; }
    if (!item) return false;

    const ItemDef* def = ItemByName(item->name.c_str());
    const int stack = def && def->stack > 1 ? def->stack : 1;

    // lua 仓库右键存入：先找当前页同名未满堆，能叠就叠
    std::vector<DbItem> pageItems;
    LoadPage(rid, page, pageItems);
    if (stack > 1)
    {
        for (const auto& t : pageItems)
        {
            if (t.name != item->name || t.count >= stack) continue;
            const int take = std::min(item->count, stack - t.count);
            if (take <= 0) continue;
            if (!ItemStore::UpdateCount(t.nid, t.count + take)) return false;
            if (take == item->count) return ItemStore::Delete(item->nid);
            return ItemStore::UpdateCount(item->nid, item->count - take);
        }
    }

    // 当前页已占用格
    std::set<int> used;
    for (const auto& it : pageItems) used.insert(GlobalSlot(it.pos));
    const int g = FirstFreeGlobal(rid, page, used);
    if (g <= 0) return false;
    return UpdatePos(nid, g | kWarehouseFlag);
}

bool Withdraw(long long rid, const std::string& nid)
{
    std::vector<DbItem> bag;
    ItemStore::LoadBag(rid, bag);

    // 先查仓库行，拿到名称/数量
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str(), true)) return false;
    SQLiteDB::Params p;
    p.push_back(rid);
    SQLiteDB::Rows rows;
    db.Query("SELECT nid, 名称, 数量, 位置, 数据 FROM \"物品\" WHERE rid = ? ORDER BY 位置", p, rows);
    std::string name;
    int count = 0;
    bool found = false;
    for (const auto& r : rows)
    {
        if (ToStrOf(r, "nid") != nid) continue;
        const int pos = ToIntOf(r, "位置");
        if (!IsWarehousePos(pos)) continue;
        name = ToStrOf(r, "名称");
        count = ToIntOf(r, "数量");
        found = true;
        break;
    }
    db.Close();
    if (!found) return false;

    // lua 道具右键取出：先并入背包同名未满堆
    const ItemDef* def = ItemByName(name.c_str());
    const int stack = def && def->stack > 1 ? def->stack : 1;
    if (stack > 1)
    {
        for (const auto& t : bag)
        {
            if (t.name != name || t.count >= stack) continue;
            const int take = std::min(count, stack - t.count);
            if (take <= 0) continue;
            if (!ItemStore::UpdateCount(t.nid, t.count + take)) return false;
            if (take == count) return ItemStore::Delete(nid);
            return ItemStore::UpdateCount(nid, count - take);
        }
    }

    const int slot = ItemStore::FindFreeBagSlot(rid);
    if (slot <= 0) return false;
    return UpdatePos(nid, slot);
}

bool SortPage(long long rid, int page)
{
    std::vector<DbItem> items;
    if (!LoadPage(rid, page, items)) return false;
    std::sort(items.begin(), items.end(), [](const DbItem& a, const DbItem& b) {
        const ItemDef* da = ItemByName(a.name.c_str());
        const ItemDef* db = ItemByName(b.name.c_str());
        const int ia = da ? da->id : 0;
        const int ib = db ? db->id : 0;
        if (ia != ib) return ia < ib;
        return a.pos < b.pos;
    });
    // 先挪到临时高格，避免目标格互相占用
    for (int i = 0; i < (int)items.size(); ++i)
        UpdatePos(items[i].nid, (900 + i) | kWarehouseFlag);
    for (int i = 0; i < (int)items.size(); ++i)
        UpdatePos(items[i].nid, ((page - 1) * kPageSize + i + 1) | kWarehouseFlag);
    return true;
}

std::string Increase(RoleInfo& role, std::string* toast)
{
    if (toast) toast->clear();
    const int n = BankSlotsOf(role);
    if (n >= 3) return "#Y你最多可以增加3页当铺栏";
    if (WorkshopStore::Silver(role) < 1000000)
        return "#Y你的金钱不足100W,无法增加新的当铺栏";
    if (!WorkshopStore::SpendSilver(role, 1000000))
        return "#Y你的金钱不足100W,无法增加新的当铺栏";
    role.data.Set("当铺栏", LuaValue::Num(n + 1));
    if (!SaveRoleData(role.DBNum("id"), role.data))
        return "#Y保存当铺栏失败。";
    return std::string();
}

} // namespace PawnStore
