#include <vector>
#include "core/GameData.hpp"   // 运行时数据表（.inc 已改为从 data/tables/*.dat 装配）

#include "core/WorkshopStore.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <random>
#include <set>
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

struct WAttrDef
{
    const char* name;
    double      lo;
    double      hi;
};

#include "WorkshopTables.inc"

bool IsIntegerAttr(const std::string& name)
{
    static const std::set<std::string> kInt = {
        "根骨", "灵性", "敏捷", "力量", "附加攻击", "附加速度", "附加气血",
        "附加魔法", "基础攻击", "每回合HP", "每回合MP", "速度", "防御值",
        "连击次数", "反击次数", "抗毒伤害", "尘埃落定", "化血成碧",
        "上善若水", "灵犀一点", "明珠有泪", "美人迟暮", "防御"
    };
    return kInt.count(name) != 0;
}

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

LuaValue Clone(const LuaValue& v)
{
    if (v.type == LuaValue::Type::Array)
    {
        LuaValue out = LuaValue::Arr();
        if (v.arr)
            for (const auto& item : *v.arr) out.arr->push_back(Clone(item));
        return out;
    }
    if (v.type == LuaValue::Type::Table)
    {
        LuaValue out = LuaValue::Tab();
        if (v.tab)
            for (const auto& [k, item] : *v.tab) out.tab->emplace(k, Clone(item));
        return out;
    }
    if (v.type == LuaValue::Type::String) return LuaValue::Str(v.str);
    if (v.type == LuaValue::Type::Number)
        return v.isfloat ? LuaValue::Float(v.fval) : LuaValue::Num(v.num);
    if (v.type == LuaValue::Type::Bool) return LuaValue::Bool(v.b);
    return LuaValue::Nil();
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

bool HasNested(const LuaValue& root, const char* key)
{
    const LuaValue* d = Field(root, "数据");
    return d && d->type == LuaValue::Type::Table && Field(*d, key) != nullptr;
}

long long NestedNum(const LuaValue& root, const char* key)
{
    const LuaValue* d = Field(root, "数据");
    if (!d || d->type != LuaValue::Type::Table) return 0;
    return NumOf(*d, key, 0);
}

int RandInt(int lo, int hi)
{
    if (hi < lo) std::swap(lo, hi);
    static std::mt19937 rng{ std::random_device{}() };
    std::uniform_int_distribution<int> dist(lo, hi);
    return dist(rng);
}

double RandRange(double lo, double hi, bool integer)
{
    if (hi < lo) std::swap(lo, hi);
    if (integer)
        return (double)RandInt((int)std::floor(lo), (int)std::floor(hi));
    // lua: math.random(下限 * 10, 上限 * 10) / 10
    return (double)RandInt((int)std::floor(lo * 10), (int)std::floor(hi * 10)) / 10.0;
}

struct Rolled
{
    std::string name;
    double      value = 0;
    bool        integer = false;
};

int RepeatCount(int a)
{
    // lua 取重复条数：四档概率，从后往前判定，返回 1..5
    static const int kChance[3][4] = {
        { 1500, 3000, 6000, 12000 },
        { 1000, 2000, 4000, 8000 },
        { 600, 1200, 2400, 4800 },
    };
    const int idx = std::max(0, std::min(2, a - 1));
    int triggered = -1;
    for (int i = 3; i >= 0; --i)
        if (RandInt(1, kChance[idx][i]) <= 1) triggered = i;
    return triggered < 0 ? 1 : triggered + 2;
}

std::vector<Rolled> RollAttrs(const WAttrDef* pool, int poolCount, int n, int repeatA,
                              bool enchant)
{
    std::vector<WAttrDef> table(pool, pool + poolCount);
    std::vector<WAttrDef> picks;

    int repeat = RepeatCount(repeatA);
    if (repeat > n) repeat = n;
    if (repeat > 1)
    {
        const int idx = RandInt(0, (int)table.size() - 1);
        for (int i = 0; i < repeat; ++i)
            picks.push_back(table[idx]);
        n -= repeat;
        table.erase(table.begin() + idx);
    }
    for (int i = 0; i < n && !table.empty(); ++i)
    {
        int idx = RandInt(0, (int)table.size() - 1);
        picks.push_back(table[idx]);
        table.erase(table.begin() + idx);
    }

    std::vector<Rolled> merged;
    std::map<std::string, size_t> at;
    for (const auto& p : picks)
    {
        const bool integer = IsIntegerAttr(p.name);
        double value;
        if (enchant && integer)
            value = (double)RandInt((int)std::floor(p.lo), (int)std::floor(p.hi));
        else if (!enchant && integer)
            value = (double)RandInt((int)std::floor(p.lo), (int)std::floor(p.hi));
        else
            value = RandRange(p.lo, p.hi, false);

        auto it = at.find(p.name);
        if (it == at.end())
        {
            at[p.name] = merged.size();
            merged.push_back(Rolled{ p.name, value, integer });
        }
        else
        {
            merged[it->second].value += value;
            // 浮点属性一旦出现小数，仍按浮点存
            if (!integer) merged[it->second].integer = false;
        }
    }
    std::sort(merged.begin(), merged.end(), [](const Rolled& a, const Rolled& b)
    {
        return a.name < b.name;
    });
    return merged;
}

const WAttrDef* PoolFor(const std::string& category, int* count)
{
    if (category == "武器") { *count = (int)kRefineWeapon.size(); return kRefineWeapon.data(); }
    if (category == "项链") { *count = (int)kRefineNecklace.size(); return kRefineNecklace.data(); }
    if (category == "帽子") { *count = (int)kRefineHat.size(); return kRefineHat.data(); }
    if (category == "衣服") { *count = (int)kRefineCloth.size(); return kRefineCloth.data(); }
    if (category == "鞋子") { *count = (int)kRefineShoes.size(); return kRefineShoes.data(); }
    *count = 0;
    return nullptr;
}

std::string CategoryOfShop(int index)
{
    static const char* kCat[5] = { "帽子", "武器", "衣服", "鞋子", "项链" };
    return (index >= 0 && index < 5) ? kCat[index] : std::string();
}

std::string MaterialForLevel(const std::string& kind, int level)
{
    if (kind == "打造")
    {
        // _打造材料[level + 1]：10→千年寒铁、11→天外飞石...15→无量琉璃
        if (level <= 10) return "千年寒铁";
        if (level == 11) return "天外飞石";
        if (level == 12) return "盘古精铁";
        if (level == 13) return "补天神石";
        if (level == 14) return "六魂之玉";
        return "无量琉璃";
    }
    // _重铸材料[level]：9~14 补天神石、15 六魂之玉、16 无量琉璃
    if (level >= 15) return level == 15 ? "六魂之玉" : "无量琉璃";
    return "补天神石";
}

bool HasRefined(const LuaValue& root)
{
    return HasNested(root, "炼化属性");
}

bool HasEnchant(const LuaValue& root)
{
    return HasNested(root, "炼器属性");
}

bool ParseEquipInfo(const LuaValue& root, std::string* category, int* level,
               bool* isEquip, bool* isAccessory)
{
    if (root.type != LuaValue::Type::Table) return false;
    *isEquip = BoolOf(root, "是否装备");
    *isAccessory = BoolOf(root, "配饰") || BoolOf(root, "仙器") || BoolOf(root, "神兵");
    *category = StrOf(root, "装备类别");
    *level = (int)NumOf(root, "级别", 0);
    return *isEquip;
}

bool HasItemName(const std::vector<WorkshopStore::SubmitItem>& items, const std::string& name)
{
    for (const auto& it : items)
        if (it.name == name) return true;
    return false;
}

bool IsRecipe(const std::string& action, const std::vector<WorkshopStore::SubmitItem>& items)
{
    if (action == "炼化")
        return items.size() == 6 && items[1].name == "内丹精华" &&
               items[2].name == "血玲珑" && items[3].name == "九彩云龙珠" &&
               items[4].name == "九彩云龙珠" && items[5].name == "九彩云龙珠";
    if (action == "打造" || action == "重铸")
    {
        if (items.size() != 3) return false;
        std::string cat; int level = 0; bool eq = false, acc = false;
        if (!ParseEquipInfo(items[0].data, &cat, &level, &eq, &acc) || acc) return false;
        const std::string mat = MaterialForLevel(action, level);
        if (items[1].name != mat) return false;
        return items[2].name == (action == "打造" ? "血玲珑" : "内丹精华");
    }
    if (action == "开光")
        return items.size() >= 2 && HasItemName(items, "九玄仙玉");
    if (action == "炼器")
        return items.size() >= 2 && HasItemName(items, "落魂砂");
    return false;
}

std::string DetectAction(const std::vector<WorkshopStore::SubmitItem>& items, bool enchantTab)
{
    std::vector<std::string> order = enchantTab
        ? std::vector<std::string>{ "开光", "炼器" }
        : std::vector<std::string>{ "炼化", "打造", "重铸" };
    for (const auto& a : order)
        if (IsRecipe(a, items)) return a;
    return std::string();
}

long long RecipeSilver(const std::string& action, int level)
{
    if (action == "炼化") return 50000;
    if (action == "打造") return level > 10 ? (long long)std::pow(2, level - 10) * 50000 : 50000;
    if (action == "重铸") return 1000000;
    if (action == "开光") return 100000;
    if (action == "炼器") return 100000;
    return 0;
}

bool WorkshopReqOk(int level, long long shopLevel)
{
    // _作坊打造限制[level]：lua 里 `zf.段位 < zf.段位` 是自比较恒 false，
    // 实际只有等级门槛；这里照实际行为只判等级。
    static const int kReq[16] = { 0, 5, 10, 15, 20, 25, 30, 35, 40, 45, 50, 55, 60, 65, 70, 70 };
    const int idx = std::max(0, std::min(15, level));
    return shopLevel >= kReq[idx];
}

std::string ToastText(const std::string& s)
{
    return s;
}

bool SetBagCount(long long rid, const std::map<std::string, int>& consume)
{
    std::vector<DbItem> bag;
    if (!ItemStore::LoadBag(rid, bag)) return false;
    for (const auto& [nid, need] : consume)
    {
        const DbItem* item = nullptr;
        for (const auto& it : bag)
            if (it.nid == nid) { item = &it; break; }
        if (!item || item->count < need) return false;
        if (item->count == need)
        {
            if (!ItemStore::Delete(nid)) return false;
        }
        else if (!ItemStore::UpdateCount(nid, item->count - need))
            return false;
    }
    return true;
}

} // namespace

