#include "core/EquipAction.hpp"

#include "core/DatabaseInit.hpp"
#include "core/EquipCatalog.hpp"
#include "core/ItemStore.hpp"
#include "utils.hpp"

#include <algorithm>
#include <cstdio>
#include <map>

namespace
{
std::string ArrStr(const LuaValue& arr, int idx)
{
    if (arr.type != LuaValue::Type::Array) return std::string();
    const auto& a = arr.AsArray();
    if (idx < 0 || idx >= (int)a.size()) return std::string();
    return a[idx].AsStr();
}

long long ArrNum(const LuaValue& arr, int idx, long long def = 0)
{
    if (arr.type != LuaValue::Type::Array) return def;
    const auto& a = arr.AsArray();
    if (idx < 0 || idx >= (int)a.size()) return def;
    return a[idx].AsNum();
}

long long RoleNum(const RoleInfo& r, const char* key)
{
    if (!r.HasData()) return 0;
    const std::string k = U(key);
    if (!r.data.Has(k)) return 0;
    return r.data[k].AsNum();
}

void RoleSetNum(RoleInfo& r, const char* key, long long v)
{
    r.data.Set(U(key), LuaValue::Num(v));
}

// 数据 blob 里的字段名都是 UTF-8（lua 写进去的），这里直接用 UTF-8 查，避免 GBK/UTF-8 双向转换
bool BlobHas(const LuaValue& d, const char* key)
{
    return d.type == LuaValue::Type::Table && d.Has(U(key));
}

// 键 → 角色属性字段（lua 装备属性 里的"非抗性"那一类）
//   根骨/灵性/力量/敏捷/附加攻击/基础攻击/附加气血/附加魔法/附加速度/速度
//   其余（抗性/命中率/防御/吸收/反击…）本工程属性窗没有对应字段，先不入账（见 GetLastAttrSkip）
std::string MapAttrKey(const std::string& k)
{
    if (k == "根骨" || k == "灵性" || k == "力量" || k == "敏捷") return k;
    if (k == "附加气血") return "最大气血";
    if (k == "附加魔法") return "最大魔法";
    if (k == "附加攻击" || k == "基础攻击") return "攻击";
    if (k == "附加速度" || k == "速度") return "速度";
    return std::string();
}

// lua 装备.lua 的 _非抗性 表：这些进「装备属性」，其余全部进「装备抗性」
bool IsNonResistKey(const std::string& k)
{
    static const char* kKeys[] = {
        "根骨", "灵性", "力量", "敏捷",
        "附加攻击", "基础攻击", "附加气血", "附加魔法",
        "附加速度", "气血增加率", "魔法增加率", "速度",
    };
    for (const char* s : kKeys)
        if (k == s) return true;
    return false;
}
} // namespace

