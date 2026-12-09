// ============================================================================
//  ItemStore.cpp -- 「物品」表 / 「账户.仙玉」读写
//  写法对照 lua 服务端 数据库\存档.lua：
//    · 物品行 = insert 一行后逐列 update（nid 主键）
//    · 数据列 = cmsgpack.pack(数据)，所以这里用 LuaValue::PackTo
// ============================================================================

#include "core/ItemStore.hpp"

#include "DatabaseInit.hpp"
#include "LuaValue.hpp"
#include "SQLiteDB.h"
#include "core/ItemLibrary.hpp"
#include "core/NeidanSkill.hpp"
#include "utils.hpp"

#include <algorithm>
#include <ctime>
#include <random>
#include <set>

namespace
{
std::string g_lastError;

// 单机首次建本地账户时给的启动仙玉（lua 服务端 账户.仙玉 默认 0，
// 单机没有人充值，给一笔启动额度才能试买；每次新建只会发生一次，之后完全按库里的值走）
const long long kLocalStartXianYu = 1000;

bool IsBagPos(int pos)
{
    return (pos & ItemStore::kEquipFlag) == 0 && (pos & 512) == 0 && (pos & 1024) == 0;
}

// 生成物品时的初始化字段（lua 物品:初始化 的口径）：
//   召唤兽内丹 —— 技能为空时 17 选 1，写进数据 blob，
//   否则提示里只有那句通用说明，没有「技能名：说明」「技能等级」两行。
void FillItemInitData(const std::string& name, LuaValue& data)
{
    if (name != "召唤兽内丹") return;
    if (data.type == LuaValue::Type::Table && data.Has(U("技能"))) return;   // 商店/剧情显式指定就不动
    if (data.type != LuaValue::Type::Table) data = LuaValue::Tab();
    data.Set(U("技能"), LuaValue::Str(NeidanSkill::Random()));
}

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

// 数据列 = cmsgpack.pack(数据) 的 blob → LuaValue
LuaValue UnpackOf(const SQLiteDB::Row& r, const char* k)
{
    auto it = r.find(U(k));
    if (it == r.end()) return LuaValue::Nil();
    const SQLiteDB::Blob blob = SQLiteDB::ToBlob(it->second);
    if (blob.empty()) return LuaValue::Nil();
    return LuaValue::Unpack(blob);
}
} // namespace

// lua 服务端 角色_包裹数量() = self.转生 + 1：
//   0转 1 页 24 格，1转 2 页 48 格，2转 3 页 72 格，3转 4 页 96 格。
int ItemStore::BagMaxSlotsForRole(long long rid)
{
    if (rid <= 0) return kMaxBagSlots;

    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str(), true)) return kMaxBagSlots;

    SQLiteDB::Params p;
    p.push_back(rid);
    SQLiteDB::Rows rows;
    long long reborn = 0;
    if (db.Query("SELECT 转生, 数据 FROM \"角色\" WHERE id = ?", p, rows) && !rows.empty())
    {
        reborn = ToIntOf(rows[0], "转生");
        // 转生也可能只写在 数据 blob（lua 角色.转生），两处取较大值
        LuaValue data = UnpackOf(rows[0], "数据");
        if (data.Has(U("转生")))
        {
            const long long dataReborn = data[U("转生")].AsNum();
            if (dataReborn > reborn) reborn = dataReborn;
        }
    }
    db.Close();

    if (reborn < 0) reborn = 0;
    if (reborn > 3) reborn = 3;
    return kMaxBagSlots * ((int)reborn + 1);
}std::string ItemStore::LastError()
{
    return g_lastError;
}

std::string ItemStore::NewNid()
{
    // lua: require('nanoid').generate → 21 位 URL-safe
    static const char kAlpha[] =
        "_-0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
    static std::mt19937 rng((unsigned)std::time(nullptr) ^ (unsigned)0xA5A5F00Du);
    std::uniform_int_distribution<int> d(0, (int)sizeof(kAlpha) - 2);
    std::string s;
    s.reserve(21);
    for (int i = 0; i < 21; ++i) s.push_back(kAlpha[d(rng)]);
    return s;
}

