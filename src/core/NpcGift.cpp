#include "core/NpcGift.hpp"

#include <string>
#include <vector>

#include "core/DatabaseInit.hpp"
#include "core/ItemStore.hpp"
#include "core/RoleGrowth.hpp"
#include "utils.hpp"

namespace NpcGift
{

namespace
{
const int kGiftTiers[] = { 10, 100, 500, 1000, 2000, 5000 };

// 取（没有就建）角色数据里的一个子表，口径同 GangQuest.cpp:101
LuaValue& SubTable(RoleInfo& role, const char* key)
{
    if (role.data.type != LuaValue::Type::Table) role.data = LuaValue::Tab();
    if (!role.data.Has(key)) role.data.Set(key, LuaValue::Tab());
    LuaValue& t = role.data[key];
    if (t.type != LuaValue::Type::Table) t = LuaValue::Tab();
    return t;
}

long long NumIn(const LuaValue& t, const char* key)
{
    if (t.type != LuaValue::Type::Table || !t.Has(key)) return 0;
    const LuaValue& v = t.AsTable().find(key)->second;
    return (v.type == LuaValue::Type::Number) ? (long long)v.num : 0;
}

bool Truthy(const LuaValue& v)
{
    if (v.type == LuaValue::Type::Bool) return v.b;
    if (v.type == LuaValue::Type::Number) return v.num != 0;
    return false;
}

const LuaValue* FindIn(const LuaValue& t, const char* key)
{
    if (t.type != LuaValue::Type::Table || !t.Has(key)) return nullptr;
    return &t.AsTable().find(key)->second;
}
} // namespace

// ---------------------------------------------------------------- 物品

bool BagHas(long long roleId, const std::string& name)
{
    std::vector<DbItem> bag;
    if (!ItemStore::LoadBag(roleId, bag)) return false;
    for (const auto& it : bag)
        if (it.name == name) return true;
    return false;
}

bool GrantItem(long long roleId, const std::string& name, int count, std::string* err)
{
    const std::string e = ItemStore::AddNamed(roleId, name, count);
    if (!e.empty())
    {
        if (err) *err = e;
        Log("[GIFT] 发放 %s×%d 失败：%s\n", name.c_str(), count, e.c_str());
        return false;
    }
    Log("[GIFT] 发放 %s×%d（rid=%lld）\n", name.c_str(), count, roleId);
    return true;
}

// ---------------------------------------------------------------- 帮派

long long Contribution(const RoleInfo& role)
{
    const LuaValue* gd = FindIn(role.data, "帮派数据");
    return gd ? NumIn(*gd, "帮派贡献") : 0;
}

bool AddContribution(RoleInfo& role, long long n)
{
    if (n <= 0) return false;
    LuaValue& gd = SubTable(role, "帮派数据");
    gd.Set("帮派贡献", LuaValue::Num(NumIn(gd, "帮派贡献") + n));
    RoleSaveData(role, nullptr);
    Log("[GIFT] 帮派贡献 +%lld → %lld\n", n, NumIn(gd, "帮派贡献"));
    return true;
}

bool GuardSelected(const RoleInfo& role)
{
    // lua 账房先生判的是 `if 玩家.帮派数据.守护神 then`（表存在即为真），
    // 不是「主守护已选」，这里照 lua 的 truthiness 口径。
    const LuaValue* gd = FindIn(role.data, "帮派数据");
    if (!gd) return false;
    const LuaValue* guard = FindIn(*gd, "守护神");
    return guard != nullptr;
}

// ---------------------------------------------------------------- 礼包 / 充值
//   注：lua 原表是 礼包[2023]（数字键）。本工程 LuaValue 的表键统一是字符串
//   （msgpack 的数字键解包后 key.str 为空），所以这里固定用「2023」这种字符串键，
//   读的时候两种都认（"2023" 以及历史数字键塌缩出来的 ""）。

bool GiftClaimed(const RoleInfo& role, int key)
{
    const LuaValue* pack = FindIn(role.data, "礼包");
    if (!pack || pack->type != LuaValue::Type::Table) return false;
    const std::string k = std::to_string(key);
    if (const LuaValue* v = FindIn(*pack, k.c_str())) return Truthy(*v);
    return false;
}

bool MarkGiftClaimed(RoleInfo& role, int key)
{
    LuaValue& pack = SubTable(role, "礼包");
    pack.Set(std::to_string(key), LuaValue::Bool(true));
    RoleSaveData(role, nullptr);
    Log("[GIFT] 礼包[%d] 标记已领\n", key);
    return true;
}

long long Recharge(const RoleInfo& role)
{
    const LuaValue* v = FindIn(role.data, "充值");
    return (v && v->type == LuaValue::Type::Number) ? (long long)v->num : 0;
}

std::string RechargeStatusText(const RoleInfo& role)
{
    std::string text = "当前共计赞助" + std::to_string(Recharge(role)) + ",礼包领取状态如下#r";
    for (int i = 0; i < (int)(sizeof(kGiftTiers) / sizeof(kGiftTiers[0])); ++i)
    {
        const int tier = kGiftTiers[i];
        text += "#W累计" + std::to_string(tier) + "礼包" +
                (GiftClaimed(role, tier) ? "#G已领取" : "#R未领取") + "#r";
    }
    return text;
}

} // namespace NpcGift