namespace EquipAction
{

int ApplyAttrDelta(RoleInfo& role, const DbItem& equip, int sign)
{
    if (!role.HasData()) return 0;
    if (!BlobHas(equip.data, "基本属性")) return 0;
    const LuaValue& attrs = equip.data[U("基本属性")];
    if (attrs.type != LuaValue::Type::Array) return 0;

    int changed = 0;
    for (const auto& one : attrs.AsArray())
    {
        const std::string key = ArrStr(one, 0);
        const long long v = ArrNum(one, 1);
        if (key.empty() || v == 0) continue;
        const std::string field = MapAttrKey(key);
        if (field.empty())
        {
            Log("[EQUIP] 属性 %s%s=%lld 未接入属性窗（暂不入账）\n",
                sign > 0 ? "+" : "-", key.c_str(), v);
            continue;
        }
        // U() 要 UTF-8 字面量：field 已经是 UTF-8，直接当键用
        const long long base = role.data.Has(field) ? role.data[field].AsNum() : 0;
        long long now = base + (long long)sign * v;
        if (now < 0) now = 0;
        role.data.Set(field, LuaValue::Num(now));
        ++changed;
        Log("[EQUIP] 属性 %s%s %lld → %lld\n", sign > 0 ? "+" : "-", field.c_str(), v, now);
    }

    // 脱下后气血/魔法可能超过上限（例如项链的 附加气血 2800），按 lua 刷新属性 收敛
    const long long hpMax = RoleNum(role, "最大气血");
    const long long mpMax = RoleNum(role, "最大魔法");
    long long hp = RoleNum(role, "气血");
    long long mp = RoleNum(role, "魔法");
    if (hp > hpMax) { RoleSetNum(role, "气血", hpMax); }
    if (mp > mpMax) { RoleSetNum(role, "魔法", mpMax); }
    return changed;
}

void RebuildEquipBonus(RoleInfo& role)
{
    if (!role.HasData()) return;
    const long long rid = role.DBNum("id");
    if (rid <= 0) return;

    std::vector<DbItem> equips;
    if (!ItemStore::LoadEquips(rid, equips))
    {
        Log("[EQUIP] 刷新装备属性失败：读装备栏 %s\n", ItemStore::LastError().c_str());
        return;
    }

    // 键 → 合计（lua 的 装备属性/装备抗性 是累加后的表）
    std::map<std::string, long long> props, resists;
    for (const DbItem& eq : equips)
    {
        if (!BlobHas(eq.data, "基本属性")) continue;
        const LuaValue& attrs = eq.data[U("基本属性")];
        if (attrs.type != LuaValue::Type::Array) continue;
        for (const auto& one : attrs.AsArray())
        {
            const std::string key = ArrStr(one, 0);
            const long long v = ArrNum(one, 1);
            if (key.empty() || v == 0) continue;
            if (IsNonResistKey(key)) props[key] += v;
            else                     resists[key] += v;
        }
    }

    LuaValue propTab = LuaValue::Tab();
    for (const auto& kv : props)
        propTab.Set(kv.first, LuaValue::Num(kv.second));
    role.data.Set(U("装备属性"), std::move(propTab));

    LuaValue resistTab = LuaValue::Tab();
    for (const auto& kv : resists)
        resistTab.Set(kv.first, LuaValue::Num(kv.second));
    role.data.Set(U("装备抗性"), std::move(resistTab));

    Log("[EQUIP] 刷新装备属性 部位数=%d 属性项=%d 抗性项=%d\n",
        (int)equips.size(), (int)props.size(), (int)resists.size());
    for (const auto& kv : props)
        Log("[EQUIP]   装备属性 %s=%+lld\n", kv.first.c_str(), kv.second);
    for (const auto& kv : resists)
        Log("[EQUIP]   装备抗性 %s=%+lld\n", kv.first.c_str(), kv.second);
}

EquipResult EquipFromBag(RoleInfo& role, const DbItem& bagItem)
{
    EquipResult out;
    if (!role.HasData()) { out.msg = "角色未就绪"; return out; }
    const long long rid = role.DBNum("id");
    if (rid <= 0) { out.msg = "角色未就绪"; return out; }

    const EquipInfo* info = EquipCatalog::ByName(bagItem.name.c_str());
    int part = info ? info->part : 0;
    if (part <= 0 && BlobHas(bagItem.data, "部位"))
        part = (int)bagItem.data[U("部位")].AsNum();

    const bool isEquip = part >= 1 && part <= 12 &&
                         (!info || info->part == part) &&
                         (!BlobHas(bagItem.data, "是否装备") || bagItem.data[U("是否装备")].AsBool());
    if (!isEquip)
    {
        out.msg = "该物品无法使用。";   // lua 客户端：不是装备也不是可用道具
        return out;
    }

    // ---- ① 检查要求（lua 装备:检查要求）----
    if (BlobHas(bagItem.data, "等级需求"))
    {
        const LuaValue& need = bagItem.data[U("等级需求")];
        const long long lv = RoleNum(role, "等级");
        const long long zh = RoleNum(role, "转生");
        const long long l1 = ArrNum(need, 0);
        const long long l2 = ArrNum(need, 1);
        const bool hasL2 = need.type == LuaValue::Type::Array && need.AsArray().size() >= 2 && l2 != 0;
        // lua: if l and P.等级 < l[1] and (not l[2] or P.转生 <= l[2]) → 等级或转生不足
        if (lv < l1 && (!hasL2 || zh <= l2))
        {
            out.msg = "等级或转生不足";
            Log("[EQUIP] 穿%s失败：等级=%lld 转生=%lld 需求=%lld/%lld\n",
                bagItem.name.c_str(), lv, zh, l1, l2);
            return out;
        }
    }
    if (BlobHas(bagItem.data, "属性要求"))
    {
        const LuaValue& req = bagItem.data[U("属性要求")];
        const std::string key = ArrStr(req, 0);
        const long long need = ArrNum(req, 1);
        long long now = 0;
        if (!key.empty())
            now = role.data.Has(key) ? role.data[key].AsNum() : 0;   // 含已穿装备的加成
        if (!key.empty() && now < need)
        {
            out.msg = "属性不足";
            Log("[EQUIP] 穿%s失败：%s=%lld < %lld\n", bagItem.name.c_str(), key.c_str(), now, need);
            return out;
        }
    }
    if (info && info->sex != 0)
    {
        const long long sex = role.DBNum("性别");
        if (sex != 0 && sex != info->sex)
        {
            out.msg = "性别不符合要求";
            Log("[EQUIP] 穿%s失败：角色性别=%lld 装备性别=%d\n", bagItem.name.c_str(), sex, info->sex);
            return out;
        }
    }

    // ---- ② 换装（原部位装备回到背包这一格）----
    // lua 装备:穿上 是“先把旧装备脱下的属性减掉，再加新装备属性”；
    // 这里 EquipSwap 只改数据库位置，角色属性必须按旧/新两件分别 ApplyAttrDelta，
    // 否则同一部位反复换装会把 附加气血/攻击 一路叠加上去（F12 GM 神装最容易触发）。
    DbItem oldEquip;
    const bool hasOld = ItemStore::LoadEquipAt(rid, part, &oldEquip);
    const int bagSlot = bagItem.pos;
    if (!ItemStore::EquipSwap(bagItem.nid, bagSlot, part))
    {
        out.msg = "装备失败：" + ItemStore::LastError();
        return out;
    }

    // ---- ③ 穿上：先减旧装备属性，再把新装备基本属性累加到角色 ----
    if (hasOld)
        ApplyAttrDelta(role, oldEquip, -1);
    out.attrChanged = ApplyAttrDelta(role, bagItem, +1);
    RebuildEquipBonus(role);          // lua: 刷新装备属性() 从身上装备重建两张表
    out.code = 3;   // lua 角色_物品使用 返回 3 = 到装备
    out.part = part;
    Log("[EQUIP] 穿上 %s 部位=%d（格%d 换下旧装备=%s）\n",
        bagItem.name.c_str(), part, bagSlot,
        bagItem.nid.c_str());
    return out;
}

bool UnequipToBag(RoleInfo& role, int part, std::string* err)
{
    if (err) err->clear();
    if (!role.HasData()) { if (err) *err = "角色未就绪"; return false; }
    const long long rid = role.DBNum("id");
    if (rid <= 0) { if (err) *err = "角色未就绪"; return false; }

    DbItem eq;
    if (!ItemStore::LoadEquipAt(rid, part, &eq))
    {
        if (err) *err = "该部位没有装备";
        return false;
    }

    // lua: self.物品_查找空位() 有位置才脱
    const int slot = ItemStore::FindFreeBagSlot(rid);
    if (slot <= 0)
    {
        if (err) *err = "没有多余的空位。";
        return false;
    }

    if (!ItemStore::MoveToBag(eq.nid, slot))
    {
        if (err) *err = "脱下失败：" + ItemStore::LastError();
        return false;
    }

    ApplyAttrDelta(role, eq, -1);
    RebuildEquipBonus(role);          // 身上装备少了这件 → 两张表跟着减
    Log("[EQUIP] 脱下 %s 部位=%d → 背包格%d\n", eq.name.c_str(), part, slot);
    return true;
}

int GrantStarterSet(RoleInfo& role, int shape, std::string* err)
{
    if (err) err->clear();
    if (!role.HasData()) { if (err) *err = "角色未就绪"; return 0; }
    const long long rid = role.DBNum("id");
    if (rid <= 0) { if (err) *err = "角色未就绪"; return 0; }

    int count = 0;
    const StarterPiece* set = EquipCatalog::StarterSet(shape, &count);
    if (!set || count <= 0)
    {
        if (err) *err = "该原形没有新手装备表";
        return 0;
    }

    int added = 0;
    for (int i = 0; i < count; ++i)
    {
        const StarterPiece& p = set[i];
        const int slot = ItemStore::FindFreeBagSlot(rid);
        if (slot <= 0)
        {
            if (err) *err = "背包没有空位";
            break;
        }
        LuaValue data = EquipCatalog::BuildStarterData(p);
        const std::string r = ItemStore::AddItemAt(rid, U(p.name), 1, slot, data);
        if (!r.empty())
        {
            if (err) *err = r;
            break;
        }
        ++added;
        Log("[EQUIP] 新手装备入库 原形=%d %s 部位=%d 格%d 力量要求=%d\n",
            shape, p.name, p.part, slot, p.needAttr ? p.reqValue : 0);
    }
    Log("[EQUIP] 原形%d 新手整套发放 %d/%d 件\n", shape, added, count);
    return added;
}

// ---------------------------------------------------------------------------
//  建号送战斗用药（气血药 / 魔法药）
//    入库口径 = 商城购买道具：ItemStore::AddNamed（lua 服务端 角色_商城购买 /
//    物品_添加 —— 同类可叠的先并进已有行到上限，剩余按 6x4 背包空位开新行）
//    数值取自 lua 物品库（lua-Server 数据库\物品库.lua → BattleItemTable.cpp）：
//      香草 +HP100  金针 +HP400  灵芝 +HP1000
//      黑山药 +MP100  七叶莲 +MP200  羊脂仙露 +MP1000
// ---------------------------------------------------------------------------
namespace
{
struct StarterPotion { const char* name; int count; };
static const StarterPotion kStarterPots[] = {
    { "香草",       20 },   // 一级 气血药 +HP100
    { "黑山药",     20 },   // 一级 魔法药 +MP100
    { "金针",       10 },   // 一级 气血药 +HP400
    { "七叶莲",     10 },   // 一级 魔法药 +MP200
    { "灵芝",        5 },   // 三级 气血药 +HP1000
    { "羊脂仙露",    5 },   // 三级 魔法药 +MP1000
};
static const int kStarterPotCount = (int)(sizeof(kStarterPots) / sizeof(kStarterPots[0]));
}

int GrantStarterItems(RoleInfo& role, std::string* err)
{
    if (err) err->clear();
    if (!role.HasData()) { if (err) *err = "角色未就绪"; return 0; }
    const long long rid = role.DBNum("id");
    if (rid <= 0) { if (err) *err = "角色未就绪"; return 0; }

    int kinds = 0;
    for (int i = 0; i < kStarterPotCount; ++i)
    {
        const StarterPotion& p = kStarterPots[i];
        const std::string r = ItemStore::AddNamed(rid, U(p.name), p.count);
        if (!r.empty())
        {
            Log("[ITEM] 建号送药失败 %s x%d：%s\n", p.name, p.count, r.c_str());
            if (err && err->empty()) *err = r + "（" + p.name + "）";
            continue;
        }
        ++kinds;
        Log("[ITEM] 建号送药入库 %s x%d（rid=%lld）\n", p.name, p.count, rid);
    }
    Log("[ITEM] 建号送药完成 %d/%d 种\n", kinds, kStarterPotCount);
    return kinds;
}

} // namespace EquipAction