bool ItemStore::EnsureAccount(long long uid, long long* xianyu)
{
    if (uid <= 0) return false;

    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        g_lastError = db.LastError();
        return false;
    }

    SQLiteDB::Row row;
    bool found = false;
    SQLiteDB::Params p;
    p.push_back(uid);
    if (!db.QueryOne("SELECT id, 仙玉 FROM \"账户\" WHERE id = ?", p, row, found))
    {
        g_lastError = db.LastError();
        db.Close();
        return false;
    }

    if (!found)
    {
        // 建本地账户行（lua 注册账号 insert into 账户(时间) 的同构写法）
        SQLiteDB::Params ins;
        ins.push_back(uid);
        ins.push_back((long long)std::time(nullptr));
        ins.push_back(std::string("local"));
        ins.push_back((long long)kLocalStartXianYu);
        if (!db.Execute("INSERT INTO \"账户\"(id, 时间, 账号, 仙玉) VALUES(?,?,?,?)", ins))
        {
            g_lastError = db.LastError();
            db.Close();
            return false;
        }
        Log("[SHOP] 新建本地账户 id=%lld，初始仙玉=%lld（仅首次，之后按库值）\n", uid, kLocalStartXianYu);
        if (xianyu) *xianyu = kLocalStartXianYu;
        db.Close();
        return true;
    }

    if (xianyu) *xianyu = ToIntOf(row, "仙玉");
    db.Close();
    return true;
}

long long ItemStore::GetXianYu(long long uid)
{
    long long v = 0;
    if (!EnsureAccount(uid, &v)) return 0;
    return v;
}

bool ItemStore::SetXianYu(long long uid, long long value)
{
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        g_lastError = db.LastError();
        return false;
    }
    SQLiteDB::Params p;
    p.push_back(value);
    p.push_back(uid);
    bool ok = db.Execute("UPDATE \"账户\" SET 仙玉 = ? WHERE id = ?", p);
    if (!ok) g_lastError = db.LastError();
    db.Close();
    return ok;
}

bool ItemStore::SpendXianYu(long long uid, long long cost, long long* left)
{
    const long long now = GetXianYu(uid);
    if (cost < 0) return false;
    if (now < cost)
    {
        if (left) *left = now;
        return false;
    }
    const long long remain = now - cost;
    if (!SetXianYu(uid, remain))
    {
        if (left) *left = now;
        return false;
    }
    if (left) *left = remain;
    return true;
}

bool ItemStore::LoadBag(long long rid, std::vector<DbItem>& out)
{
    out.clear();
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str(), true))
    {
        g_lastError = db.LastError();
        return false;
    }
    SQLiteDB::Params p;
    p.push_back(rid);
    SQLiteDB::Rows rows;
    if (!db.Query("SELECT nid, 名称, 数量, 位置, 数据 FROM \"物品\" WHERE rid = ? ORDER BY 位置", p, rows))
    {
        g_lastError = db.LastError();
        db.Close();
        return false;
    }
    for (const auto& r : rows)
    {
        DbItem it;
        it.nid   = ToStrOf(r, "nid");
        it.name  = ToStrOf(r, "名称");
        it.count = ToIntOf(r, "数量");
        it.pos   = ToIntOf(r, "位置");
        it.data  = UnpackOf(r, "数据");
        if (!IsBagPos(it.pos)) continue;
        if (it.name.empty()) continue;
        out.push_back(std::move(it));
    }
    std::sort(out.begin(), out.end(), [](const DbItem& a, const DbItem& b) { return a.pos < b.pos; });
    db.Close();
    return true;
}