namespace WorkshopStore
{

SubmitItem::SubmitItem(const SubmitItem& other)
    : nid(other.nid), name(other.name), count(other.count), data(Clone(other.data))
{
}

SubmitItem& SubmitItem::operator=(const SubmitItem& other)
{
    if (this != &other)
    {
        nid = other.nid;
        name = other.name;
        count = other.count;
        data = Clone(other.data);
    }
    return *this;
}

std::string CategoryOf(int index)
{
    return CategoryOfShop(index);
}

bool Load(RoleInfo& role, std::vector<Entry>& out, bool createDefault)
{
    out.clear();
    const LuaValue* ws = nullptr;
    if (role.HasData())
        ws = Field(role.data, "作坊");
    if (ws && ws->type == LuaValue::Type::Array && ws->arr && !ws->arr->empty())
    {
        for (const auto& v : *ws->arr)
        {
            Entry e;
            e.name = StrOf(v, "名称");
            e.proficiency = NumOf(v, "熟练度", 0);
            e.rank = NumOf(v, "段位", 0);
            e.level = NumOf(v, "等级", 0);
            e.achievement = NumOf(v, "成就", 0);
            out.push_back(e);
        }
        return true;
    }
    if (!createDefault) return false;

    static const char* kNames[6] = { "步摇坊", "湛卢坊", "七巧坊", "生莲坊", "同心坊", "炼器坊" };
    LuaValue arr = LuaValue::Arr();
    for (int i = 0; i < 6; ++i)
    {
        Entry e; e.name = kNames[i];
        LuaValue t = LuaValue::Tab();
        t.Set("名称", LuaValue::Str(e.name));
        t.Set("熟练度", LuaValue::Num(0));
        t.Set("段位", LuaValue::Num(0));
        t.Set("等级", LuaValue::Num(0));
        t.Set("成就", LuaValue::Num(0));
        arr.arr->push_back(std::move(t));
        out.push_back(e);
    }
    if (role.HasData())
    {
        role.data.Set("作坊", std::move(arr));
        // lua 加载存档同时补 体力/体力上限
        if (!role.DataHas("体力"))
            role.data.Set("体力", LuaValue::Num(90));
        if (!role.DataHas("体力上限"))
            role.data.Set("体力上限", LuaValue::Num(90));
        RoleSaveData(role, nullptr);
    }
    return true;
}

bool Save(RoleInfo& role, const std::vector<Entry>& entries)
{
    if (!role.HasData()) return false;
    LuaValue arr = LuaValue::Arr();
    for (const auto& e : entries)
    {
        LuaValue t = LuaValue::Tab();
        t.Set("名称", LuaValue::Str(e.name));
        t.Set("熟练度", LuaValue::Num(e.proficiency));
        t.Set("段位", LuaValue::Num(e.rank));
        t.Set("等级", LuaValue::Num(e.level));
        t.Set("成就", LuaValue::Num(e.achievement));
        arr.arr->push_back(std::move(t));
    }
    role.data.Set("作坊", std::move(arr));
    std::string err;
    if (!RoleSaveData(role, &err))
    {
        Log("[WORKSHOP] 作坊落库失败: %s\n", err.c_str());
        return false;
    }
    return true;
}

long long Silver(const RoleInfo& role)
{
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str(), true)) return role.DBNum("银子");
    SQLiteDB::Params p;
    const long long id = role.DBNum("id");
    p.push_back(id);
    SQLiteDB::Rows rows;
    if (!db.Query("SELECT 银子 FROM \"角色\" WHERE id = ?", p, rows))
    {
        db.Close();
        return role.DBNum("银子");
    }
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
    bool ok = db.Execute("UPDATE \"角色\" SET 银子 = 银子 - ? WHERE id = ? AND 银子 >= ?", p);
    // UPDATE 没命中（银子不够）时 SQLite 也返回成功，必须查 Changes() 才算真扣到
    if (!ok || db.Changes() <= 0)
    {
        db.Close();
        return false;
    }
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

