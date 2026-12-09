#include "core/DivineStore.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

#include "core/DatabaseInit.hpp"
#include "core/DivineStore.hpp"
#include "core/EquipCatalog.hpp"
#include "core/ItemLibrary.hpp"
#include "core/ItemStore.hpp"
#include "core/WorkshopStore.hpp"

namespace
{
#include "DivineTable.inc"

const char* kUpMaterial[7] = {
    "", "千年寒铁", "天外飞石", "盘古精铁", "补天神石", "六魂之玉", "无量琉璃"
};

const long long kImmortalUpCost[6] = { 0, 1500000, 2800000, 6000000, 12000000, 24000000 };
const long long kQiCost[6] = { 0, 800000, 2000000, 4800000, 8000000, 9600000 };
const int kQiMax[6] = { 0, 8, 8, 6, 5, 3 };
const int kImmortalLevelReq[7][2] = {
    { 0, 0 },   // 占位
    { 10, 0 },  // 1 阶  等级需求 {0,10}
    { 30, 0 },  // 2 阶
    { 50, 0 },  // 3 阶
    { 80, 0 },  // 4 阶
    { 60, 1 },  // 5 阶  {1,60}
    { 70, 1 }   // 6 阶  {1,70}
};

std::mt19937& Rng()
{
    static std::mt19937 g(std::random_device{}());
    return g;
}

int RandInt(int lo, int hi)
{
    if (hi < lo) std::swap(lo, hi);
    std::uniform_int_distribution<int> d(lo, hi);
    return d(Rng());
}

double RandDouble01()
{
    std::uniform_real_distribution<double> d(0.0, 1.0);
    return d(Rng());
}

LuaValue NumLike(double v)
{
    if (std::fabs(v - std::round(v)) < 1e-9)
        return LuaValue::Num((long long)std::llround(v));
    return LuaValue::Float(v);
}

// LuaValue 是 move-only，写回装备前必须深拷贝一份，不能直接赋值
LuaValue CloneValue(const LuaValue& src)
{
    switch (src.type)
    {
    case LuaValue::Type::Nil:    return LuaValue::Nil();
    case LuaValue::Type::Bool:   return LuaValue::Bool(src.b);
    case LuaValue::Type::Number: return src.isfloat ? LuaValue::Float(src.fval) : LuaValue::Num(src.num);
    case LuaValue::Type::String: return LuaValue::Str(src.str);
    case LuaValue::Type::Array:
    {
        LuaValue a = LuaValue::Arr();
        for (const auto& v : *src.arr) a.Add(CloneValue(v));
        return a;
    }
    case LuaValue::Type::Table:
    {
        LuaValue t = LuaValue::Tab();
        for (const auto& kv : *src.tab) t.Set(kv.first, CloneValue(kv.second));
        return t;
    }
    }
    return LuaValue::Nil();
}

const LuaValue* Field(const LuaValue& v, const char* key)
{
    if (v.type != LuaValue::Type::Table || !v.tab) return nullptr;
    auto it = v.tab->find(U(key));
    return it == v.tab->end() ? nullptr : &it->second;
}

LuaValue* Field(LuaValue& v, const char* key)
{
    if (v.type != LuaValue::Type::Table || !v.tab) return nullptr;
    auto it = v.tab->find(U(key));
    return it == v.tab->end() ? nullptr : &it->second;
}

bool Has(const LuaValue& v, const char* key)
{
    return Field(v, key) != nullptr;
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

double NumValue(const LuaValue& v)
{
    if (v.type != LuaValue::Type::Number) return 0.0;
    return v.isfloat ? v.fval : (double)v.num;
}

std::string BaseName(const std::string& n)
{
    const size_t p = n.find('#');
    return p == std::string::npos ? n : n.substr(0, p);
}

const EquipMetaDef* MetaFor(const std::string& name)
{
    const std::string base = BaseName(name);
    for (int i = 0; i < kEquipMetaCount; ++i)
        if (base == kEquipMetas[i].name) return &kEquipMetas[i];
    return nullptr;
}

bool InIntegerSet(const std::string& key)
{
    for (int i = 0; i < kIntegerAttrNameCount; ++i)
        if (key == kIntegerAttrNames[i]) return true;
    return false;
}

std::vector<DivineStore::AttrPair> ReadAttrs(const LuaValue& field)
{
    std::vector<DivineStore::AttrPair> out;
    if (field.type != LuaValue::Type::Array || !field.arr) return out;
    for (const auto& one : *field.arr)
    {
        if (one.type != LuaValue::Type::Array || !one.arr || one.arr->size() < 2) continue;
        const LuaValue& k = one.arr->at(0);
        const LuaValue& v = one.arr->at(1);
        if (k.type != LuaValue::Type::String || v.type != LuaValue::Type::Number) continue;
        DivineStore::AttrPair p;
        p.name = k.str;
        p.value = NumValue(v);
        out.push_back(std::move(p));
    }
    return out;
}

LuaValue AttrArray(const std::vector<DivineStore::AttrPair>& attrs)
{
    LuaValue a = LuaValue::Arr();
    for (const auto& p : attrs)
    {
        LuaValue one = LuaValue::Arr();
        one.Add(LuaValue::Str(U(p.name.c_str())));
        one.Add(NumLike(p.value));
        a.Add(std::move(one));
    }
    return a;
}

const char* kFixedAttrs[4] = { "物理吸收", "附加速度", "防御", "忽视防御几率" };

bool IsFixedAttr(const std::string& key, const std::string& category)
{
    for (const char* f : kFixedAttrs)
        if (key == f) return true;
    return category != "武器" && key == "命中率";
}

bool HasBaseAttr(const LuaValue& data, const char* key)
{
    const LuaValue* f = Field(data, "基本属性");
    if (!f || f->type != LuaValue::Type::Array || !f->arr) return false;
    for (const auto& one : *f->arr)
    {
        if (one.type != LuaValue::Type::Array || !one.arr || one.arr->empty()) continue;
        if (one.arr->at(0).type == LuaValue::Type::String && one.arr->at(0).str == key)
            return true;
    }
    return false;
}

const DivineSmeltGroup* FindDivineGroup(const std::string& key)
{
    for (int i = 0; i < kDivineSmeltGroupCount; ++i)
        if (key == kDivineSmeltGroups[i].key) return &kDivineSmeltGroups[i];
    return nullptr;
}

const ImmortalRollGroup* FindRollGroup(const std::string& key)
{
    for (int i = 0; i < kImmortalRollGroupCount; ++i)
        if (key == kImmortalRollGroups[i].category) return &kImmortalRollGroups[i];
    return nullptr;
}

const DivineSmeltEntry* DivineEntries(const DivineSmeltGroup& g, int* count)
{
    if (count) *count = g.entryCount;
    return &kDivineSmeltEntries[g.entryFirst];
}

std::vector<DivineStore::AttrPair> DivineEntryAttrs(int entryIndex)
{
    std::vector<DivineStore::AttrPair> out;
    const DivineSmeltEntry& e = kDivineSmeltEntries[entryIndex];
    for (int i = 0; i < e.count; ++i)
    {
        DivineStore::AttrPair p;
        p.name = kDivineSmeltAttrs[e.first + i].name;
        p.value = kDivineSmeltAttrs[e.first + i].value;
        out.push_back(std::move(p));
    }
    return out;
}

double RollValue(const ImmortalRollDef& r)
{
    if (InIntegerSet(r.name))
        return (double)RandInt((int)std::floor(r.lo), (int)std::floor(r.hi));
    return RandInt((int)std::floor(r.lo * 10.0), (int)std::floor(r.hi * 10.0)) / 10.0;
}

std::vector<DivineStore::AttrPair> RollImmortalAttrs(const std::string& category, int want, bool* ok)
{
    if (ok) *ok = false;
    const ImmortalRollGroup* g = FindRollGroup(category);
    if (!g || g->count <= 0) return {};
    std::vector<DivineStore::AttrPair> out;
    std::vector<std::string> used;
    int guard = 0;
    while ((int)out.size() < want && guard++ < 2000)
    {
        const int idx = g->first + RandInt(0, g->count - 1);
        const ImmortalRollDef& r = kImmortalRolls[idx];
        if (std::find(used.begin(), used.end(), std::string(r.name)) != used.end()) continue;
        used.push_back(r.name);
        DivineStore::AttrPair p;
        p.name = r.name;
        p.value = RollValue(r);
        out.push_back(std::move(p));
    }
    if (ok) *ok = (int)out.size() >= want;
    return out;
}

bool IsEquippedSlot(int pos)
{
    return pos > 0 && (pos & (ItemStore::kEquipFlag | 512 | 1024)) == 0;
}

bool ConsumeOne(const DbItem& it)
{
    if (it.count > 1) return ItemStore::UpdateCount(it.nid, it.count - 1);
    return ItemStore::Delete(it.nid);
}

std::string AddProduct(RoleInfo& role, const std::string& name, int preferredSlot,
                       const LuaValue& data)
{
    long long rid = role.DBNum("id");
    int slot = IsEquippedSlot(preferredSlot) ? preferredSlot : ItemStore::FindFreeBagSlot(rid);
    if (slot <= 0) return "#Y背包已满。";
    const std::string err = ItemStore::AddItemAt(rid, name, 1, slot, data);
    if (err.empty()) return std::string();
    // 首选格被占时再找空位
    int freeSlot = ItemStore::FindFreeBagSlot(rid);
    if (freeSlot > 0 && freeSlot != slot)
    {
        const std::string err2 = ItemStore::AddItemAt(rid, name, 1, freeSlot, data);
        if (err2.empty()) return std::string();
    }
    return "#Y保存装备失败。";
}

bool SaveItemData(const DbItem& it, const LuaValue& data, const std::string& newName)
{
    if (!newName.empty() && newName != it.name)
        return ItemStore::UpdateNameAndData(it.nid, newName, data);
    return ItemStore::UpdateData(it.nid, data);
}

std::string FormatNum(double v)
{
    char b[48];
    if (std::fabs(v - std::round(v)) < 1e-9)
        snprintf(b, sizeof b, "%lld", (long long)std::llround(v));
    else
        snprintf(b, sizeof b, "%g", v);
    return b;
}

struct Submit
{
    DbItem a;
    DbItem b;
    bool hasA = false;
    bool hasB = false;
};

bool LoadPair(RoleInfo& role, const std::string& nid1, const std::string& nid2, Submit* out)
{
    if (nid1.empty() || nid2.empty() || nid1 == nid2) return false;
    out->hasA = WorkshopStore::LoadBagItem(role, nid1, &out->a);
    out->hasB = WorkshopStore::LoadBagItem(role, nid2, &out->b);
    return out->hasA && out->hasB && out->a.count > 0 && out->b.count > 0;
}

std::string Origin(const DbItem& it)
{
    std::string origin = StrOf(it.data, "原名");
    return origin.empty() ? BaseName(it.name) : origin;
}

std::string Category(const DbItem& it)
{
    std::string c = StrOf(it.data, "装备类别");
    if (!c.empty()) return c;
    const EquipInfo* info = EquipCatalog::ByName(BaseName(it.name).c_str());
    if (info && info->category) return info->category;
    const EquipMetaDef* m = MetaFor(it.name);
    return m ? m->category : std::string();
}

int ItemLevel(const DbItem& it)
{
    long long lv = NumOf(it.data, "等级", 0);
    return lv > 0 ? (int)lv : 1;
}

int Stage(const DbItem& it)
{
    return (int)NumOf(it.data, "阶数", 0);
}

bool IsDivineItem(const DbItem& it)
{
    return DivineStore::IsDivine(it.data);
}

bool IsImmortalItem(const DbItem& it)
{
    return DivineStore::IsImmortal(it.data);
}

bool HasFieldArray(const LuaValue& data, const char* key)
{
    return Field(data, key) != nullptr;
}

long long DivineCost(int level)
{
    if (level <= 1) return 100000;
    return 100000LL * (1LL << (level - 1));   // 1*2^(等级-1)*100000
}

std::string MaterialError()
{
    return "#Y你提供的原料有问题，请重新执行一遍。";
}

// 神兵升级/强化的公共成功缩放
void ScaleDivineData(LuaValue& data, const std::string& category, int oldLevel,
                     const std::string& origin)
{
    if (category == "武器")
    {
        auto* req = Field(data, "属性要求");
        if (req && req->type == LuaValue::Type::Array && req->arr && req->arr->size() >= 2)
        {
            double v = NumValue(req->arr->at(1));
            v = std::floor(v / oldLevel * (oldLevel + 1));
            req->arr->at(1) = NumLike(v);
        }
    }

    auto* attrs = Field(data, "基本属性");
    if (attrs && attrs->type == LuaValue::Type::Array && attrs->arr)
    {
        for (auto& one : *attrs->arr)
        {
            if (one.type != LuaValue::Type::Array || !one.arr || one.arr->size() < 2) continue;
            if (one.arr->at(0).type != LuaValue::Type::String) continue;
            if (IsFixedAttr(one.arr->at(0).str, category)) continue;
            const double v = NumValue(one.arr->at(1)) / oldLevel * (oldLevel + 1);
            one.arr->at(1) = NumLike(v);
        }
    }

    data.Set(U("等级"), LuaValue::Num(oldLevel + 1));

    if (category == "帽子" || category == "衣服")
    {
        const std::string base = origin.empty() ? StrOf(data, "原名") : origin;
        const int count = (int)NumOf(data, "条数", 1);
        char b[160];
        snprintf(b, sizeof b, "%s#%d_%d", base.c_str(), oldLevel + 1, count > 0 ? count : 1);
        data.Set(U("名称"), LuaValue::Str(U(b)));
    }
}

std::string DivineDisplayName(const std::string& name, const std::string& category,
                              int level, int seq)
{
    if (category == "武器")
    {
        for (int i = 0; i < kWeaponIndexCount; ++i)
        {
            if (name == kWeaponIndex[i].name && seq >= kWeaponIndex[i].lo &&
                seq <= kWeaponIndex[i].hi)
                return kWeaponIndex[i].display;
        }
        return name;
    }
    if (category == "帽子" || category == "衣服")
    {
        char b[160];
        snprintf(b, sizeof b, "%s#%d_%d", name.c_str(), level, seq);
        return b;
    }
    return name;
}

// lua 生成神兵：武器 t.角色[原形id]=true（'|' 分隔的适用角色名 → 原形 id）
LuaValue DivineRoleTable(const char* roles)
{
    LuaValue t = LuaValue::Tab();
    if (!roles || !*roles) return t;
    std::string s = roles;
    size_t start = 0;
    while (start <= s.size())
    {
        const size_t bar = s.find('|', start);
        const std::string one = s.substr(start, (bar == std::string::npos ? s.size() : bar) - start);
        if (!one.empty())
        {
            for (int i = 0; i < kOriginRoleCount; ++i)
            {
                if (one == kOriginRoles[i].name)
                {
                    t.Set(std::to_string(kOriginRoles[i].id), LuaValue::Bool(true));
                    break;
                }
            }
        }
        if (bar == std::string::npos) break;
        start = bar + 1;
    }
    return t;
}

} // namespace

namespace DivineStore
{

bool IsDivine(const LuaValue& data)
{
    if (BoolOf(data, "神兵")) return true;
    const std::string origin = OriginName(data);
    const EquipMetaDef* m = MetaFor(origin);
    if (m && m->divine) return true;
    return EquipByName(BaseName(origin).c_str()) != nullptr;
}

bool IsImmortal(const LuaValue& data)
{
    if (BoolOf(data, "仙器")) return true;
    const std::string origin = OriginName(data);
    const EquipMetaDef* m = MetaFor(origin);
    return m && m->immortal;
}

int DivineLevel(const LuaValue& data)
{
    long long v = NumOf(data, "等级", 0);
    return v > 0 ? (int)v : 1;
}

int ImmortalStage(const LuaValue& data)
{
    return (int)NumOf(data, "阶数", 0);
}

std::string CategoryOf(const LuaValue& data)
{
    std::string c = StrOf(data, "装备类别");
    if (!c.empty()) return c;
    const EquipMetaDef* m = MetaFor(OriginName(data));
    return m ? m->category : std::string();
}

std::string OriginName(const LuaValue& data)
{
    std::string n = StrOf(data, "原名");
    if (!n.empty()) return n;
    n = StrOf(data, "名称");
    return BaseName(n);
}

LuaValue GenerateDivine(const std::string& name, int level, int seq)
{
    const EquipDef* def = EquipByName(name.c_str());
    const EquipMetaDef* meta = MetaFor(name);
    if (!def || def->variantCount <= 0 || !meta) return LuaValue::Nil();

    int idx = seq > 0 ? seq - 1 : RandInt(0, def->variantCount - 1);
    if (idx < 0 || idx >= def->variantCount) idx = RandInt(0, def->variantCount - 1);
    const EquipVariant& v = def->variants[idx];
    const std::string category = meta->category;
    const int useLevel = level > 0 ? level : 1;
    const int useSeq = idx + 1;

    LuaValue d = LuaValue::Tab();
    d.Set(U("名称"), LuaValue::Str(U(DivineDisplayName(name, category, useLevel, useSeq).c_str())));
    d.Set(U("原名"), LuaValue::Str(U(name.c_str())));
    d.Set(U("类别"), LuaValue::Num(2));
    d.Set(U("是否装备"), LuaValue::Bool(true));
    d.Set(U("装备类别"), LuaValue::Str(U(category.c_str())));
    if (meta->weaponType[0])
        d.Set(U("装备类型"), LuaValue::Str(U(meta->weaponType)));
    d.Set(U("部位"), LuaValue::Num(meta->part));
    d.Set(U("级别"), LuaValue::Num(meta->level));
    d.Set(U("性别"), LuaValue::Num(meta->sex));
    d.Set(U("最大耐久"), LuaValue::Num(meta->durability));
    d.Set(U("耐久"), LuaValue::Num(meta->durability));
    d.Set(U("是否有效"), LuaValue::Bool(true));
    d.Set(U("神兵"), LuaValue::Bool(true));
    d.Set(U("等级"), LuaValue::Num(useLevel));
    d.Set(U("条数"), LuaValue::Num(useSeq));
    d.Set(U("种族"), LuaValue::Str(U(v.race)));
    if (category == "武器")
        d.Set(U("角色"), DivineRoleTable(v.roles));

    LuaValue req = LuaValue::Arr();
    req.Add(LuaValue::Str(U(v.reqKey)));
    req.Add(LuaValue::Num(v.reqValue));
    d.Set(U("属性要求"), std::move(req));

    LuaValue attrs = LuaValue::Arr();
    for (int i = 0; i < v.attrCount && i < 6; ++i)
    {
        const std::string type = v.attrs[i].type;
        double val = (double)v.attrs[i].value;
        if (!IsFixedAttr(type, category)) val *= useLevel;
        LuaValue one = LuaValue::Arr();
        one.Add(LuaValue::Str(U(type.c_str())));
        one.Add(NumLike(val));
        attrs.Add(std::move(one));
    }
    d.Set(U("基本属性"), std::move(attrs));
    return d;
}

LuaValue GenerateImmortal(const std::string& name, int stage, int seq)
{
    const EquipMetaDef* meta = MetaFor(name);
    if (!meta) return LuaValue::Nil();
    const ImmortalNameDef* nd = nullptr;
    for (int i = 0; i < kImmortalNameCount; ++i)
        if (name == kImmortalNames[i].name) { nd = &kImmortalNames[i]; break; }
    if (!nd || stage < 1 || stage > nd->tierCount) return LuaValue::Nil();

    const ImmortalTierDef& tier = kImmortalTiers[nd->tierFirst + stage - 1];
    if (tier.count <= 0) return LuaValue::Nil();
    int idx = seq > 0 ? seq - 1 : RandInt(0, tier.count - 1);
    if (idx < 0 || idx >= tier.count) idx = RandInt(0, tier.count - 1);
    const ImmortalVariantDef& v = kImmortalVariants[tier.first + idx];

    LuaValue d = LuaValue::Tab();
    char disp[160];
    snprintf(disp, sizeof disp, "%s#%d", name.c_str(), stage);
    d.Set(U("名称"), LuaValue::Str(U(disp)));
    d.Set(U("原名"), LuaValue::Str(U(name.c_str())));
    d.Set(U("类别"), LuaValue::Num(2));
    d.Set(U("是否装备"), LuaValue::Bool(true));
    d.Set(U("装备类别"), LuaValue::Str(U(meta->category)));
    if (meta->weaponType[0])
        d.Set(U("装备类型"), LuaValue::Str(U(meta->weaponType)));
    d.Set(U("部位"), LuaValue::Num(meta->part));
    d.Set(U("级别"), LuaValue::Num(meta->level));
    d.Set(U("性别"), LuaValue::Num(meta->sex));
    d.Set(U("最大耐久"), LuaValue::Num(meta->durability));
    d.Set(U("耐久"), LuaValue::Num(meta->durability));
    d.Set(U("是否有效"), LuaValue::Bool(true));
    d.Set(U("仙器"), LuaValue::Bool(true));
    d.Set(U("阶数"), LuaValue::Num(stage));
    d.Set(U("编号"), LuaValue::Num(RandInt(1, 1000) + 10000));

    LuaValue req = LuaValue::Arr();
    req.Add(LuaValue::Str(U(v.reqKey)));
    req.Add(NumLike(v.reqValue));
    d.Set(U("属性要求"), std::move(req));

    LuaValue attrs = LuaValue::Arr();
    for (int i = 0; i < v.attrCount; ++i)
    {
        LuaValue one = LuaValue::Arr();
        one.Add(LuaValue::Str(U(v.attrs[i].name)));
        one.Add(NumLike(v.attrs[i].value));
        attrs.Add(std::move(one));
    }
    d.Set(U("基本属性"), std::move(attrs));

    LuaValue need = LuaValue::Arr();
    need.Add(LuaValue::Num(kImmortalLevelReq[stage][0]));
    need.Add(LuaValue::Num(kImmortalLevelReq[stage][1]));
    d.Set(U("等级需求"), CloneValue(need));
    d.Set(U("等级要求"), std::move(need));
    return d;
}

Preview Inspect(RoleInfo& role, Mode mode, const std::string& nid1,
                const std::string& nid2, bool retain)
{
    Preview pv;
    Submit s;
    if (!LoadPair(role, nid1, nid2, &s))
    {
        pv.error = MaterialError();
        return pv;
    }

    const std::string c1 = Category(s.a);
    const int lv1 = ItemLevel(s.a);
    const int stage2 = Stage(s.b);

    switch (mode)
    {
    case Mode::DIVINE_UPGRADE:
        if (!IsDivineItem(s.a)) { pv.error = MaterialError(); break; }
        if (lv1 >= 6) { pv.error = "#Y神兵等级已达上限。"; break; }
        if (lv1 < 1 || lv1 > 6 || s.b.name != kUpMaterial[lv1])
        { pv.error = MaterialError(); break; }
        pv.ok = true;
        pv.silver = DivineCost(lv1);
        break;

    case Mode::DIVINE_REFINE:
        if (!IsDivineItem(s.a) || lv1 < 4)
        { pv.error = "#Y只有4级或者4级以上神兵才可以使用精炼升级。"; break; }
        if (!IsDivineItem(s.b) || ItemLevel(s.b) < 1 || ItemLevel(s.b) > 3)
        {
            pv.error = "#Y你提供的原料有问题，必须是1级到3级的神兵，请重新执行一遍。";
            break;
        }
        if (lv1 >= 6) { pv.error = "#Y神兵等级已达上限。"; break; }
        pv.ok = true;
        pv.silver = DivineCost(lv1);
        break;

    case Mode::DIVINE_TEMPER:
        if (!IsDivineItem(s.a) || s.b.name != "神兵石") { pv.error = MaterialError(); break; }
        pv.ok = true;
        pv.silver = (retain && HasFieldArray(s.a.data, "精炼属性")) ? 1500000 : 150000;
        break;

    case Mode::DIVINE_SMELT:
        if (!IsDivineItem(s.a) || s.b.name != "神兵石") { pv.error = MaterialError(); break; }
        pv.ok = true;
        pv.silver = 150000;
        break;

    case Mode::IMMORTAL_QI:
        if (s.a.name != "八荒遗风" || !IsImmortalItem(s.b))
        { pv.error = MaterialError(); break; }
        if (stage2 > 5) { pv.error = MaterialError(); break; }
        if (HasFieldArray(s.a.data, "灵气"))
        {
            const int qs = (int)NumOf(s.a.data, "阶数", 0);
            const int qi = (int)NumOf(s.a.data, "灵气", 0);
            if (qs != 0 && qs != stage2) { pv.error = MaterialError(); break; }
            if (qs >= 1 && qs <= 5 && qi >= kQiMax[qs]) { pv.error = "#Y灵气已满！"; break; }
        }
        if (stage2 < 1 || stage2 > 5) { pv.error = MaterialError(); break; }
        pv.ok = true;
        pv.silver = kQiCost[stage2];
        break;

    case Mode::IMMORTAL_UPGRADE:
    {
        if (s.a.name != "八荒遗风" || !HasFieldArray(s.a.data, "灵气"))
        { pv.error = MaterialError(); break; }
        const int qs = (int)NumOf(s.a.data, "阶数", 0);
        const int qi = (int)NumOf(s.a.data, "灵气", 0);
        if (qs < 1 || qs > 5) { pv.error = MaterialError(); break; }
        if (qi < kQiMax[qs]) { pv.error = "#Y灵气未满"; break; }
        if (s.b.name != kUpMaterial[qs]) { pv.error = MaterialError(); break; }
        pv.ok = true;
        pv.silver = kImmortalUpCost[qs];
        break;
    }

    case Mode::IMMORTAL_SMELT:
        if (!IsImmortalItem(s.a)) { pv.error = MaterialError(); break; }
        if (s.b.name != "仙器精华" && !(IsImmortalItem(s.b) && stage2 <= 1))
        { pv.error = MaterialError(); break; }
        pv.ok = true;
        pv.silver = retain ? 1000000 : 100000;
        break;

    case Mode::IMMORTAL_RECAST:
        if (!IsImmortalItem(s.a)) { pv.error = MaterialError(); break; }
        if (s.b.name != "悔梦石" && s.b.name != "高级悔梦石")
        { pv.error = MaterialError(); break; }
        if (s.b.name == "高级悔梦石" && NumOf(s.b.data, "参数", 0) < Stage(s.a))
        { pv.error = MaterialError(); break; }
        pv.ok = true;
        pv.silver = 2000000;
        break;
    }
    return pv;
}

static struct Pending
{
    bool active = false;
    long long rid = 0;
    std::string nid;
    std::string field;
    std::vector<AttrPair> attrs;
} g_pending;

Outcome Execute(RoleInfo& role, Mode mode, const std::string& nid1,
                const std::string& nid2, bool retain)
{
    Outcome out;
    Preview pv = Inspect(role, mode, nid1, nid2, retain);
    if (!pv.ok) { out.error = pv.error; return out; }

    Submit s;
    if (!LoadPair(role, nid1, nid2, &s)) { out.error = MaterialError(); return out; }

    const bool hasSilver = WorkshopStore::Silver(role) >= pv.silver;
    if (!hasSilver)
    {
        out.error = (mode == Mode::IMMORTAL_SMELT) ? "#Y你没有那么多银子。"
                                                  : "#Y你没有那么多银子！";
        return out;
    }
    if (!WorkshopStore::SpendSilver(role, pv.silver))
    {
        out.error = "#Y你没有那么多银子！";
        return out;
    }
    out.silver = WorkshopStore::Silver(role);

    switch (mode)
    {
    case Mode::DIVINE_UPGRADE:
    case Mode::DIVINE_REFINE:
    {
        const int lv = ItemLevel(s.a);
        const std::string category = Category(s.a);
        const std::string origin = Origin(s.a);
        if (!ConsumeOne(s.b)) { out.error = "#Y扣除原料失败。"; return out; }

        const bool upgrade = (mode == Mode::DIVINE_UPGRADE);
        static const int kUpRate[6] = { 0, 60, 40, 15, 10, 5 };
        static const int kRefineRate[6] = { 0, 60, 20, 5, 3, 1 };
        const int rate = upgrade ? kUpRate[lv] : kRefineRate[lv];
        const bool success = RandInt(1, 100) < rate;

        if (!success)
        {
            if (upgrade)
            {
                if (!ConsumeOne(s.a)) { out.error = "#Y扣除原料失败。"; return out; }
                out.text = "由于你强行锻造神兵，使原来并不完美的神兵加速损坏，你的神兵消失了。";
            }
            else
                out.text = "精炼失败了#15";
            return out;
        }

        LuaValue data = CloneValue(s.a.data);
        ScaleDivineData(data, category, lv, origin);
        std::string newName;
        if (category == "帽子" || category == "衣服")
            newName = StrOf(data, "名称");
        if (!SaveItemData(s.a, data, newName)) { out.error = "#Y保存装备失败。"; return out; }

        char b[256];
        snprintf(b, sizeof b, "#W好的，你的#Y%s#W已经升到了%d级。", origin.c_str(), lv + 1);
        out.text = b;
        out.resultName = origin;
        return out;
    }

    case Mode::DIVINE_SMELT:
    {
        if (!ConsumeOne(s.b)) { out.error = "#Y扣除原料失败。"; return out; }
        const std::string category = Category(s.a);
        const std::string key = (category == "武器") ? StrOf(s.a.data, "种族") : Origin(s.a);
        const DivineSmeltGroup* g = FindDivineGroup(key);
        if (!g || g->entryCount <= 0) { out.error = MaterialError(); return out; }

        int entry = RandInt(0, g->entryCount - 1);
        if (Origin(s.a) == "混元盘金锁")
            entry = HasBaseAttr(s.a.data, "速度") ? 0 : (g->entryCount > 1 ? 1 : 0);
        std::vector<AttrPair> attrs = DivineEntryAttrs(g->entryFirst + entry);

        LuaValue data = CloneValue(s.a.data);
        data.Set(U("炼化属性"), AttrArray(attrs));
        if (!ItemStore::UpdateData(s.a.nid, data)) { out.error = "#Y保存装备失败。"; return out; }
        out.text = "#Y炼化成功";
        out.newAttrs = attrs;
        return out;
    }

    case Mode::DIVINE_TEMPER:
    {
        if (!ConsumeOne(s.b)) { out.error = "#Y扣除原料失败。"; return out; }
        const std::string category = Category(s.a);
        bool ok = false;
        // lua 神兵精炼：math.random(1,5) 条，不重复属性名
        const int want = RandInt(1, 5);
        std::vector<AttrPair> attrs = RollImmortalAttrs(category, want, &ok);
        if (!ok) { out.error = MaterialError(); return out; }

        const bool oldExists = HasFieldArray(s.a.data, "精炼属性");
        const bool keep = retain && oldExists;
        if (keep)
        {
            g_pending.active = true;
            g_pending.rid = role.DBNum("id");
            g_pending.nid = s.a.nid;
            g_pending.field = "精炼属性";
            g_pending.attrs = attrs;
            out.compare = true;
            out.targetNid = s.a.nid;
            out.compareField = "精炼属性";
            out.oldAttrs = ReadAttrs(*Field(s.a.data, "精炼属性"));
            out.newAttrs = attrs;
            return out;
        }
        LuaValue data = CloneValue(s.a.data);
        data.Set(U("精炼属性"), AttrArray(attrs));
        if (!ItemStore::UpdateData(s.a.nid, data)) { out.error = "#Y保存装备失败。"; return out; }
        out.text = "#Y炼化成功";
        out.newAttrs = attrs;
        return out;
    }

    case Mode::IMMORTAL_QI:
    {
        if (!ConsumeOne(s.b)) { out.error = "#Y扣除原料失败。"; return out; }
        LuaValue data = CloneValue(s.a.data);
        if (!HasFieldArray(data, "灵气"))
        {
            data.Set(U("灵气"), LuaValue::Num(0));
            data.Set(U("阶数"), LuaValue::Num(Stage(s.b)));
            data.Set(U("编号"), LuaValue::Num(NumOf(s.b.data, "编号", 0)));
        }
        data.Set(U("灵气"), LuaValue::Num(NumOf(data, "灵气", 0) + 1));
        if (!ItemStore::UpdateData(s.a.nid, data)) { out.error = "#Y保存装备失败。"; return out; }
        out.text = "#Y灵气提升1点！";
        return out;
    }

    case Mode::IMMORTAL_UPGRADE:
    {
        const int qs = (int)NumOf(s.a.data, "阶数", 1);
        const int newStage = qs + 1;
        const std::string newName = kImmortalNameTable[RandInt(0, kImmortalNameTableCount - 1)];
        LuaValue data = GenerateImmortal(newName, newStage, 0);
        if (data.type == LuaValue::Type::Nil) { out.error = MaterialError(); return out; }
        const int slot = s.a.pos;
        if (!ConsumeOne(s.a) || !ConsumeOne(s.b)) { out.error = "#Y扣除原料失败。"; return out; }
        const std::string err = AddProduct(role, StrOf(data, "名称"), slot, data);
        if (!err.empty()) { out.error = err; return out; }
        out.text = "#Y你获得了#R" + newName;
        out.resultName = newName;
        return out;
    }

    case Mode::IMMORTAL_SMELT:
    {
        if (!ConsumeOne(s.b)) { out.error = "#Y扣除原料失败。"; return out; }
        const std::string category = Category(s.a);
        bool ok = false;
        std::vector<AttrPair> attrs = RollImmortalAttrs(category, 1, &ok);
        if (!ok) { out.error = MaterialError(); return out; }

        const bool oldExists = HasFieldArray(s.a.data, "炼化属性");
        if (retain && oldExists)
        {
            g_pending.active = true;
            g_pending.rid = role.DBNum("id");
            g_pending.nid = s.a.nid;
            g_pending.field = "炼化属性";
            g_pending.attrs = attrs;
            out.compare = true;
            out.targetNid = s.a.nid;
            out.compareField = "炼化属性";
            out.oldAttrs = ReadAttrs(*Field(s.a.data, "炼化属性"));
            out.newAttrs = attrs;
            return out;
        }
        LuaValue data = CloneValue(s.a.data);
        data.Set(U("炼化属性"), AttrArray(attrs));
        if (!ItemStore::UpdateData(s.a.nid, data)) { out.error = "#Y保存装备失败。"; return out; }
        out.text = "#Y炼化成功";
        out.newAttrs = attrs;
        return out;
    }

    case Mode::IMMORTAL_RECAST:
    {
        const int stage = Stage(s.a);
        const std::string origin = Origin(s.a);
        const bool advanced = (s.b.name == "高级悔梦石");
        if (advanced)
        {
            const long long param = NumOf(s.b.data, "参数", 0);
            if (param < stage) { out.error = MaterialError(); return out; }
        }
        const std::string newName = advanced
            ? origin
            : kImmortalNameTable[RandInt(0, kImmortalNameTableCount - 1)];
        LuaValue data = GenerateImmortal(newName, stage, 0);
        if (data.type == LuaValue::Type::Nil) { out.error = MaterialError(); return out; }
        const int slot = s.a.pos;
        if (!ConsumeOne(s.a) || !ConsumeOne(s.b)) { out.error = "#Y扣除原料失败。"; return out; }
        const std::string err = AddProduct(role, StrOf(data, "名称"), slot, data);
        if (!err.empty()) { out.error = err; return out; }
        out.text = "#Y你获得了#R" + newName;
        out.resultName = newName;
        return out;
    }
    }
    return out;
}

bool ApplyPendingReplace(RoleInfo& role)
{
    if (!g_pending.active || g_pending.rid != role.DBNum("id")) return false;
    DbItem item;
    if (!WorkshopStore::LoadBagItem(role, g_pending.nid, &item)) return false;
    LuaValue data = CloneValue(item.data);
    data.Set(U(g_pending.field.c_str()), AttrArray(g_pending.attrs));
    if (!ItemStore::UpdateData(item.nid, data)) return false;
    g_pending = Pending();
    return true;
}

void DiscardPending()
{
    g_pending = Pending();
}

bool HasPending()
{
    return g_pending.active;
}

std::string AttrText(const std::vector<AttrPair>& attrs)
{
    if (attrs.empty()) return "（无）";
    std::string s;
    for (size_t i = 0; i < attrs.size(); ++i)
    {
        if (i) s += " / ";
        s += attrs[i].name + " " + FormatNum(attrs[i].value);
    }
    return s;
}

} // namespace DivineStore