bool ItemStore::LoadEquips(long long rid, std::vector<DbItem>& out)
{
    out.clear();
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str(), true))
    {
        g_lastError = db.LastError();
        return false;
    }
    SQLiteDB::Params p;
    p.push_back(rid);
    SQLiteDB::Rows rows;
    if (!db.Query("SELECT nid, 名称, 数量, 位置, 数据 FROM \"物品\" WHERE rid = ? ORDER BY 位置", p, rows))
    {
        g_lastError = db.LastError();
        db.Close();
        return false;
    }
    for (const auto& r : rows)
    {
        DbItem it;
        it.nid   = ToStrOf(r, "nid");
        it.name  = ToStrOf(r, "名称");
        it.count = ToIntOf(r, "数量");
        it.pos   = ToIntOf(r, "位置");
        it.data  = UnpackOf(r, "数据");
        if ((it.pos & kEquipFlag) == 0) continue;
        if ((it.pos & 512) || (it.pos & 1024)) continue;
        if (it.name.empty()) continue;
        out.push_back(std::move(it));
    }
    db.Close();
    return true;
}

std::string ItemStore::AddNamed(long long rid, const std::string& name, int count)
{
    if (rid <= 0) return "角色未就绪";
    if (count <= 0) return "数量不合法";

    const ItemDef* def = ItemByName(name.c_str());
    int stack = (def && def->stack > 0) ? def->stack : 1;

    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        g_lastError = db.LastError();
        return "数据库打不开";
    }

    // 现有背包行（按 位置）
    SQLiteDB::Params p;
    p.push_back(rid);
    SQLiteDB::Rows rows;
    if (!db.Query("SELECT nid, 名称, 数量, 位置 FROM \"物品\" WHERE rid = ?", p, rows))
    {
        g_lastError = db.LastError();
        db.Close();
        return "读取背包失败";
    }

    std::set<int> used;
    std::vector<std::pair<std::string, int>> sameName;   // nid, count（同类可叠）
    for (const auto& r : rows)
    {
        const int pos = ToIntOf(r, "位置");
        if (IsBagPos(pos) && pos > 0) used.insert(pos);
        if (IsBagPos(pos) && ToStrOf(r, "名称") == name)
            sameName.push_back({ ToStrOf(r, "nid"), ToIntOf(r, "数量") });
    }

    // 叠加上限内先并到同类行（lua 服务端 物品_添加 也是先合并）
    int remain = count;
    bool changed = false;
    for (auto& s : sameName)
    {
        if (remain <= 0) break;
        if (s.second >= stack) continue;
        const int put = std::min(stack - s.second, remain);
        SQLiteDB::Params up;
        up.push_back((long long)(s.second + put));
        up.push_back(s.first);
        if (!db.Execute("UPDATE \"物品\" SET 数量 = ? WHERE nid = ?", up))
        {
            g_lastError = db.LastError();
            db.Close();
            return "写物品数量失败";
        }
        s.second += put;
        remain -= put;
        changed = true;
    }

    // lua 角色_包裹数量：0转1页，1转2页……3转4页
    const int maxSlots = BagMaxSlotsForRole(rid);
    int slot = 1;
    std::vector<std::pair<int, int>> newRows;   // slot, count
    while (remain > 0)
    {
        while (slot <= maxSlots && used.count(slot)) ++slot;
        if (slot > maxSlots)
        {
            db.Close();
            return "空间不足";
        }
        const int put = std::min(stack, remain);
        newRows.push_back({ slot, put });
        used.insert(slot);
        remain -= put;
        ++slot;
    }

    const long long now = (long long)std::time(nullptr);
    for (auto& nr : newRows)
    {
        const std::string nid = NewNid();

        // 数据 blob：只放 lua 那边认得的字段（叠加），名字在「名称」列
        LuaValue data = LuaValue::Tab();
        data.Set(U("名称"), LuaValue::Str(name));
        if (stack > 1) data.Set(U("叠加"), LuaValue::Num(stack));
        FillItemInitData(name, data);
        mp::Packer packer;
        data.PackTo(packer);

        SQLiteDB::Params ins;
        ins.push_back(nid);
        ins.push_back(rid);
        ins.push_back(name);
        ins.push_back((long long)nr.second);
        ins.push_back(now);
        ins.push_back((long long)0);
        ins.push_back((long long)nr.first);
        ins.push_back(SQLiteDB::Blob(packer.buf.begin(), packer.buf.end()));
        if (!db.Execute("INSERT INTO \"物品\"(nid, rid, 名称, 数量, 获得时间, 丢弃时间, 位置, 数据) "
                        "VALUES(?,?,?,?,?,?,?,?)", ins))
        {
            g_lastError = db.LastError();
            db.Close();
            return "写物品表失败";
        }
        Log("[ITEM] 入库 rid=%lld 名称=%s 数量=%d 位置=%d nid=%s\n",
            rid, name.c_str(), nr.second, nr.first, nid.c_str());
    }

    db.Close();
    if (changed) Log("[ITEM] 合并到已有同类行 rid=%lld 名称=%s（本次共 %d 个）\n",
                     rid, name.c_str(), count);
    return std::string();
}