long long Stamina(const RoleInfo& role)
{
    return role.DataNumDefault("体力", 90);
}

bool SaveStamina(RoleInfo& role)
{
    return RoleSaveData(role, nullptr);
}

bool SpendStamina(RoleInfo& role, int cost)
{
    if (cost <= 0) return true;
    const long long cur = Stamina(role);
    if (cur < cost) return false;
    role.data.Set("体力", LuaValue::Num(cur - cost));
    return true;
}

Result Preview(const RoleInfo& role, int workshopIndex, const std::vector<SubmitItem>& items,
               bool enchantTab, bool /*retain*/)
{
    (void)role;
    (void)workshopIndex;
    Result r;
    r.action = DetectAction(items, enchantTab);
    if (r.action.empty()) return r;
    r.valid = true;
    r.stamina = 10;
    if (r.action == "炼化")
    {
        r.silver = 50000;
        for (const auto& it : items) r.value += NumOf(it.data, "价值", 0);
    }
    else if (r.action == "打造")
    {
        std::string cat; int level = 0; bool eq = false, acc = false;
        ParseEquipInfo(items[0].data, &cat, &level, &eq, &acc);
        r.silver = RecipeSilver(r.action, level);
    }
    else if (r.action == "重铸")
        r.silver = 1000000;
    else if (r.action == "开光")
        r.silver = 100000;
    else if (r.action == "炼器")
    {
        r.silver = HasItemName(items, "神功笔录") ? 500000 : 100000;
        for (const auto& it : items)
            r.value += NumOf(it.data, "价值", 0) * 3;
    }
    return r;
}

