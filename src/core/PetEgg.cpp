#include "core/PetEgg.hpp"

#include <cmath>
#include <cstdlib>
#include <vector>

#include "core/DatabaseInit.hpp"
#include "core/GameData.hpp"
#include "core/ItemStore.hpp"
#include "core/RoleGrowth.hpp"
#include "core/SummonStore.hpp"
#include "core/TaskReward.hpp"
#include "utils.hpp"

#include "core/PetEggReward.inc"

namespace
{

const char* const kBloodKey = "血气";
const char* const kLimitPre = "元气蛋限制_";

long long LevelOf(const RoleInfo& r)
{
    long long lv = r.DataNumDefault("等级", 0);
    if (lv <= 0) lv = r.DBNum("等级");
    return lv > 0 ? lv : 1;
}

// lua 物品:使用 里的等级抬升（转生 1/2/3 → 至少 100/122/142）
long long AdjustedLevel(long long lv, int rebirth)
{
    if (rebirth == 1 && lv < 100) return 100;
    if (rebirth == 2 && lv < 122) return 122;
    if (rebirth == 3 && lv < 142) return 142;
    return lv;
}

bool ReadBlood(const LuaValue& data, int* blood, int* maxv)
{
    if (blood) *blood = 0;
    if (maxv)  *maxv = 100;
    if (data.type != LuaValue::Type::Table || !data.tab) return false;
    auto it = data.tab->find(U(kBloodKey));
    if (it == data.tab->end()) return false;
    const LuaValue& b = it->second;
    if (b.type != LuaValue::Type::Array || !b.arr || b.arr->size() < 2) return false;
    if (blood) *blood = (int)(*b.arr)[0].num;
    if (maxv)  *maxv  = (int)(*b.arr)[1].num;
    return true;
}

LuaValue MakeBlood(int blood, int maxv)
{
    LuaValue a = LuaValue::Arr();
    a.arr->push_back(LuaValue::Num(blood));
    a.arr->push_back(LuaValue::Num(maxv));
    return a;
}

// 背包里第一只元气蛋：返回 bag 下标（-1 = 没有）
int FindEgg(long long roleId, std::vector<DbItem>& bag)
{
    if (!ItemStore::LoadBag(roleId, bag)) return -1;
    for (int i = 0; i < (int)bag.size(); ++i)
        if (bag[i].name == PetEgg::kItemName) return i;
    return -1;
}

int UsedLimit(const RoleInfo& role, const std::string& name)
{
    return (int)role.DataNumDefault((std::string(kLimitPre) + name).c_str(), 0);
}

}   // namespace