std::string ItemStore::AddNamedAt(long long rid, const std::string& name, int count, int slot)
{
    if (rid <= 0) return "角色未就绪";
    if (count <= 0) return "数量不合法";
    if (slot < 1 || slot > BagMaxSlotsForRole(rid)) return "位置不合法";

    const ItemDef* def = ItemByName(name.c_str());
    const int stack = (def && def->stack > 0) ? def->stack : 1;

    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        g_lastError = db.LastError();
        return "数据库打不开";
    }

    // 目标位置必须空着（lua: self.物品[b] 必须为空）
    SQLiteDB::Params q;
    q.push_back(rid);
    SQLiteDB::Rows rows;
    if (!db.Query("SELECT 位置 FROM \"物品\" WHERE rid = ?", q, rows))
    {
        g_lastError = db.LastError();
        db.Close();
        return "读取背包失败";
    }
    for (const auto& r : rows)
    {
        if (ToIntOf(r, "位置") == slot)
        {
            db.Close();
            return "位置已被占用";
        }
    }

    const long long now = (long long)std::time(nullptr);
    const std::string nid = NewNid();

    LuaValue data = LuaValue::Tab();
    data.Set(U("名称"), LuaValue::Str(name));
    if (stack > 1) data.Set(U("叠加"), LuaValue::Num(stack));
    FillItemInitData(name, data);
    mp::Packer packer;
    data.PackTo(packer);

    SQLiteDB::Params ins;
    ins.push_back(nid);
    ins.push_back(rid);
    ins.push_back(name);
    ins.push_back((long long)count);
    ins.push_back(now);
    ins.push_back((long long)0);
    ins.push_back((long long)slot);
    ins.push_back(SQLiteDB::Blob(packer.buf.begin(), packer.buf.end()));
    if (!db.Execute("INSERT INTO \"物品\"(nid, rid, 名称, 数量, 获得时间, 丢弃时间, 位置, 数据) "
                    "VALUES(?,?,?,?,?,?,?,?)", ins))
    {
        g_lastError = db.LastError();
        db.Close();
        return "写物品表失败";
    }
    db.Close();
    Log("[ITEM] 拆分入库 rid=%lld 名称=%s 数量=%d 位置=%d nid=%s\n",
        rid, name.c_str(), count, slot, nid.c_str());
    return std::string();
}

std::string ItemStore::AddItemAt(long long rid, const std::string& name, int count, int slot, const LuaValue& data)
{
    if (rid <= 0) return "角色未就绪";
    if (count <= 0) return "数量不合法";
    if (slot < 1 || slot > BagMaxSlotsForRole(rid)) return "位置不合法";

    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        g_lastError = db.LastError();
        return "数据库打不开";
    }

    SQLiteDB::Params q;
    q.push_back(rid);
    SQLiteDB::Rows rows;
    if (!db.Query("SELECT 位置 FROM \"物品\" WHERE rid = ?", q, rows))
    {
        g_lastError = db.LastError();
        db.Close();
        return "读取背包失败";
    }
    for (const auto& r : rows)
        if (ToIntOf(r, "位置") == slot)
        {
            db.Close();
            return "位置已被占用";
        }

    mp::Packer packer;
    data.PackTo(packer);

    const long long now = (long long)std::time(nullptr);
    SQLiteDB::Params ins;
    ins.push_back(NewNid());
    ins.push_back(rid);
    ins.push_back(name);
    ins.push_back((long long)count);
    ins.push_back(now);
    ins.push_back((long long)0);
    ins.push_back((long long)slot);
    ins.push_back(SQLiteDB::Blob(packer.buf.begin(), packer.buf.end()));
    if (!db.Execute("INSERT INTO \"物品\"(nid, rid, 名称, 数量, 获得时间, 丢弃时间, 位置, 数据) "
                    "VALUES(?,?,?,?,?,?,?,?)", ins))
    {
        g_lastError = db.LastError();
        db.Close();
        return "写物品表失败";
    }
    db.Close();
    Log("[ITEM] 带数据入库 rid=%lld 名称=%s 数量=%d 位置=%d\n", rid, name.c_str(), count, slot);
    return std::string();
}