bool LoadBagItem(const RoleInfo& role, const std::string& nid, DbItem* out, int* remainCount)
{
    std::vector<DbItem> bag;
    if (!ItemStore::LoadBag(role.DBNum("id"), bag)) return false;
    for (const auto& it : bag)
        if (it.nid == nid)
        {
        if (out)
        {
            out->nid = it.nid;
            out->name = it.name;
            out->count = it.count;
            out->pos = it.pos;
            out->data = Clone(it.data);
        }
            if (remainCount) *remainCount = it.count;
            return true;
        }
    return false;
}

std::string Execute(RoleInfo& role, int workshopIndex, const std::vector<SubmitItem>& items,
                    bool enchantTab, bool retain, Result* out, std::string* successText)
{
    Result rr;
    rr.action = DetectAction(items, enchantTab);
    rr.stamina = 10;
    if (rr.action.empty())
        return "#Y你提供的原料有问题，请重新执行一遍。";

    std::vector<Entry> shops;
    if (!Load(role, shops, true) || workshopIndex < 0 || workshopIndex >= (int)shops.size())
        return "#Y你还没有加入这个作坊。";
    Entry shop = shops[workshopIndex];

    std::vector<DbItem> bag;
    if (!ItemStore::LoadBag(role.DBNum("id"), bag))
        return "#Y读取背包失败。";
    std::map<std::string, int> need;
    // lua 中装备是「被加工对象」，只更新装备数据，不扣装备本身；
    // 打造/重铸则按 lua 删旧装备 + 生成新装备，需要把装备本体也扣掉。
    for (size_t i = 1; i < items.size(); ++i)
        need[items[i].nid]++;
    if (rr.action == "打造" || rr.action == "重铸")
        need[items[0].nid] = 1;
    if (rr.action == "炼器")
    {
        // lua 角色_装备炼器：list[2]:减少(3)，同一份落魂砂一次扣 3 个
        for (size_t i = 1; i < items.size(); ++i)
            if (items[i].name == "落魂砂") need[items[i].nid] = std::max(need[items[i].nid], 3);
    }
    for (const auto& [nid, n] : need)
    {
        const DbItem* found = nullptr;
        for (const auto& it : bag) if (it.nid == nid) { found = &it; break; }
        if (!found || found->count < n) return "#Y你提供的原材料不足，请检查原材料。";
    }

    // 装备取数据库里的最新数据，避免界面缓存过期
    LuaValue equip = LuaValue::Tab();
    int equipPos = 0;
    for (const auto& it : bag)
        if (it.nid == items[0].nid) { equip = Clone(it.data); equipPos = it.pos; break; }

    std::string category;
    int level = 0;
    bool isEquip = false, isAccessory = false;
    if (!ParseEquipInfo(equip, &category, &level, &isEquip, &isAccessory) || !isEquip)
        return "#Y你提供的原料有问题，请重新执行一遍！";

    if (rr.action == "炼化")
    {
        if (level > 16) return "#Y只有高级装备才可以炼化属性。";
        if (isAccessory) return "#Y只有装备才可以炼化属性。";
        const std::string want = CategoryOfShop(workshopIndex);
        if (want.empty() || category != want)
            return "#Y因为此装备不能在这个作坊炼化，炼化失败。";
        if (!WorkshopReqOk(level, shop.level))
            return "#Y因为你的生产作坊等级不足以炼化此装备，炼化失败。";
        rr.silver = retain && HasRefined(equip) ? 200000 : 50000;
    }
    else if (rr.action == "打造")
    {
        if (level < 10 || level > 15) return "#Y只有高级装备才可以在作坊打造";
        if (HasRefined(equip)) return "#Y炼化过的装备不可生产。";
        const std::string want = CategoryOfShop(workshopIndex);
        if (want.empty() || category != want)
            return "#Y因为此装备不能在这个作坊生产，生产失败。";
        if (!WorkshopReqOk(level + 1, shop.level))
            return "#Y因为你的生产作坊等级不足以生产此装备，生产失败。";
        rr.silver = RecipeSilver(rr.action, level);
    }
    else if (rr.action == "重铸")
    {
        if (level < 9 || level > 16) return "#Y只有高级装备才可以在作坊重铸";
        if (HasRefined(equip)) return "#Y炼化过的装备无法重铸";
        const std::string want = CategoryOfShop(workshopIndex);
        if (want.empty() || category != want)
            return "#Y因为此装备不能在这个作坊生产，生产锻造。";
        if (!WorkshopReqOk(level, shop.level))
            return "#Y因为你的生产作坊等级不足以生产此装备，生产锻造。";
        rr.silver = 1000000;
    }
    else if (rr.action == "开光")
    {
        if (level < 11 || category != "武器" || isAccessory)
            return "#Y只有武器才可以炼化属性。";
        const long long open = NestedNum(equip, "开光");
        if (open > 4) return "#Y一件武器只能开光五次。";
        rr.silver = 100000;
    }
    else if (rr.action == "炼器")
    {
        if (level < 11 || category != "武器" || isAccessory)
            return "#Y只有武器才可以炼化属性。";
        if (!HasNested(equip, "开光")) return "#Y开光过后的武器才可以进行炼器！";
        if (HasItemName(items, "神功笔录")) rr.silver = 500000;
        else rr.silver = 100000;
    }

    const long long silver = Silver(role);
    if (silver < rr.silver) return "#Y你的银两不足。";
    if (Stamina(role) < rr.stamina) return "#Y体力不足。";

    rr.valid = true;
    rr.value = 0;
    for (const auto& it : items) rr.value += NumOf(it.data, "价值", 0);

    if (!SpendSilver(role, rr.silver)) return "#Y扣除银子失败。";
    if (!SpendStamina(role, rr.stamina)) return "#Y体力不足。";

    // 扣材料（同一 nid 多次提交合并扣减）；打造/重铸要在生成新装备后再扣旧装备
    if (rr.action != "打造" && rr.action != "重铸")
    {
        if (!SetBagCount(role.DBNum("id"), need))
            return "#Y扣除原料失败。";
    }

    std::string toast;
    if (rr.action == "炼化")
    {
        int count = 0;
        const WAttrDef* pool = PoolFor(category, &count);
        if (!pool || count <= 0) return "#Y该装备没有炼化属性库。";
        int a = rr.value >= 495 ? 3 : (rr.value >= 450 ? 2 : 1);
        int n = RandInt(1, 5);
        auto attrs = RollAttrs(pool, count, n, a, false);

        LuaValue nested = LuaValue::Tab();
        if (equip.Has("数据"))
        {
            const LuaValue* d = Field(equip, "数据");
            if (d && d->type == LuaValue::Type::Table) nested = Clone(*d);
        }
        LuaValue arr = LuaValue::Arr();
        for (const auto& at : attrs)
        {
            LuaValue pair = LuaValue::Arr();
            pair.arr->push_back(LuaValue::Str(at.name));
            pair.arr->push_back(at.integer ? LuaValue::Num((long long)at.value)
                                           : LuaValue::Float(at.value));
            arr.arr->push_back(std::move(pair));
        }
        nested.Set("炼化属性", std::move(arr));
        equip.Set("数据", std::move(nested));
        if (!ItemStore::UpdateData(items[0].nid, equip)) return "#Y保存装备炼化属性失败。";
        shop.proficiency += 15;
        shops[workshopIndex].proficiency = shop.proficiency;
        toast = "#Y炼化成功！";
    }
    else if (rr.action == "打造" || rr.action == "重铸")
    {
        // lua 角色_高级装备打造 / 重铸：扣掉旧装备和材料，物品_添加 生成新装备
        const int newLevel = rr.action == "打造" ? level + 1 : level;
        const int sex = (int)NumOf(equip, "性别", 0);
        const std::string oldName = StrOf(equip, "名称");
        const EquipInfo* info = nullptr;
        if (rr.action == "重铸")
            info = EquipCatalog::ByName(oldName);
        if (!info)
            info = EquipCatalog::Find(category.c_str(), newLevel, sex);
        std::string newName = info ? info->name : oldName;
        LuaValue newEquip = info ? EquipCatalog::BuildData(*info) : Clone(equip);
        newEquip.Set("名称", LuaValue::Str(newName));
        newEquip.Set("级别", LuaValue::Num(newLevel));
        // 打造/重铸产物是干净装备：不带旧装备的炼化/炼器/开光数据
        newEquip.Set("数据", LuaValue::Tab());

        if (!SetBagCount(role.DBNum("id"), need)) return "#Y扣除原料失败。";
        const std::string err = ItemStore::AddItemAt(role.DBNum("id"), newName, 1,
                                                    equipPos, newEquip);
        if (!err.empty()) return "#Y保存装备失败。";
        toast = rr.action == "打造"
            ? ("#Y你获得了#R" + newName)
            : ("#R" + newName + "#Y的属性发生了些许变化");
    }
    else if (rr.action == "开光")
    {
        LuaValue nested = LuaValue::Tab();
        if (equip.Has("数据"))
        {
            const LuaValue* d = Field(equip, "数据");
            if (d && d->type == LuaValue::Type::Table) nested = Clone(*d);
        }
        long long open = 0;
        const LuaValue* o = Field(nested, "开光");
        if (o && o->type == LuaValue::Type::Number) open = o->num;
        static const int kRate[5] = { 50, 25, 12, 7, 3 };
        const int idx = (int)std::max<long long>(0, std::min<long long>(4, open));
        if (RandInt(1, 100) < kRate[idx])
        {
            nested.Set("开光", LuaValue::Num(open + 1));
            equip.Set("数据", std::move(nested));
            if (!ItemStore::UpdateData(items[0].nid, equip)) return "#Y保存开光次数失败。";
            toast = "#Y恭喜你，开光成功了！";
        }
        else
            toast = "#Y很遗憾，开光失败了";
    }
    else if (rr.action == "炼器")
    {
        LuaValue nested = LuaValue::Tab();
        if (equip.Has("数据"))
        {
            const LuaValue* d = Field(equip, "数据");
            if (d && d->type == LuaValue::Type::Table) nested = Clone(*d);
        }
        long long open = 0;
        const LuaValue* o = Field(nested, "开光");
        if (o && o->type == LuaValue::Type::Number) open = o->num;
        if (open < 1) return "#Y开光过后的武器才可以进行炼器！";
        int n = RandInt(1, (int)open);
        long long value = 0;
        for (const auto& it : items) value += NumOf(it.data, "价值", 0) * 3;
        int a = value >= 450 ? 3 : (value >= 375 ? 2 : 1);
        auto attrs = RollAttrs(kEnchantAttrs.data(), (int)kEnchantAttrs.size(),
                               n, a, true);
        LuaValue arr = LuaValue::Arr();
        for (const auto& at : attrs)
        {
            LuaValue pair = LuaValue::Arr();
            pair.arr->push_back(LuaValue::Str(at.name));
            pair.arr->push_back(at.integer ? LuaValue::Num((long long)at.value)
                                           : LuaValue::Float(at.value));
            arr.arr->push_back(std::move(pair));
        }
        nested.Set("炼器属性", std::move(arr));
        equip.Set("数据", std::move(nested));
        if (!ItemStore::UpdateData(items[0].nid, equip)) return "#Y保存炼器属性失败。";
        toast = "#Y炼器成功！";
    }

    if (!Save(role, shops)) return "#Y保存作坊数据失败。";
    if (!SaveStamina(role)) return "#Y保存体力失败。";
    if (out) *out = rr;
    if (successText) *successText = toast;
    Log("[WORKSHOP] %s 作坊=%s 装备=%s level=%d 费用=%lld 体力=%d\n",
        rr.action.c_str(), shop.name.c_str(), items.empty() ? "" : items[0].name.c_str(),
        level, rr.silver, rr.stamina);
    return std::string();
}

