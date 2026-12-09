#include "core/ForgeStore.hpp"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "core/DatabaseInit.hpp"
#include "core/EquipCatalog.hpp"
#include "core/ItemStore.hpp"
#include "core/MoneySignal.hpp"
#include "core/RoleGrowth.hpp"
#include "SQLiteDB.h"
#include "utils.hpp"

namespace
{
#include "ForgeWeaponTable.inc"

// lua _普通打造材料[1..9]
const char* kForgeMaterials[10] = {
    "", "乌金", "金刚石", "寒铁", "百炼精铁", "龙之鳞",
    "千年寒铁", "天外飞石", "盘古精铁", "补天神石"
};

LuaValue* Field(LuaValue& v, const char* key)
{
    if (v.type != LuaValue::Type::Table || !v.tab) return nullptr;
    auto it = v.tab->find(U(key));
    return it == v.tab->end() ? nullptr : &it->second;
}

const LuaValue* Field(const LuaValue& v, const char* key)
{
    if (v.type != LuaValue::Type::Table || !v.tab) return nullptr;
    auto it = v.tab->find(U(key));
    return it == v.tab->end() ? nullptr : &it->second;
}

long long NumOf(const LuaValue& v, const char* key, long long def = 0)
{
    const LuaValue* f = Field(v, key);
    return (f && f->type == LuaValue::Type::Number) ? f->num : def;
}

bool BoolOf(const LuaValue& v, const char* key)
{
    const LuaValue* f = Field(v, key);
    return f && f->type == LuaValue::Type::Bool && f->b;
}

std::string StrOf(const LuaValue& v, const char* key)
{
    const LuaValue* f = Field(v, key);
    return (f && f->type == LuaValue::Type::String) ? f->str : std::string();
}

bool HasRefined(const LuaValue& root)
{
    // lua list[1].数据.炼化属性（本项目装备字段在根上，兼容两种摆放）
    if (Field(root, "炼化属性")) return true;
    const LuaValue* d = Field(root, "数据");
    return d && d->type == LuaValue::Type::Table && Field(*d, "炼化属性") != nullptr;
}

const char* WeaponTypeOf(const std::string& name)
{
    for (int i = 0; i < kForgeWeaponRowCount; ++i)
        if (name == kForgeWeaponRows[i].name) return kForgeWeaponRows[i].type;
    return nullptr;
}

const char* WeaponNameOfType(const char* type, int level)
{
    if (!type || !*type) return nullptr;
    for (int i = 0; i < kForgeWeaponRowCount; ++i)
        if (level == kForgeWeaponRows[i].level && std::string(type) == kForgeWeaponRows[i].type)
            return kForgeWeaponRows[i].name;
    return nullptr;
}

struct EquipView
{
    bool        isEquip = false;
    bool        accessory = false;
    std::string category;
    std::string name;
    int         level = 0;
    int         sex = 0;
};

EquipView ParseEquip(const LuaValue& root)
{
    EquipView e;
    e.isEquip   = BoolOf(root, "是否装备");
    e.accessory = BoolOf(root, "配饰") || BoolOf(root, "仙器") || BoolOf(root, "神兵");
    e.category  = StrOf(root, "装备类别");
    e.name      = StrOf(root, "名称");
    e.level     = (int)NumOf(root, "级别", 0);
    e.sex       = (int)NumOf(root, "性别", 0);
    return e;
}

long long SilverOf(const RoleInfo& role)
{
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str(), true)) return role.DBNum("银子");
    SQLiteDB::Params p;
    p.push_back(role.DBNum("id"));
    SQLiteDB::Rows rows;
    if (!db.Query("SELECT 银子 FROM \"角色\" WHERE id = ?", p, rows)) { db.Close(); return role.DBNum("银子"); }
    long long v = role.DBNum("银子");
    if (!rows.empty())
    {
        auto it = rows[0].find(U("银子"));
        if (it != rows[0].end()) v = SQLiteDB::ToInt(it->second);
    }
    db.Close();
    return v;
}

bool SpendSilver(RoleInfo& role, long long cost)
{
    if (cost <= 0) return true;
    const long long id = role.DBNum("id");
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str())) return false;
    SQLiteDB::Params p;
    p.push_back(cost);
    p.push_back(id);
    p.push_back(cost);
    const bool ok = db.Execute("UPDATE \"角色\" SET 银子 = 银子 - ? WHERE id = ? AND 银子 >= ?", p);
    // 同 CraftStore：UPDATE 未命中（银子不够）SQLite 也算执行成功，必须查 Changes()
    if (!ok || db.Changes() <= 0) { db.Close(); return false; }
    MoneySignal::Touch();
    SQLiteDB::Params q;
    q.push_back(id);
    SQLiteDB::Rows rows;
    if (db.Query("SELECT 银子 FROM \"角色\" WHERE id = ?", q, rows) && !rows.empty())
    {
        auto it = rows[0].find(U("银子"));
        if (it != rows[0].end() && role.HasData())
            role.data.Set("银子", LuaValue::Num(SQLiteDB::ToInt(it->second)));
    }
    db.Close();
    return true;
}

const DbItem* FindInBag(const std::vector<DbItem>& bag, const std::string& nid)
{
    for (const auto& it : bag)
        if (it.nid == nid) return &it;
    return nullptr;
}