int ItemStore::FindFreeBagSlot(long long rid){
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str(), true)) return 0;
    SQLiteDB::Params p;
    p.push_back(rid);
    SQLiteDB::Rows rows;
    if (!db.Query("SELECT 位置 FROM \"物品\" WHERE rid = ?", p, rows))
    {
        db.Close();
        return 0;
    }
    std::set<int> used;
    for (const auto& r : rows)
    {
        const int pos = ToIntOf(r, "位置");
        if (IsBagPos(pos) && pos > 0) used.insert(pos);
    }
    db.Close();
    const int maxSlots = BagMaxSlotsForRole(rid);
    for (int s = 1; s <= maxSlots; ++s)
        if (!used.count(s)) return s;
    return 0;
}

bool ItemStore::UpdateCount(const std::string& nid, int count)
{
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        g_lastError = db.LastError();
        return false;
    }
    SQLiteDB::Params p;
    p.push_back((long long)count);
    p.push_back(nid);
    bool ok = db.Execute("UPDATE \"物品\" SET 数量 = ? WHERE nid = ?", p);
    if (!ok) g_lastError = db.LastError();
    db.Close();
    return ok;
}

bool ItemStore::UpdateData(const std::string& nid, const LuaValue& data)
{
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        g_lastError = db.LastError();
        return false;
    }
    mp::Packer packer;
    data.PackTo(packer);
    SQLiteDB::Params p;
    p.push_back(SQLiteDB::Blob(packer.buf.begin(), packer.buf.end()));
    p.push_back(nid);
    bool ok = db.Execute("UPDATE \"物品\" SET 数据 = ? WHERE nid = ?", p);
    if (!ok) g_lastError = db.LastError();
    db.Close();
    return ok;
}

bool ItemStore::UpdateName(const std::string& nid, const std::string& name)
{
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        g_lastError = db.LastError();
        return false;
    }
    SQLiteDB::Params p;
    p.push_back(name);
    p.push_back(nid);
    bool ok = db.Execute("UPDATE \"物品\" SET 名称 = ? WHERE nid = ?", p);
    if (!ok) g_lastError = db.LastError();
    db.Close();
    return ok;
}

bool ItemStore::UpdateNameAndData(const std::string& nid, const std::string& name,
                                  const LuaValue& data)
{
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        g_lastError = db.LastError();
        return false;
    }
    mp::Packer packer;
    data.PackTo(packer);
    SQLiteDB::Params p;
    p.push_back(name);
    p.push_back(SQLiteDB::Blob(packer.buf.begin(), packer.buf.end()));
    p.push_back(nid);
    bool ok = db.Execute("UPDATE \"物品\" SET 名称 = ?, 数据 = ? WHERE nid = ?", p);
    if (!ok) g_lastError = db.LastError();
    db.Close();
    return ok;
}

bool ItemStore::Delete(const std::string& nid)
{
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        g_lastError = db.LastError();
        return false;
    }
    SQLiteDB::Params p;
    p.push_back(nid);
    bool ok = db.Execute("DELETE FROM \"物品\" WHERE nid = ?", p);
    if (!ok) g_lastError = db.LastError();
    db.Close();
    return ok;
}