// ============================================================================
//  作坊总管三项提升（lua 作坊.lua:2502-2573）
//  lua 判定顺序严格：先资源，后上限。
// ============================================================================
std::string RaiseProficiency(RoleInfo& role, std::vector<Entry>& entries, int index, int times,
                             std::string* successText, int* added)
{
    const long long staminaNeed = (long long)times * 20;
    const long long silverNeed  = (long long)times * 100000;
    if (Stamina(role) < staminaNeed) return "#Y你的体力不足！";
    if (Silver(role) < silverNeed)   return "#Y你的银两不足！";
    if (index < 0 || index >= (int)entries.size()) return "#Y没有这个作坊！";
    Entry& r = entries[index];
    if (r.proficiency >= 100000) return "#Y熟练度达到上限！";

    int gain = 0;
    for (int i = 0; i < times; ++i) gain += RandInt(15, 25);
    r.proficiency += gain;
    if (r.proficiency > 100000) r.proficiency = 100000;
    if (!SpendSilver(role, silverNeed)) return "#Y你的银两不足！";
    if (!SpendStamina(role, (int)staminaNeed)) return "#Y你的体力不足！";
    SaveStamina(role);
    if (!Save(role, entries)) return "#Y保存作坊数据失败。";

    if (added) *added = gain;
    if (successText)
        *successText = "#Y" + r.name + "获得" + std::to_string(gain) + "点熟练度";
    return std::string();
}

