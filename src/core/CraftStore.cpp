#include "core/CraftStore.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

#include "core/DatabaseInit.hpp"
#include "core/ItemStore.hpp"
#include "core/MoneySignal.hpp"
#include "SQLiteDB.h"
#include "utils.hpp"

namespace
{
LuaValue CloneValue(const LuaValue& v)
{
    switch (v.type)
    {
    case LuaValue::Type::Nil:    return LuaValue::Nil();
    case LuaValue::Type::Bool:   return LuaValue::Bool(v.b);
    case LuaValue::Type::Number: return v.isfloat ? LuaValue::Float(v.fval) : LuaValue::Num(v.num);
    case LuaValue::Type::String: return LuaValue::Str(v.str);
    case LuaValue::Type::Array:
    {
        LuaValue a = LuaValue::Arr();
        if (v.arr)
            for (const auto& e : *v.arr) a.arr->push_back(CloneValue(e));
        return a;
    }
    case LuaValue::Type::Table:
    {
        LuaValue t = LuaValue::Tab();
        if (v.tab)
            for (const auto& kv : *v.tab) (*t.tab)[kv.first] = CloneValue(kv.second);
        return t;
    }
    }
    return LuaValue::Nil();
}

// lua 作坊.lua:1667 宝石材料
const char* kGemNames[] = {
    "红宝石", "黄宝石", "蓝宝石", "绿宝石", "黑宝石", "太阳石",
    "月亮石", "智慧石", "符咒石", "光芒石", "神秘石"
};
// lua 作坊.lua:1886 炼妖石
const char* kDemonNames[] = {
    "灵犀角", "武帝袍", "云罗帐", "五溪散", "雪蟾蜍", "沧海珠",
    "蓝田玉", "烈焰砂", "霄汉鼎", "忆梦符", "辟邪珠"
};

std::mt19937& Rng()
{
    static std::mt19937 g(std::random_device{}());
    return g;
}

int RandInt(int lo, int hi)
{
    if (hi <= lo) return lo;
    std::uniform_int_distribution<int> d(lo, hi);
    return d(Rng());
}

double RandUnit()
{
    std::uniform_real_distribution<double> d(0.0, 1.0);
    return d(Rng());
}

// lua math.random(下限*10, 上限*10)/10
double RandTenth(int lo, int hi)
{
    return RandInt(lo * 10, hi * 10) / 10.0;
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

const LuaValue* DataField(const LuaValue& root, const char* key)
{
    if (const LuaValue* f = Field(root, key)) return f;
    const LuaValue* d = Field(root, "数据");
    if (d && d->type == LuaValue::Type::Table) return Field(*d, key);
    return nullptr;
}

bool HasField(const LuaValue& root, const char* key)
{
    return DataField(root, key) != nullptr;
}

long long NumOf(const LuaValue& root, const char* key, long long def = 0)
{
    const LuaValue* f = DataField(root, key);
    return (f && f->type == LuaValue::Type::Number) ? f->num : def;
}

double DoubleOf(const LuaValue& root, const char* key, double def = 0.0)
{
    const LuaValue* f = DataField(root, key);
    if (!f || f->type != LuaValue::Type::Number) return def;
    return f->isfloat ? f->fval : (double)f->num;
}

std::string StrOf(const LuaValue& root, const char* key)
{
    const LuaValue* f = DataField(root, key);
    return (f && f->type == LuaValue::Type::String) ? f->str : std::string();
}

bool BoolOf(const LuaValue& root, const char* key)
{
    const LuaValue* f = DataField(root, key);
    return f && f->type == LuaValue::Type::Bool && f->b;
}

void SetRoot(LuaValue& root, const char* key, LuaValue v)
{
    if (root.type != LuaValue::Type::Table || !root.tab)
        root = LuaValue::Tab();
    (*root.tab)[U(key)] = std::move(v);
}

void SetNum(LuaValue& root, const char* key, long long v)
{
    SetRoot(root, key, LuaValue::Num(v));
}

void SetFloat(LuaValue& root, const char* key, double v)
{
    // lua 里 /10 出来的是浮点，保持原样
    if (std::fabs(v - std::round(v)) < 1e-9)
        SetNum(root, key, (long long)std::round(v));
    else
        SetRoot(root, key, LuaValue::Float(v));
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
    // UPDATE 条件不满足时 SQLite 仍返回成功：必须看 Changes()，否则「银两不足」也会白送成品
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

bool TakeOne(const DbItem& it)
{
    if (it.count > 1) return ItemStore::UpdateCount(it.nid, it.count - 1);
    return ItemStore::Delete(it.nid);
}

bool IsGem(const std::string& name)
{
    for (const char* n : kGemNames)
        if (name == n) return true;
    return false;
}

bool IsDemon(const std::string& name)
{
    for (const char* n : kDemonNames)
        if (name == n) return true;
    return false;
}

int GemLevel(const DbItem& it)
{
    return (int)NumOf(it.data, "等级", 0);
}

std::string GemResist(const DbItem& it)
{
    return StrOf(it.data, "抗性");
}

bool GemHasCore(const DbItem& it)
{
    return GemLevel(it) > 0 && !GemResist(it).empty() && HasField(it.data, "数值");
}

int DemonParam(const DbItem& it)
{
    return (int)NumOf(it.data, "参数", 0);
}

bool IsDemonStone(const DbItem& it)
{
    return IsDemon(it.name) && DemonParam(it) > 0;
}

// lua 各宝石 初始化 的抗性范围
const char* GemResistPool(const std::string& name)
{
    static const char* red[] = { "抗中毒", "抗混乱", "抗封印", "抗昏睡" };
    static const char* yellow[] = { "命中率", "躲闪率", "致命几率", "抗致命几率" };
    static const char* blue[] = { "狂暴几率", "连击率", "连击次数", "抗中毒" };
    static const char* green[] = { "物理吸收", "附加气血", "抗火", "抗封印" };
    static const char* black[] = { "附加速度", "反震率", "反震程度" };
    static const char* sun[] = { "抗昏睡", "反击次数", "反击几率", "反震程度" };
    static const char* moon[] = { "抗雷", "抗水", "抗风", "抗混乱" };
    static const char* wisdom[] = { "连击次数", "附加魔法", "反击次数", "抗风" };
    static const char* charm[] = { "躲闪率", "连击率", "物理吸收", "反击率" };
    static const char* light[] = { "致命几率", "连击率", "抗水" };
    static const char* mystery[] = { "命中率", "狂暴几率", "抗火", "抗雷" };
    if (name == "红宝石") return red[0];
    if (name == "黄宝石") return yellow[0];
    if (name == "蓝宝石") return blue[0];
    if (name == "绿宝石") return green[0];
    if (name == "黑宝石") return black[0];
    if (name == "太阳石") return sun[0];
    if (name == "月亮石") return moon[0];
    if (name == "智慧石") return wisdom[0];
    if (name == "符咒石") return charm[0];
    if (name == "光芒石") return light[0];
    return mystery[0];
}

int GemPoolSize(const std::string& name)
{
    if (name == "黑宝石" || name == "光芒石") return 3;
    return 4;
}

std::string RandomResistForGem(const std::string& name)
{
    static const char* red[] = { "抗中毒", "抗混乱", "抗封印", "抗昏睡" };
    static const char* yellow[] = { "命中率", "躲闪率", "致命几率", "抗致命几率" };
    static const char* blue[] = { "狂暴几率", "连击率", "连击次数", "抗中毒" };
    static const char* green[] = { "物理吸收", "附加气血", "抗火", "抗封印" };
    static const char* black[] = { "附加速度", "反震率", "反震程度" };
    static const char* sun[] = { "抗昏睡", "反击次数", "反击几率", "反震程度" };
    static const char* moon[] = { "抗雷", "抗水", "抗风", "抗混乱" };
    static const char* wisdom[] = { "连击次数", "附加魔法", "反击次数", "抗风" };
    static const char* charm[] = { "躲闪率", "连击率", "物理吸收", "反击率" };
    static const char* light[] = { "致命几率", "连击率", "抗水" };
    static const char* mystery[] = { "命中率", "狂暴几率", "抗火", "抗雷" };
    const char** p = mystery;
    int n = 4;
    if (name == "红宝石") p = red;
    else if (name == "黄宝石") p = yellow;
    else if (name == "蓝宝石") p = blue;
    else if (name == "绿宝石") p = green;
    else if (name == "黑宝石") { p = black; n = 3; }
    else if (name == "太阳石") p = sun;
    else if (name == "月亮石") p = moon;
    else if (name == "智慧石") p = wisdom;
    else if (name == "符咒石") p = charm;
    else if (name == "光芒石") { p = light; n = 3; }
    return p[RandInt(0, n - 1)];
}

// lua 物品:初始化：价值 = random(等级*10, (等级+3)*10)；数值按抗性换算
double GemValueNumber(const std::string& resist, double value)
{
    if (resist == "反击次数" || resist == "连击次数")
    {
        int v = (int)std::floor(value / (resist == "连击次数" ? 30.0 : 16.0));
        return v < 1 ? 1 : v;
    }
    if (resist == "附加气血") return value * 100.0;
    if (resist == "附加速度") return std::floor(value * 0.19);
    return value / 10.0;
}

LuaValue MakeGemData(const std::string& name, int level, const std::string& resist)
{
    const int value = RandInt(level * 10, (level + 3) * 10);
    const std::string res = resist.empty() ? RandomResistForGem(name) : resist;
    LuaValue d = LuaValue::Tab();
    d.Set("名称", LuaValue::Str(name));
    d.Set("等级", LuaValue::Num(level));
    d.Set("抗性", LuaValue::Str(res));
    d.Set("价值", LuaValue::Num(value));
    SetFloat(d, "数值", GemValueNumber(res, (double)value));
    d.Set("是否装备", LuaValue::Bool(false));
    return d;
}

LuaValue MakeDemonData(const std::string& name, int param)
{
    LuaValue d = LuaValue::Tab();
    d.Set("名称", LuaValue::Str(name));
    d.Set("参数", LuaValue::Num(param));
    return d;
}

bool AddGeneratedItem(long long roleId, const std::string& name, const LuaValue& data,
                      std::string* err)
{
    const int slot = ItemStore::FindFreeBagSlot(roleId);
    if (slot <= 0)
    {
        if (err) *err = "#Y你的背包已满，无法放入产物。";
        return false;
    }
    const std::string e = ItemStore::AddItemAt(roleId, name, 1, slot, data);
    if (!e.empty())
    {
        if (err) *err = e;
        return false;
    }
    return true;
}

bool IsGemCategoryAllowed(const std::string& resist, const std::string& category)
{
    // lua 角色_取镶嵌部位
    if (resist == "抗中毒" || resist == "抗混乱" || resist == "抗封印" ||
        resist == "抗昏睡" || resist == "物理吸收" || resist == "抗火" ||
        resist == "抗水" || resist == "抗风" || resist == "抗雷" ||
        resist == "反震率" || resist == "反震程度" || resist == "反击率" ||
        resist == "反击次数" || resist == "附加魔法")
        return category == "衣服" || category == "帽子" || category == "项链";
    if (resist == "附加气血")
        return category == "衣服" || category == "帽子";
    if (resist == "命中率" || resist == "致命几率" || resist == "抗致命几率" ||
        resist == "狂暴几率" || resist == "连击率" || resist == "连击次数")
        return category == "武器" || category == "项链";
    if (resist == "躲闪率" || resist == "附加速度")
        return category == "鞋子" || category == "项链";
    return false;
}

std::string AllowedText(const std::string& resist)
{
    if (resist == "附加气血") return "衣服 帽子 ";
    if (resist == "躲闪率" || resist == "附加速度") return "鞋子 项链 ";
    if (resist == "命中率" || resist == "致命几率" || resist == "抗致命几率" ||
        resist == "狂暴几率" || resist == "连击率" || resist == "连击次数")
        return "武器 项链 ";
    return "衣服 帽子 项链 ";
}

long long DemonCost(int param)
{
    long long cost = (long long)param * param * 500;
    if (param == 9) cost = 100000;
    else if (param == 10) cost = 150000;
    else if (param == 11) cost = 200000;
    else if (param == 12) cost = 300000;
    else if (param >= 13) cost = 500000;
    return cost;
}

std::string CheckGemSynth(const std::vector<DbItem>& bag, const std::string& a, const std::string& b,
                          ForgeStore::Preview* out)
{
    const DbItem* x = FindInBag(bag, a);
    const DbItem* y = FindInBag(bag, b);
    if (!x || !y || x->count <= 0 || y->count <= 0)
        return "#Y请提供正确的宝石。";
    if (!IsGem(x->name) || !IsGem(y->name) || !GemHasCore(*x) || !GemHasCore(*y))
        return "#Y请提供正确的宝石。";
    if (GemLevel(*x) != GemLevel(*y))
        return "#Y两颗宝石的等级不同,无法合成。";
    out->ok = true;
    out->silver = (long long)GemLevel(*x) * GemLevel(*x) * 500;
    out->level = GemLevel(*x);
    out->material = x->name;
    out->resultName = x->name;
    return std::string();
}

std::string CheckDemonSynth(const std::vector<DbItem>& bag, const std::string& a, const std::string& b,
                            ForgeStore::Preview* out)
{
    const DbItem* x = FindInBag(bag, a);
    const DbItem* y = FindInBag(bag, b);
    if (!x || !y || x->count <= 0 || y->count <= 0)
        return "#Y请提供正确的炼妖石。";
    if (x->name == "盘古石" || y->name == "盘古石")
        return "#Y暂不支持盘古石合成。";
    if (!IsDemonStone(*x) || !IsDemonStone(*y))
        return "#Y请提供正确的炼妖石。";
    if (DemonParam(*x) != DemonParam(*y))
        return "#Y数值相同的炼妖石才可以合成。";
    out->ok = true;
    out->silver = DemonCost(DemonParam(*x));
    out->level = DemonParam(*x);
    out->material = x->name;
    out->resultName = x->name;
    return std::string();
}

std::string CheckInlay(const std::vector<DbItem>& bag, const std::string& a, const std::string& b,
                       ForgeStore::Preview* out)
{
    const DbItem* eq = FindInBag(bag, a);
    const DbItem* gem = FindInBag(bag, b);
    if (!eq || !gem || eq->count <= 0 || gem->count <= 0)
        return "#Y请提供正确的装备。";
    if (!BoolOf(eq->data, "是否装备"))
        return "#Y请提供正确的装备。";
    if (NumOf(eq->data, "级别", 0) > 10)
        return "#Y不支持10级以上装备镶嵌宝石。";
    if (HasField(eq->data, "炼化属性"))
        return "#Y炼化过的装备无法镶嵌宝石。";
    if (!IsGem(gem->name))
        return "#Y请提供正确的宝石。";
    if (!GemHasCore(*gem))
        return "#Y宝石属性异常。";
    const int used = (int)NumOf(eq->data, "打造次数", 0);
    if (used >= 3)
        return "#Y每件装备最多可镶嵌三颗宝石。";
    const std::string category = StrOf(eq->data, "装备类别");
    const std::string resist = GemResist(*gem);
    if (!IsGemCategoryAllowed(resist, category))
        return "#Y这个宝石直接以镶嵌在" + AllowedText(resist) + "装备上。";
    out->ok = true;
    out->silver = 20000;
    out->level = (int)NumOf(eq->data, "级别", 0);
    out->material = gem->name;
    out->resultName = eq->name;
    return std::string();
}

} // namespace

namespace CraftStore
{

ForgeStore::Preview Inspect(Kind kind, long long roleId,
                            const std::string& nidA, const std::string& nidB)
{
    ForgeStore::Preview pv;
    if (roleId <= 0 || nidA.empty() || nidB.empty())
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
    switch (kind)
    {
    case Kind::GEM_SYNTH:   pv.error = CheckGemSynth(bag, nidA, nidB, &pv); break;
    case Kind::DEMON_SYNTH: pv.error = CheckDemonSynth(bag, nidA, nidB, &pv); break;
    case Kind::GEM_INLAY:   pv.error = CheckInlay(bag, nidA, nidB, &pv); break;
    }
    return pv;
}

std::string Execute(Kind kind, RoleInfo& role, long long roleId,
                    const std::string& nidA, const std::string& nidB,
                    std::string* outName, long long* outSilver)
{
    if (roleId <= 0 || nidA.empty() || nidB.empty())
        return "#Y你提供的原料有问题，请重新执行一遍。";
    if (nidA == nidB)
        return "#Y你提供的原料有问题，请重新执行一遍。";

    std::vector<DbItem> bag;
    if (!ItemStore::LoadBag(roleId, bag))
        return "#Y读取背包失败。";

    ForgeStore::Preview pv;
    const std::string err = Inspect(kind, roleId, nidA, nidB).error;
    if (!err.empty()) return err;
    // Inspect 已经填过一次，这里重算以拿到 cost
    switch (kind)
    {
    case Kind::GEM_SYNTH:   CheckGemSynth(bag, nidA, nidB, &pv); break;
    case Kind::DEMON_SYNTH: CheckDemonSynth(bag, nidA, nidB, &pv); break;
    case Kind::GEM_INLAY:   CheckInlay(bag, nidA, nidB, &pv); break;
    }

    const long long silver = SilverOf(role);
    if (silver < pv.silver)
    {
        if (kind == Kind::GEM_INLAY) return "#Y你没有那么多银子。";
        return kind == Kind::GEM_SYNTH ? "#Y你没有那么多银子。" : "#Y你没有那么多银子。";
    }

    if (!SpendSilver(role, pv.silver))
        return "#Y你没有那么多银子。";

    const DbItem* x = FindInBag(bag, nidA);
    const DbItem* y = FindInBag(bag, nidB);
    if (!x || !y) return "#Y你提供的原料有问题，请重新执行一遍。";

    if (kind == Kind::GEM_SYNTH)
    {
        const int level = GemLevel(*x);
        const std::string resistX = GemResist(*x);
        const std::string resistY = GemResist(*y);
        const bool wash = (level == 12 && GemLevel(*y) == 12);
        const bool inherit = (resistX == resistY);
        std::string name;
        std::string resist;
        int newLevel = level + 1;
        if (wash)
        {
            name = kGemNames[RandInt(0, 10)];
            newLevel = level;
        }
        else if (inherit)
        {
            name = x->name;
            resist = resistX;
        }
        else
        {
            name = kGemNames[RandInt(0, 10)];
        }

        LuaValue data = MakeGemData(name, newLevel, resist);
        std::string addErr;
        if (!TakeOne(*x) || !TakeOne(*y)) return "#Y扣除原料失败。";
        if (!AddGeneratedItem(roleId, name, data, &addErr))
        {
            // 产物放不下：按 lua 添加物品失败口径，原料已扣，给明确提示
            return addErr;
        }
        if (outName) *outName = name;
        if (outSilver) *outSilver = silver - pv.silver;
        Log("[CRAFT] 宝石合成 %s(%d)+%s(%d) → %s(%d) 费用=%lld\n",
            x->name.c_str(), level, y->name.c_str(), GemLevel(*y), name.c_str(), newLevel, pv.silver);
        return std::string();
    }

    if (kind == Kind::DEMON_SYNTH)
    {
        const int param = DemonParam(*x);
        const bool wash = (param == 13 && DemonParam(*y) == 13);
        if (wash)
        {
            const std::string name = kDemonNames[RandInt(0, 10)];
            LuaValue data = MakeDemonData(name, param);
            if (!TakeOne(*x) || !TakeOne(*y)) return "#Y扣除原料失败。";
            std::string addErr;
            if (!AddGeneratedItem(roleId, name, data, &addErr)) return addErr;
            if (outName) *outName = name;
            if (outSilver) *outSilver = silver - pv.silver;
            Log("[CRAFT] 炼妖洗炼 %d阶 → %s\n", param, name.c_str());
            return std::string();
        }
        if (x->name == y->name)
        {
            // lua 继承：扣掉第二颗，第一颗参数 +1（封顶 13）
            int np = param + 1;
            if (np > 13) np = 13;
            LuaValue data = CloneValue(x->data);
            SetNum(data, "参数", np);
            if (!ItemStore::UpdateData(x->nid, data)) return "#Y保存炼妖石失败。";
            if (!TakeOne(*y)) return "#Y扣除原料失败。";
            if (outName) *outName = x->name;
            if (outSilver) *outSilver = silver - pv.silver;
            Log("[CRAFT] 炼妖继承 %s %d→%d\n", x->name.c_str(), param, np);
            return std::string();
        }
        int np = param + 1;
        if (np > 13) np = 13;
        const std::string name = kDemonNames[RandInt(0, 10)];
        LuaValue data = MakeDemonData(name, np);
        if (!TakeOne(*x) || !TakeOne(*y)) return "#Y扣除原料失败。";
        std::string addErr;
        if (!AddGeneratedItem(roleId, name, data, &addErr)) return addErr;
        if (outName) *outName = name;
        if (outSilver) *outSilver = silver - pv.silver;
        Log("[CRAFT] 炼妖合成 %s(%d)+%s(%d) → %s(%d)\n",
            x->name.c_str(), param, y->name.c_str(), DemonParam(*y), name.c_str(), np);
        return std::string();
    }

    // 宝石镶嵌
    {
        const DbItem* gem = FindInBag(bag, nidB);
        if (!gem) return "#Y请提供正确的宝石。";
        const std::string resist = GemResist(*gem);
        const double value = DoubleOf(gem->data, "数值", 0.0);
        LuaValue data = CloneValue(x->data);
        if (data.type != LuaValue::Type::Table) data = LuaValue::Tab();

        // 宝石属性 数组：已有同抗性则累加（lua gem_dict 合并）
        LuaValue attrs = LuaValue::Arr();
        bool merged = false;
        if (const LuaValue* old = DataField(data, "宝石属性"))
        {
            if (old->type == LuaValue::Type::Array && old->arr)
            {
                for (const auto& e : *old->arr)
                {
                    if (e.type != LuaValue::Type::Array || !e.arr || e.arr->size() < 2) continue;
                    const LuaValue& k = (*e.arr)[0];
                    const LuaValue& v = (*e.arr)[1];
                    if (k.type == LuaValue::Type::String && k.str == resist)
                    {
                        const double sum = (v.isfloat ? v.fval : (double)v.num) + value;
                        LuaValue row = LuaValue::Arr();
                        row.arr->push_back(LuaValue::Str(resist));
                        if (std::fabs(sum - std::round(sum)) < 1e-9)
                            row.arr->push_back(LuaValue::Num((long long)std::round(sum)));
                        else
                            row.arr->push_back(LuaValue::Float(sum));
                        attrs.arr->push_back(std::move(row));
                        merged = true;
                    }
                    else
                    {
                        attrs.arr->push_back(CloneValue(e));
                    }
                }
            }
        }
        if (!merged)
        {
            LuaValue row = LuaValue::Arr();
            row.arr->push_back(LuaValue::Str(resist));
            if (std::fabs(value - std::round(value)) < 1e-9)
                row.arr->push_back(LuaValue::Num((long long)std::round(value)));
            else
                row.arr->push_back(LuaValue::Float(value));
            attrs.arr->push_back(std::move(row));
        }
        data.Set("宝石属性", std::move(attrs));
        SetNum(data, "打造次数", NumOf(x->data, "打造次数", 0) + 1);

        if (!ItemStore::UpdateData(x->nid, data)) return "#Y保存装备失败。";
        if (!TakeOne(*gem)) return "#Y扣除原料失败。";
        if (outName) outName->clear();
        if (outSilver) *outSilver = silver - pv.silver;
        Log("[CRAFT] 镶嵌 %s ← %s(%s +%.2f) 次数=%d\n",
            x->name.c_str(), gem->name.c_str(), resist.c_str(), value, (int)NumOf(data, "打造次数", 0));
        return std::string();
    }
}

long long Silver(const RoleInfo& role)
{
    return SilverOf(role);
}

} // namespace CraftStore