bool ItemStore::MoveToEquip(const std::string& nid, int part)
{
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        g_lastError = db.LastError();
        return false;
    }
    SQLiteDB::Params p;
    p.push_back((long long)(part | kEquipFlag));
    p.push_back(nid);
    bool ok = db.Execute("UPDATE \"物品\" SET 位置 = ? WHERE nid = ?", p);
    if (!ok) g_lastError = db.LastError();
    db.Close();
    return ok;
}

bool ItemStore::MoveToBag(const std::string& nid, int slot)
{
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        g_lastError = db.LastError();
        return false;
    }
    SQLiteDB::Params p;
    p.push_back((long long)slot);
    p.push_back(nid);
    bool ok = db.Execute("UPDATE \"物品\" SET 位置 = ? WHERE nid = ?", p);
    if (!ok) g_lastError = db.LastError();
    db.Close();
    return ok;
}

// lua 服务端 对象\角色\物品.lua:744 角色_物品整理：
// 取当前页，按 id 升序排序，再依次放回 1..N；空格自然被压掉。
bool ItemStore::SortBag(const std::vector<std::string>& nids, int startPos)
{
    if (nids.empty()) return true;

    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        g_lastError = db.LastError();
        return false;
    }

    db.Begin();
    bool ok = true;
    for (int i = 0; i < (int)nids.size(); ++i)
    {
        if (nids[i].empty()) continue;
        SQLiteDB::Params p;
        p.push_back((long long)(startPos + i));
        p.push_back(nids[i]);
        if (!db.Execute("UPDATE \"物品\" SET 位置 = ? WHERE nid = ?", p))
        {
            ok = false;
            g_lastError = db.LastError();
            break;
        }
    }

    if (!ok)
    {
        db.Rollback();
        db.Close();
        return false;
    }

    db.Commit();
    db.Close();
    return true;
}

bool ItemStore::SwapBagSlots(const std::string& nidA, int posA,
                             const std::string& nidB, int posB)
{
    if (nidA.empty() || nidB.empty() || nidA == nidB) return false;
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        g_lastError = db.LastError();
        return false;
    }
    db.Begin();
    bool ok = true;
    // ① A → B
    SQLiteDB::Params p1;
    p1.push_back((long long)posB);
    p1.push_back(nidA);
    ok = db.Execute("UPDATE \"物品\" SET 位置 = ? WHERE nid = ?", p1);
    // ② B → A
    if (ok)
    {
        SQLiteDB::Params p2;
        p2.push_back((long long)posA);
        p2.push_back(nidB);
        ok = db.Execute("UPDATE \"物品\" SET 位置 = ? WHERE nid = ?", p2);
    }
    if (!ok)
    {
        g_lastError = db.LastError();
        db.Rollback();
        db.Close();
        return false;
    }
    db.Commit();
    db.Close();
    return true;
}