// 校验两件原料（不扣任何东西）
std::string CheckPair(const std::vector<DbItem>& bag, const std::string& equipNid,
                      const std::string& matNid, ForgeStore::Preview* out)
{
    ForgeStore::Preview pv;
    const DbItem* eq = FindInBag(bag, equipNid);
    const DbItem* mat = FindInBag(bag, matNid);
    if (!eq || !mat)
        return "#Y你提供的原料有问题，请重新执行一遍。";
    if (eq->count <= 0 || mat->count <= 0)
        return "#Y你提供的原料有问题，请重新执行一遍。";

    const EquipView e = ParseEquip(eq->data);
    if (!e.isEquip)
        return "#Y你提供的原料有问题，请重新执行一遍。";
    if (e.level > 9)
        return "#Y你提供的原料有问题，请重新执行一遍。";
    if (e.level < 1 || !kForgeMaterials[e.level][0])
        return "#Y你提供的原料有问题，请重新执行一遍。";
    if (mat->name != kForgeMaterials[e.level])
        return "#Y你提供的原料有问题，请重新执行一遍。";

    const int newLevel = e.level + 1;
    const EquipInfo* info = nullptr;
    if (e.category == "武器")
    {
        if (const char* type = WeaponTypeOf(e.name))
            if (const char* nm = WeaponNameOfType(type, newLevel))
                info = EquipCatalog::ByName(nm);
        if (!info) info = EquipCatalog::Find("武器", newLevel, e.sex);
    }
    else
        info = EquipCatalog::Find(e.category.c_str(), newLevel, e.sex);
    if (!info)
        return "#Y你提供的原料有问题，请重新执行一遍。";

    pv.ok = true;
    pv.silver = 5000LL * e.level;
    pv.level = e.level;
    pv.material = kForgeMaterials[e.level];
    pv.resultName = info->name;
    if (out) *out = pv;
    return std::string();
}

} // namespace

namespace ForgeStore
{

Preview Inspect(long long roleId, const std::string& equipNid, const std::string& matNid)
{
    Preview pv;
    if (roleId <= 0 || equipNid.empty() || matNid.empty())
    {
        pv.error = "#Y你提供的原料有问题，请重新执行一遍。";
        return pv;
    }
    std::vector<DbItem> bag;
    if (!ItemStore::LoadBag(roleId, bag))
    {
        pv.error = "#Y读取背包失败。";
        return pv;
    }
    pv.error = CheckPair(bag, equipNid, matNid, &pv);
    return pv;
}

std::string Execute(RoleInfo& role, long long roleId, const std::string& equipNid,
                    const std::string& matNid, std::string* outName, long long* outSilver)
{
    if (roleId <= 0 || equipNid.empty() || matNid.empty())
        return "#Y你提供的原料有问题，请重新执行一遍。";
    if (equipNid == matNid)
        return "#Y你提供的原料有问题，请重新执行一遍。";

    std::vector<DbItem> bag;
    if (!ItemStore::LoadBag(roleId, bag))
        return "#Y读取背包失败。";

    Preview pv;
    const std::string err = CheckPair(bag, equipNid, matNid, &pv);
    if (!err.empty()) return err;

    const DbItem* eq = FindInBag(bag, equipNid);
    const DbItem* mat = FindInBag(bag, matNid);
    if (!eq || !mat) return "#Y你提供的原料有问题，请重新执行一遍。";
    if (HasRefined(eq->data))
        return "#Y炼化过的装备不可生产。";     // lua 这句在矿石校验之后、扣银之前

    const long long silver = SilverOf(role);
    if (silver < pv.silver)
        return "#Y你没有那么多银子。";

    if (!SpendSilver(role, pv.silver))
        return "#Y你没有那么多银子。";

    // 扣装备本体 + 矿石各 1（lua list[1]:减少(1) / list[2]:减少(1)）
    auto TakeOne = [](const DbItem& it) -> bool {
        if (it.count > 1) return ItemStore::UpdateCount(it.nid, it.count - 1);
        return ItemStore::Delete(it.nid);
    };
    if (!TakeOne(*eq) || !TakeOne(*mat))
        return "#Y扣除原料失败。";

    // 生成下一级装备（口径同 lua 生成装备，字段用项目 EquipCatalog::BuildData）
    const EquipView e = ParseEquip(eq->data);
    LuaValue data = LuaValue::Tab();
    if (const EquipInfo* info = EquipCatalog::ByName(pv.resultName))
        data = EquipCatalog::BuildData(*info);
    data.Set("名称", LuaValue::Str(pv.resultName));
    data.Set("级别", LuaValue::Num(pv.level + 1));
    if (e.category == "武器")
        if (const char* type = WeaponTypeOf(e.name))
            data.Set("装备类型", LuaValue::Str(type));

    const int slot = (eq->pos > 0 && (eq->pos & (ItemStore::kEquipFlag |
                      512 | 1024)) == 0) ? eq->pos : ItemStore::FindFreeBagSlot(roleId);
    const std::string addErr = ItemStore::AddItemAt(roleId, pv.resultName, 1,
                                                   slot > 0 ? slot : 0, data);
    if (!addErr.empty())
    {
        // 兜底：空位没了就按普通入库（不丢产物）
        const std::string err2 = ItemStore::AddNamed(roleId, pv.resultName, 1);
        if (!err2.empty())
        {
            Log("[FORGE] 产物入库失败 slot=%d：%s / %s\n", slot, addErr.c_str(), err2.c_str());
            return "#Y保存装备失败。";
        }
    }

    if (outName) *outName = pv.resultName;
    if (outSilver) *outSilver = silver - pv.silver;
    Log("[FORGE] 打造 装备=%s 级别=%d 材料=%s 费用=%lld → %s\n",
        e.name.c_str(), e.level, mat->name.c_str(), pv.silver, pv.resultName.c_str());
    return std::string();
}

long long Silver(const RoleInfo& role)
{
    return SilverOf(role);
}

} // namespace ForgeStore