std::string RaiseLevel(RoleInfo& role, std::vector<Entry>& entries, int index,
                       std::string* successText)
{
    if (index < 0 || index >= (int)entries.size()) return "#Y没有这个作坊！";
    Entry& r = entries[index];
    const long long profNeed   = (r.level + 1) * 2;
    const long long silverNeed = (r.level + 1) * 250;
    if (r.proficiency < profNeed) return "#Y你的熟练度不足！";
    if (Silver(role) < silverNeed) return "#Y你的银两不足！";
    if (r.level >= 126) return "#Y等级度达到上限！";

    r.level += 1;
    if (!SpendSilver(role, silverNeed)) return "#Y你的银两不足！";
    r.proficiency -= profNeed;
    if (!Save(role, entries)) return "#Y保存作坊数据失败。";
    if (successText) *successText = "#Y" + r.name + "提升至" + std::to_string(r.level) + "级";
    return std::string();
}

std::string RaiseRank(RoleInfo& role, std::vector<Entry>& entries, int index,
                      std::string* successText)
{
    static const long long kNeed[8] = { 8, 24, 40, 56, 72, 88, 104, 999 };
    if (index < 0 || index >= (int)entries.size()) return "#Y没有这个作坊！";
    Entry& r = entries[index];
    int slot = (int)r.rank + 1;
    if (slot < 1) slot = 1;
    if (slot > 8) slot = 8;
    const long long levelNeed  = kNeed[slot - 1];
    const long long silverNeed = levelNeed * 250000;
    if (r.level < levelNeed) return "#Y你的等级不够！";
    if (Silver(role) < silverNeed) return "#Y你的银两不足！";
    if (r.rank >= 7) return "#Y等级度达到上限！";

    r.rank += 1;
    if (!SpendSilver(role, silverNeed)) return "#Y你的银两不足！";
    if (!Save(role, entries)) return "#Y保存作坊数据失败。";
    if (successText) *successText = "#Y" + r.name + "提升至" + std::to_string(r.rank) + "段";
    return std::string();
}

} // namespace WorkshopStore