// lua 服务端 对象\角色\物品.lua:角色_物品交换 + 对象\物品\物品.lua:检查合并/合并/合并2
//   返回口径与 lua 一致：1=合并（源整堆并进目标，源删除） 2=交换 3=合并2（补满目标，源留余量） 0=失败
int ItemStore::ExchangeBagSlots(const std::string& nidA, int posA,
                                const std::string& nidB, int posB)
{
    if (nidA.empty() || nidB.empty() || nidA == nidB) return 0;

    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        g_lastError = db.LastError();
        return 0;
    }

    // 读两行的 名称/数量/数据
    SQLiteDB::Params p;
    p.push_back(nidA);
    p.push_back(nidB);
    SQLiteDB::Rows rows;
    if (!db.Query("SELECT nid, 名称, 数量, 位置, 数据 FROM \"物品\" WHERE nid IN (?, ?)", p, rows))
    {
        g_lastError = db.LastError();
        db.Close();
        return 0;
    }
    DbItem A, B;
    bool hasA = false, hasB = false;
    for (const auto& r : rows)
    {
        DbItem it;
        it.nid   = ToStrOf(r, "nid");
        it.name  = ToStrOf(r, "名称");
        it.count = ToIntOf(r, "数量");
        it.pos   = ToIntOf(r, "位置");
        it.data  = UnpackOf(r, "数据");
        if (it.nid == nidA && !hasA) { A = std::move(it); hasA = true; }
        else if (it.nid == nidB && !hasB) { B = std::move(it); hasB = true; }
    }
    if (!hasA || !hasB)
    {
        db.Close();
        return 0;
    }

    // 物品:检查合并2(self=目标B, that=源A)：B 可叠加、同名、同等级、B 未满，
    // 且 参数/价值/禁止交易 与 A 一致（lua 里这两个字段缺省时视为相同）
    auto NumField = [](const LuaValue& v, const char* key) -> long long {
        return v.Has(key) ? v[key].AsNum() : 0;
    };
    auto StrField = [](const LuaValue& v, const char* key) -> std::string {
        return v.Has(key) ? v[key].AsStr() : std::string();
    };
    auto SameExtra = [&](const LuaValue& b, const LuaValue& a) {
        return NumField(b, "参数") == NumField(a, "参数") &&
               NumField(b, "价值") == NumField(a, "价值") &&
               NumField(b, "禁止交易") == NumField(a, "禁止交易") &&
               StrField(b, "参数") == StrField(a, "参数");
    };

    const ItemDef* defB = ItemByName(B.name.c_str());
    const int stackB = (defB && defB->stack > 0) ? defB->stack : 1;

    const bool canMerge2 = B.count > 0 && stackB > 1 && B.count < stackB &&
                           A.name == B.name &&
                           NumField(A.data, "等级") == NumField(B.data, "等级") &&
                           SameExtra(B.data, A.data);

    if (canMerge2)
    {
        db.Begin();
        if (A.count + B.count <= stackB)
        {
            // 物品:合并 → 目标整堆收下源，源删除（r=1）
            SQLiteDB::Params p1;
            p1.push_back((long long)(A.count + B.count));
            p1.push_back(B.nid);
            if (db.Execute("UPDATE \"物品\" SET 数量 = ? WHERE nid = ?", p1))
            {
                SQLiteDB::Params p2;
                p2.push_back(A.nid);
                if (db.Execute("DELETE FROM \"物品\" WHERE nid = ?", p2))
                {
                    db.Commit();
                    db.Close();
                    return 1;
                }
            }
        }
        else
        {
            // 物品:合并2 → 目标补到叠加上限，源留余量（r=3）
            const int moved = stackB - B.count;
            SQLiteDB::Params p1;
            p1.push_back((long long)stackB);
            p1.push_back(B.nid);
            bool ok = db.Execute("UPDATE \"物品\" SET 数量 = ? WHERE nid = ?", p1);
            if (ok)
            {
                SQLiteDB::Params p2;
                p2.push_back((long long)(A.count - moved));
                p2.push_back(A.nid);
                ok = db.Execute("UPDATE \"物品\" SET 数量 = ? WHERE nid = ?", p2);
            }
            if (ok)
            {
                db.Commit();
                db.Close();
                return 3;
            }
        }
        g_lastError = db.LastError();
        db.Rollback();
        db.Close();
        return 0;
    }

    // 不满足合并 → 交换两行位置（r=2）
    db.Begin();
    bool ok = true;
    SQLiteDB::Params q1;
    q1.push_back((long long)posB);
    q1.push_back(A.nid);
    ok = db.Execute("UPDATE \"物品\" SET 位置 = ? WHERE nid = ?", q1);
    if (ok)
    {
        SQLiteDB::Params q2;
        q2.push_back((long long)posA);
        q2.push_back(B.nid);
        ok = db.Execute("UPDATE \"物品\" SET 位置 = ? WHERE nid = ?", q2);
    }
    if (!ok)
    {
        g_lastError = db.LastError();
        db.Rollback();
        db.Close();
        return 0;
    }
    db.Commit();
    db.Close();
    return 2;
}