namespace PetEgg
{

const char* const kItemName = "元气蛋";

int RewardCount() { return kPetEggRewardCount; }

Info Status(long long roleId)
{
    Info s;
    std::vector<DbItem> bag;
    const int idx = FindEgg(roleId, bag);
    if (idx < 0) return s;
    const DbItem& egg = bag[idx];
    s.owned = true;
    s.nid   = egg.nid;
    s.count = egg.count;
    ReadBlood(egg.data, &s.blood, &s.max);
    return s;
}

ClaimResult Claim(long long roleId)
{
    if (roleId <= 0) return CLAIM_NO_SLOT;
    {
        std::vector<DbItem> bag;
        if (FindEgg(roleId, bag) >= 0) return CLAIM_ALREADY;    // lua: 取物品是否存在("元气蛋")
    }

    const int slot = ItemStore::FindFreeBagSlot(roleId);
    if (slot <= 0) return CLAIM_NO_SLOT;

    LuaValue d = LuaValue::Tab();
    d.Set(U(kBloodKey), MakeBlood(0, 100));
    d.Set(U("禁止交易"), LuaValue::Bool(true));
    const std::string err = ItemStore::AddItemAt(roleId, kItemName, 1, slot, d);
    if (!err.empty())
    {
        Log("[PETEGG] 发放失败：%s\n", err.c_str());
        return CLAIM_NO_SLOT;
    }
    Log("[PETEGG] 角色%lld 领取元气蛋（血气 0/100）槽位%d\n", roleId, slot);
    return CLAIM_GRANTED;
}

std::string Roll(long long roleId, long long level, int rebirth)
{
    RoleInfo role;
    if (roleId > 0 && !LoadRole(roleId, role)) return std::string();

    const long long lv = AdjustedLevel(level, rebirth);

    // ① 过滤：等级限制 > 等级、限制数量已经用完的条目直接剔除（lua 从后往前 remove，等价）
    struct Cand { const PetEggRow* row; };
    std::vector<const PetEggRow*> cands;
    cands.reserve(kPetEggRewardCount);
    double sun = 0.0;
    for (int i = 0; i < kPetEggRewardCount; ++i)
    {
        const PetEggRow& row = kPetEggRewardRows[i];
        if (row.levelLimit > 0 && (long long)row.levelLimit > lv) continue;
        if (row.limit > 0 && roleId > 0 && UsedLimit(role, row.name) >= row.limit) continue;
        cands.push_back(&row);
        sun += row.rate;
    }
    if (cands.empty() || sun <= 0.0) return std::string();

    // ② 是否获得：lua `if 总概率 >= math.random() then`（sun 通常 70+，基本必得）
    const double r01 = (double)rand() / (double)RAND_MAX;
    if (sun < r01) return std::string();

    // ③ 目标权重：math.random(0, floor(sun*10000)) / 10000
    const long long span = (long long)std::floor(sun * 10000.0);
    const double target = (double)(rand() % (int)(span + 1)) / 10000.0;

    double acc = 0.0;
    for (const PetEggRow* row : cands)
    {
        acc += row->rate;
        if (acc >= target) return row->name;
    }
    return cands.back()->name;
}

namespace
{

// 真正发奖（Roll 已经决定了名字，这里按名字找回那一条配置）
bool Grant(RoleInfo& role, long long roleId, const std::string& name, Tick* t)
{
    const PetEggRow* hit = nullptr;
    for (int i = 0; i < kPetEggRewardCount; ++i)
        if (kPetEggRewardRows[i].name == name) { hit = &kPetEggRewardRows[i]; break; }
    if (!hit) return false;

    if (hit->model)
    {
        std::string err;
        if (SummonStore::AddNamed(roleId, name, 0, &err) > 0)
        {
            t->gotSummon = true;
            t->reward = name;
            Log("[PETEGG] 孵化出召唤兽 %s\n", name.c_str());
        }
        else
        {
            Log("[PETEGG] 生成召唤 %s 失败：%s\n", name.c_str(), err.c_str());
            return false;
        }
    }
    else
    {
        const std::string err = ItemStore::AddNamed(roleId, name, 1);
        if (err.empty())
        {
            t->gotSummon = false;
            t->reward = name;
            Log("[PETEGG] 孵出道具 %s×1\n", name.c_str());
        }
        else
        {
            Log("[PETEGG] 孵出道具 %s 入库失败：%s\n", name.c_str(), err.c_str());
            return false;
        }
    }

    // 限制数量 -1：单机版按角色记剩余次数
    if (hit->limit > 0)
    {
        role.data.Set(U((std::string(kLimitPre) + name).c_str()),
                      LuaValue::Num(UsedLimit(role, name) + 1));
    }
    return true;
}

}   // namespace

Tick Hatch(RoleInfo& role, long long roleId)
{
    Tick t;
    std::vector<DbItem> bag;
    const int idx = FindEgg(roleId, bag);
    if (idx < 0) return t;
    const DbItem& egg = bag[idx];
    t.owned = true;
    ReadBlood(egg.data, &t.blood, &t.max);

    const std::string name = Roll(roleId, LevelOf(role), (int)role.DataNum("转生"));
    if (!name.empty()) Grant(role, roleId, name, &t);

    // lua 无论中没中奖都会：添加银子 100000 + 添加经验 1000000 + 数量-1
    TaskReward::AddSilver(roleId, 100000);
    const long long before = role.DataNum("等级");
    RoleAddExp(role, 1000000);
    RoleSaveData(role, nullptr);
    Log("[PETEGG] 孵化结算：银子+100000 经验+1000000（%lld级→%lld级）\n",
        before, role.DataNum("等级"));

    if (egg.count > 1) ItemStore::UpdateCount(egg.nid, egg.count - 1);
    else               ItemStore::Delete(egg.nid);

    t.hatched = true;
    t.blood = t.max;
    if (!t.reward.empty())
        t.note = t.gotSummon
               ? ("#Y你的元气蛋孵化成功！#W获得召唤兽#G" + t.reward + "#W。")
               : ("#Y你的元气蛋孵化成功！#W获得#G" + t.reward + "#W×1。");
    else
        t.note = "#Y你的元气蛋用掉了，但没有孵出东西（同 lua 未中奖分支）。";
    return t;
}

Tick AddBlood(RoleInfo& role, long long roleId)
{
    Tick t;
    std::vector<DbItem> bag;
    const int idx = FindEgg(roleId, bag);
    if (idx < 0) return t;
    const DbItem& egg = bag[idx];
    t.owned = true;
    ReadBlood(egg.data, &t.blood, &t.max);
    if (t.blood >= t.max) return t;                     // lua: 已经满就不再 +1

    const int nb = t.blood + 1;
    LuaValue data;
    if (!ItemStore::LoadItemData(egg.nid, &data))
    {
        Log("[PETEGG] 读元气蛋数据失败 nid=%s\n", egg.nid.c_str());
        return t;
    }
    data.Set(U(kBloodKey), MakeBlood(nb, t.max));
    ItemStore::UpdateData(egg.nid, data);

    t.blood = nb;
    if (nb >= t.max)
        return Hatch(role, roleId);                     // lua 满 100 → 物品:使用(对象)

    Log("[PETEGG] 元气蛋血气 %d/%d\n", nb, t.max);
    t.note = "#Y你的元气蛋似乎有了动静（" + std::to_string(nb) + "/" +
             std::to_string(t.max) + "）。";
    return t;
}

}   // namespace PetEgg