bool ItemStore::LoadItemData(const std::string& nid, LuaValue* out)
{
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str(), true))
    {
        g_lastError = db.LastError();
        return false;
    }
    SQLiteDB::Params p;
    p.push_back(nid);
    SQLiteDB::Rows rows;
    if (!db.Query("SELECT 数据 FROM \"物品\" WHERE nid = ?", p, rows) || rows.empty())
    {
        g_lastError = db.LastError();
        db.Close();
        return false;
    }
    if (out) *out = UnpackOf(rows[0], "数据");
    db.Close();
    return true;
}

std::string ItemStore::AddEquipAt(long long rid, const std::string& name, int part, const LuaValue& data)
{
    if (rid <= 0) return "角色未就绪";
    if (part < 1 || part > kMaxEquipSlots) return "部位不合法";

    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        g_lastError = db.LastError();
        return "数据库打不开";
    }

    // 同一部位只能有一件（lua 里 装备[部位] 是单值）
    SQLiteDB::Params q;
    q.push_back(rid);
    SQLiteDB::Rows rows;
    if (!db.Query("SELECT 位置 FROM \"物品\" WHERE rid = ?", q, rows))
    {
        g_lastError = db.LastError();
        db.Close();
        return "读取装备栏失败";
    }
    for (const auto& r : rows)
        if (ToIntOf(r, "位置") == (part | kEquipFlag))
        {
            db.Close();
            return "部位已被占用";
        }

    mp::Packer packer;
    data.PackTo(packer);

    const long long now = (long long)std::time(nullptr);
    SQLiteDB::Params ins;
    ins.push_back(NewNid());
    ins.push_back(rid);
    ins.push_back(name);
    ins.push_back((long long)1);
    ins.push_back(now);
    ins.push_back((long long)0);
    ins.push_back((long long)(part | kEquipFlag));
    ins.push_back(SQLiteDB::Blob(packer.buf.begin(), packer.buf.end()));
    if (!db.Execute("INSERT INTO \"物品\"(nid, rid, 名称, 数量, 获得时间, 丢弃时间, 位置, 数据) "
                    "VALUES(?,?,?,?,?,?,?,?)", ins))
    {
        g_lastError = db.LastError();
        db.Close();
        return "写物品表失败";
    }
    db.Close();
    Log("[EQUIP] 送装入库 rid=%lld 部位=%d %s\n", rid, part, name.c_str());
    return std::string();
}

bool ItemStore::LoadEquipAt(long long rid, int part, DbItem* out)
{
    if (rid <= 0 || part < 1 || part > kMaxEquipSlots) return false;
    std::vector<DbItem> all;
    if (!LoadEquips(rid, all)) return false;
    for (DbItem& it : all)
        if ((it.pos & ~kEquipFlag) == part)
        {
            if (out) *out = std::move(it);
            return true;
        }
    return false;
}

bool ItemStore::EquipSwap(const std::string& bagNid, int bagSlot, int part)
{
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        g_lastError = db.LastError();
        return false;
    }
    db.Begin();

    // ① 原来这个部位的装备 → 背包这一格（lua: self.物品[i] = self.装备[部位]）
    SQLiteDB::Params q;
    q.push_back((long long)(part | kEquipFlag));
    SQLiteDB::Rows rows;
    const bool oldOk = db.Query("SELECT nid FROM \"物品\" WHERE 位置 = ?", q, rows);
    bool ok = oldOk;
    if (ok && !rows.empty())
    {
        const std::string oldNid = ToStrOf(rows[0], "nid");
        SQLiteDB::Params p1;
        p1.push_back((long long)bagSlot);
        p1.push_back(oldNid);
        ok = db.Execute("UPDATE \"物品\" SET 位置 = ? WHERE nid = ?", p1);
    }

    // ② 背包这件 → 部位|256（lua: 自我.装备[部位] = item）
    if (ok)
    {
        SQLiteDB::Params p2;
        p2.push_back((long long)(part | kEquipFlag));
        p2.push_back(bagNid);
        ok = db.Execute("UPDATE \"物品\" SET 位置 = ? WHERE nid = ?", p2);
    }

    if (!ok)
    {
        g_lastError = db.LastError();
        db.Rollback();
        db.Close();
        return false;
    }
    db.Commit();
    db.Close();
    return true;
}
