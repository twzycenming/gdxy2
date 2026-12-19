#include "core/GmAdmin.hpp"

#include "core/DatabaseInit.hpp"
#include "core/DivineStore.hpp"
#include "core/EquipAction.hpp"
#include "core/EquipCatalog.hpp"
#include "core/ItemStore.hpp"
#include "core/Reincarn.hpp"
#include "core/RoleGrowth.hpp"
#include "core/SkillStore.hpp"
#include "core/SummonStore.hpp"
#include "core/TitleStore.hpp"
#include "utils.hpp"

#include <algorithm>
#include <climits>
#include <ctime>
#include <string>
#include <utility>
#include <vector>

namespace
{
long long RoleNum(const RoleInfo& r, const char* key, long long def = 0)
{
    if (!r.HasData()) return def;
    const std::string k = U(key);
    if (!r.data.Has(k)) return def;
    return r.data[k].AsNum();
}

long long RoleSex(const RoleInfo& r)
{
    const long long s = r.DataNumDefault("性别", 0);
    if (s != 0) return s;
    return r.DBNum("性别");
}

LuaValue AttrList(const char* const* keys, const long long* vals, int n)
{
    LuaValue arr = LuaValue::Arr();
    for (int i = 0; i < n; ++i)
    {
        if (!keys[i] || !keys[i][0] || vals[i] == 0) continue;
        LuaValue one = LuaValue::Arr();
        one.Add(LuaValue::Str(U(keys[i])));
        one.Add(LuaValue::Num(vals[i]));
        arr.Add(std::move(one));
    }
    return arr;
}

std::string SaveRole(RoleInfo& r)
{
    std::string err;
    if (!RoleSaveData(r, &err)) return err;
    return std::string();
}

struct GmPiece
{
    const char* name;
    const char* attrs[24];
    long long   vals[24];
    int         n;
};

// 数值按“测试活动怪”的强度定：12 万血级别的活动怪能打得动，
// 又不至于把 180 级正常玩法完全冲掉；后续可在 F12 面板里反复覆盖。
//
// 抗性/强法口径取自 lua 数据库\装备生成.lua + 装备属性_武器/帽子/衣服.lua：
//   · 人法：加强混乱/封印/昏睡/毒伤害，抗混乱/封印/昏睡/中毒
//   · 魔  ：加强震慑/加攻/加防/加速，抗震慑/物理吸收
//   · 仙法：加强风/雷/水/火，抗风/雷/水/火
//   · 鬼法：加强鬼火/遗忘/三尸虫，抗鬼火/遗忘/三尸虫
// 这里是“GM 测试装”，不走打造随机，直接把四族需要的条目都写满，
// 抗性按 lua 装备抗性 75 上限给，强法给 25%~35% 的量级。
const GmPiece kGmPieces[] = {
    // 武器：四族强法 + 原有攻击/气血
    { "倾城", {
        "基础攻击", "附加攻击", "附加气血",
        "加强混乱", "加强封印", "加强昏睡", "加强毒伤害",
        "加强震慑", "加强加攻法术", "加强加防法术", "加强加速法术",
        "加强风", "加强雷", "加强水", "加强火",
        "加强鬼火", "加强遗忘", "加强三尸虫",
        "", "", "", "", "", "" },
      { 300000, 300000, 100000,
        35, 35, 35, 35,
        35, 25, 25, 25,
        25, 25, 25, 25,
        25, 25, 3000,
        0, 0, 0, 0, 0, 0 }, 18 },

    // 帽子：人法/鬼法抗性
    { nullptr, {
        "附加气血", "附加魔法",
        "抗混乱", "抗封印", "抗昏睡", "抗中毒",
        "抗遗忘", "抗鬼火",
        "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "" },
      { 200000, 100000,
        75, 75, 75, 75,
        75, 75,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, 8 },

    // 衣服：仙法抗性 + 鬼族三尸虫/无属性
    { nullptr, {
        "附加气血", "附加魔法",
        "抗风", "抗水", "抗火", "抗雷",
        "抗三尸虫", "抗无属性伤害",
        "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "" },
      { 300000, 150000,
        75, 75, 75, 75,
        20000, 50,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, 8 },

    // 项链：魔族抗性 + 人法补充
    { "化魄", {
        "附加气血", "附加魔法",
        "抗震慑", "物理吸收", "抗致命几率", "抗中毒",
        "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "" },
      { 200000, 100000,
        75, 75, 50, 75,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, 6 },

    // 鞋子：速度 + 无属性/三尸虫抗性
    { "魅影", {
        "附加速度", "附加气血",
        "抗无属性伤害", "抗三尸虫", "抗致命几率",
        "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "" },
      { 1000, 100000,
        50, 20000, 50,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, 5 },

    // 披风：鬼法抗性 + 物理补充
    { nullptr, {
        "附加气血", "附加魔法",
        "抗遗忘", "抗鬼火", "抗三尸虫", "抗无属性伤害",
        "物理吸收",
        "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "", "" },
      { 150000, 80000,
        75, 75, 20000, 50,
        75,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, 7 },
};

const char* GmPieceName(int idx, long long sex)
{
    const GmPiece& p = kGmPieces[idx];
    if (p.name) return p.name;
    const bool female = (sex == 2);
    switch (idx)
    {
    case 1: return female ? "邀月" : "幻羽";       // 帽子
    case 2: return female ? "舞雪" : "轩辕";       // 衣服
    case 5: return female ? "红萼斗篷" : "流火披风"; // 披风
    default: return "倾城";
    }
}

bool AddAndEquipOne(RoleInfo& role, const char* name, const GmPiece& p, std::string* err)
{
    const EquipInfo* info = EquipCatalog::ByName(name);
    if (!info)
    {
        if (err) *err = std::string("装备库无此装备：") + name;
        return false;
    }
    const long long rid = role.DBNum("id");
    const int part = info->part;
    LuaValue data = EquipCatalog::BuildData(*info);
    data.Set(U("基本属性"), AttrList(p.attrs, p.vals, p.n));
    // GM 装备不卡等级/转生/属性，否则小号无法直接测试活动
    LuaValue req = LuaValue::Arr();
    req.Add(LuaValue::Num(0));
    req.Add(LuaValue::Num(0));
    data.Set(U("等级需求"), std::move(req));

    const int slot = ItemStore::FindFreeBagSlot(rid);
    if (slot <= 0)
    {
        // 背包满了：GM 面板反复点神装时旧装备会全部退回背包，最后没有空格。
        // 这里直接替换该部位当前装备（旧装备删除、属性先减后加），不依赖背包空位。
        DbItem old;
        if (!ItemStore::LoadEquipAt(rid, part, &old))
        {
            if (err) *err = "背包没有空位，且该部位没有旧装备可替换";
            return false;
        }
        if (!ItemStore::Delete(old.nid))
        {
            if (err) *err = "替换旧装备失败：" + ItemStore::LastError();
            return false;
        }
        const std::string addErr = ItemStore::AddEquipAt(rid, U(name), part, data);
        if (!addErr.empty())
        {
            // 新装备没写进去就把旧装备按原数据补回，避免角色该部位变成空的
            const std::string restoreErr = ItemStore::AddEquipAt(rid, old.name, part, old.data);
            if (err) *err = addErr + (restoreErr.empty() ? "（旧装备已恢复）"
                                                         : "（旧装备恢复失败：" + restoreErr + "）");
            return false;
        }
        EquipAction::ApplyAttrDelta(role, old, -1);
        DbItem fresh;
        fresh.name = U(name);
        fresh.count = 1;
        fresh.pos = part | 256;
        fresh.data = std::move(data);
        EquipAction::ApplyAttrDelta(role, fresh, +1);
        EquipAction::RebuildEquipBonus(role);
        Log("[GM] 背包满，直接替换部位%d 旧装备→%s\n", part, name);
        return true;
    }

    const std::string addErr = ItemStore::AddItemAt(rid, U(name), 1, slot, data);
    if (!addErr.empty())
    {
        if (err) *err = addErr;
        return false;
    }

    std::vector<DbItem> bag;
    if (!ItemStore::LoadBag(rid, bag))
    {
        if (err) *err = ItemStore::LastError();
        return false;
    }
    for (const DbItem& it : bag)
    {
        if (it.pos != slot) continue;
        EquipResult er = EquipAction::EquipFromBag(role, it);
        if (er.code != 3)
        {
            if (err) *err = er.msg.empty() ? "穿装备失败" : er.msg;
            return false;
        }
        return true;
    }
    if (err) *err = "装备入库后找不到对应格子";
    return false;
}

long long Today()
{
    std::time_t tt = std::time(nullptr);
    std::tm* lt = std::localtime(&tt);
    return (long long)(lt->tm_year + 1900) * 10000
         + (long long)(lt->tm_mon + 1) * 100 + lt->tm_mday;
}

} // namespace

namespace GmAdmin
{

bool BuildStatus(const RoleInfo& role, Status* out)
{
    if (!out) return false;
    if (!role.HasData()) return false;

    Status s;
    s.name = role.DataStrDefault("名称", role.DBStr("名称"));
    s.level = role.DataNumDefault("等级", role.DBNum("等级"));
    s.reincarn = role.DataNumDefault("转生", role.DBNum("转生"));
    s.hp = RoleNum(role, "气血");
    s.maxHp = RoleNum(role, "最大气血");
    s.mp = RoleNum(role, "魔法");
    s.maxMp = RoleNum(role, "最大魔法");
    s.atk = RoleNum(role, "攻击");
    s.speed = RoleNum(role, "速度");
    s.silver = role.DBNum("银子");
    s.xianyu = ItemStore::GetXianYu(role.DBNum("uid"));
    s.bagCount = 0;
    s.equipCount = 0;

    std::vector<DbItem> bag, equips;
    if (ItemStore::LoadBag(role.DBNum("id"), bag)) s.bagCount = (int)bag.size();
    if (ItemStore::LoadEquips(role.DBNum("id"), equips)) s.equipCount = (int)equips.size();
    *out = s;
    return true;
}

int GrantGmSet(RoleInfo& role, std::string* err)
{
    if (err) err->clear();
    if (!role.HasData()) { if (err) *err = "角色数据为空"; return 0; }

    const long long sex = RoleSex(role);
    int done = 0;
    for (int i = 0; i < (int)(sizeof(kGmPieces) / sizeof(kGmPieces[0])); ++i)
    {
        const char* name = GmPieceName(i, sex);
        std::string oneErr;
        if (!AddAndEquipOne(role, name, kGmPieces[i], &oneErr))
        {
            if (err && err->empty()) *err = oneErr;
            Log("[GM] GM神装 第%d件 %s 失败：%s\n", i + 1, name, oneErr.c_str());
            break;
        }
        ++done;
        Log("[GM] GM神装 穿上 %s 部位=%d\n", name, EquipCatalog::ByName(name)->part);
    }

    if (done > 0)
    {
        // 换装只抬高最大气血/魔法，当前值不会自动回满；测试角色常常只剩 1 点血，
        // 所以 GM 神装成功后按 lua 升级/洗点的“属性回满”语义直接补满，避免还要再点一次。
        const long long hpMax = RoleNum(role, "最大气血");
        const long long mpMax = RoleNum(role, "最大魔法");
        role.data.Set(U("气血"), LuaValue::Num(hpMax));
        role.data.Set(U("魔法"), LuaValue::Num(mpMax));

        bool ok = RoleSaveData(role, err);
        Log("[GM] GM神装 完成 %d 件，气血/魔法回满 %lld/%lld，落库=%d\n",
            done, hpMax, mpMax, ok ? 1 : 0);
    }
    return done;
}

bool AddItem(RoleInfo& role, const std::string& name, int count, std::string* err)
{
    if (err) err->clear();
    if (!role.HasData()) { if (err) *err = "角色数据为空"; return false; }
    if (name.empty() || count <= 0) { if (err) *err = "物品名或数量无效"; return false; }

    const EquipInfo* info = EquipCatalog::ByName(name.c_str());
    if (info)
    {
        const long long rid = role.DBNum("id");
        const int slot = ItemStore::FindFreeBagSlot(rid);
        if (slot <= 0) { if (err) *err = "背包没有空位"; return false; }

        // F12 直接写名字加仙器/神兵时，不能只给基础 EquipCatalog 数据：
        // 崔无眠/何大雷的打造逻辑要 仙器=true / 阶数 / 神兵=true / 等级 / 基本属性。
        // 仙器按 lua 装备生成_生成仙器 补成 1 阶整件；神兵补成 1 级整件；普通装备仍走基础表。
        LuaValue generated = DivineStore::GenerateImmortal(name, 1);
        if (generated.type == LuaValue::Type::Nil)
            generated = DivineStore::GenerateDivine(name, 1);
        LuaValue data = EquipCatalog::BuildData(*info);
        std::string dbName = U(name.c_str());
        if (generated.type != LuaValue::Type::Nil)
        {
            data = std::move(generated);
            const std::string& genName = data[U("名称")].AsStr();
            if (!genName.empty()) dbName = genName;
            Log("[GM] 添加%s整件 %s 格%d\n",
                DivineStore::IsImmortal(data) ? "仙器" : "神兵", dbName.c_str(), slot);
        }
        const std::string r = ItemStore::AddItemAt(rid, dbName, 1, slot, data);
        if (!r.empty()) { if (err) *err = r; return false; }
        if (generated.type == LuaValue::Type::Nil)
            Log("[GM] 添加装备 %s 格%d\n", name.c_str(), slot);
        return true;
    }

    const std::string r = ItemStore::AddNamed(role.DBNum("id"), U(name.c_str()), count);
    if (!r.empty()) { if (err) *err = r; return false; }
    Log("[GM] 添加物品 %s ×%d\n", name.c_str(), count);
    return true;
}

bool FillVitals(RoleInfo& role, std::string* err)
{
    if (err) err->clear();
    if (!role.HasData()) { if (err) *err = "角色数据为空"; return false; }
    const long long hpMax = RoleNum(role, "最大气血");
    const long long mpMax = RoleNum(role, "最大魔法");
    role.data.Set(U("气血"), LuaValue::Num(hpMax));
    role.data.Set(U("魔法"), LuaValue::Num(mpMax));
    RoleSaveData(role, err);
    Log("[GM] 补满 气血=%lld 魔法=%lld\n", hpMax, mpMax);
    return true;
}

bool SetXianYu(RoleInfo& role, long long value, std::string* err)
{
    if (err) err->clear();
    const long long uid = role.DBNum("uid");
    if (uid <= 0) { if (err) *err = "账户 uid 无效"; return false; }
    if (value < 0) value = 0;
    if (!ItemStore::SetXianYu(uid, value))
    {
        if (err) *err = ItemStore::LastError();
        return false;
    }
    Log("[GM] 设置仙玉 uid=%lld → %lld\n", uid, value);
    return true;
}

bool AddXianYu(RoleInfo& role, long long delta, std::string* err)
{
    if (err) err->clear();
    if (!role.HasData()) { if (err) *err = "角色数据为空"; return false; }
    const long long uid = role.DBNum("uid");
    if (uid <= 0) { if (err) *err = "账户 uid 无效"; return false; }
    if (delta <= 0) { if (err) *err = "仙玉增量必须大于 0"; return false; }
    const long long cur = ItemStore::GetXianYu(uid);
    long long next = cur + delta;
    if (next < cur) next = LLONG_MAX;   // 溢出保护
    if (!ItemStore::SetXianYu(uid, next))
    {
        if (err) *err = ItemStore::LastError();
        return false;
    }
    Log("[GM] 增加仙玉 uid=%lld +%lld：%lld → %lld\n", uid, delta, cur, next);
    return true;
}

int LevelTo(RoleInfo& role, int target, std::string* err)
{
    if (err) err->clear();
    if (!role.HasData()) { if (err) *err = "角色数据为空"; return 0; }

    const long long oldLv = RoleNum(role, "等级", 0);
    const long long reincarn = RoleNum(role, "转生", 0);
    if (target > RoleLevelCap(reincarn) && target <= 180)
    {
        // GM 一键 180：等级上限由转生决定（0转102 / 1转122 / 2转142 / 3转180）。
        // 走正常 RoleAddLevelOnce 会在 102 级停住，测试号仍然太弱；
        // 这里直接按 3 转 180 落库，并把 等级/转生 列同步写回（StatusBar 读角色表列）。
        const long long rid = role.DBNum("id");
        role.data.Set(U("转生"), LuaValue::Num(3));
        role.data.Set(U("等级"), LuaValue::Num(target));
        role.data.Set(U("最大经验"), LuaValue::Num(RoleExpNeed(3, target)));
        RoleRecalcStats(role, true);   // 气血/魔法回满，装备加成按只升不降保留

        role.row[U("转生")] = (int64_t)3;
        role.row[U("等级")] = (int64_t)target;
        SaveRoleField(rid, U("转生"), (int64_t)3);
        RoleSaveData(role, err);
        Log("[GM] 一键 3转 Lv%d（%lld → %d）\n", target, oldLv, target);
        return target - (int)oldLv;
    }

    int up = 0;
    while ((int)RoleNum(role, "等级", 0) < target)
    {
        std::string oneErr;
        if (!RoleAddLevelOnce(role, &oneErr))
        {
            if (err) *err = oneErr;
            break;
        }
        ++up;
    }
    if (up > 0 && !RoleSaveData(role, err))
    {
        // 数据已改但落库失败：把错误留在 err 里，返回已升级数
    }
    Log("[GM] 升级 %d 级 → 当前 Lv%lld\n", up, RoleNum(role, "等级", 0));
    return up;
}

int ResetActivities(RoleInfo& role, std::string* err)
{
    if (err) err->clear();
    if (!role.HasData()) { if (err) *err = "角色数据为空"; return 0; }
    if (role.data.type != LuaValue::Type::Table || !role.data.tab) return 0;

    const std::string cntPre = U("活动次数_");
    const std::string datePre = U("活动次数日期_");
    const long long today = Today();
    int cleared = 0;
    for (auto& kv : role.data.AsTable())
    {
        if (kv.first.size() < cntPre.size()) continue;
        if (kv.first.compare(0, cntPre.size(), cntPre) != 0) continue;
        const std::string suffix = kv.first.substr(cntPre.size());
        if (kv.second.type == LuaValue::Type::Number && kv.second.num != 0) ++cleared;
        role.data.Set(kv.first.c_str(), LuaValue::Num(0));
        role.data.Set((datePre + suffix).c_str(), LuaValue::Num(today));
    }
    RoleSaveData(role, err);
    Log("[GM] 活动次数清零 %d 项\n", cleared);
    return cleared;
}

// ============================================================================
//  转生任务3 造状态
//
//  lua 口径（对象\角色\接口.lua 转生条件）：
//    转生 2 → 等级门槛 142；种族 3（仙）需「九天圣佛」；转生≥2 还需「火眼金睛」；
//    五法任一满熟练度（2 转上限 20000）；不能佩戴装备。
//  这里只写「数据 + 角色表列」，签名交给游戏自己重算，避免 ArchiveGuard 拒载。
// ============================================================================
bool PrepareReincarn3(RoleInfo& role, std::string* err)
{
    if (err) err->clear();
    if (!role.HasData()) { if (err) *err = "角色数据为空"; return false; }
    const long long rid = role.DBNum("id");
    if (rid <= 0) { if (err) *err = "角色未就绪"; return false; }

    const long long oldLv = RoleNum(role, "等级", 0);
    const long long oldTurn = RoleNum(role, "转生", 0);

    // 1) 卸掉全部装备（lua：请先卸下人物装备！）
    int offCount = 0;
    for (int part = 1; part <= 12; ++part)
    {
        std::string oneErr;
        if (EquipAction::UnequipToBag(role, part, &oneErr)) ++offCount;
    }

    // 2) 转生 2 / 等级 142 / 经验 0
    role.data.Set(U("转生"), LuaValue::Num(2));
    role.data.Set(U("等级"), LuaValue::Num(142));
    role.data.Set(U("经验"),  LuaValue::Num(0));
    role.data.Set(U("最大经验"), LuaValue::Num(RoleExpNeed(2, 142)));

    // 3) 称谓：种族 3 → 九天圣佛；转生≥2 → 火眼金睛
    AddTitle(role, U("九天圣佛"));
    AddTitle(role, U("火眼金睛"));

    // 4) 五法之一（仙族五阶「九龙冰封」）熟练度拉满 20000
    const long long cap = SkillStore::ProfCap(2);
    long long prof = 0;
    {
        std::vector<SkillStore::Skill> all;
        SkillStore::LoadAll(rid, all);
        for (const auto& s : all)
            if (s.name == U("九龙冰封")) { prof = s.prof; break; }
    }
    if (prof <= 0)
    {
        std::string oneErr;
        if (!SkillStore::Add(rid, U("九龙冰封"), cap, &oneErr))
            Log("[GM] 造状态：添加五法失败 %s\n", oneErr.c_str());
        prof = cap;
    }
    else if (prof < cap)
    {
        const long long got = SkillStore::AddProficiency(rid, U("九龙冰封"), cap - prof, cap);
        if (got > 0) prof = got;
    }

    // 5) 任务物品
    std::string itemErr;
    const bool got1 = AddItem(role, U("生死符"), 1, &itemErr);
    const bool got2 = AddItem(role, U("月光宝盒"), 1, &itemErr);

    // 6) 银子补到 500W（玄阴仙子借月光宝盒要 500W）
    if (RoleNum(role, "银子", 0) < 5000000)
        SetSilver(role, 5000000, nullptr);

    // 7) 转生剧情3 进度 1（2 转 142 自动接任务后的状态）
    Reincarn::SetStory3Progress(role, 1);
    Reincarn::MarkStory3Started(role);

    // 8) 重算 + 落库（角色表列由 StatusBar/条件检测读）
    RoleRecalcStats(role, true, true);
    role.row[U("转生")] = (int64_t)2;
    role.row[U("等级")] = (int64_t)142;
    SaveRoleField(rid, U("转生"), (int64_t)2);
    SaveRoleField(rid, U("等级"), (int64_t)142);
    if (!RoleSaveData(role, err)) return false;

    Log("[GM] 造状态 转生%d→2 等级%lld→142 卸装备%d件 五法熟练=%lld 生死符=%d 月光宝盒=%d\n",
        (int)oldTurn, oldLv, offCount, prof, got1 ? 1 : 0, got2 ? 1 : 0);
    return true;
}

bool SetSilver(RoleInfo& role, long long value, std::string* err)
{
    if (err) err->clear();
    if (!role.HasData()) { if (err) *err = "角色数据为空"; return false; }
    const long long rid = role.DBNum("id");
    if (rid <= 0) { if (err) *err = "角色未就绪"; return false; }
    if (value < 0) value = 0;
    role.data.Set(U("银子"), LuaValue::Num(value));
    role.row[U("银子")] = (int64_t)value;
    if (!SaveRoleField(rid, U("银子"), (int64_t)value))
    {
        if (err) *err = "写 银子 列失败";
        return false;
    }
    if (!RoleSaveData(role, err)) return false;
    Log("[GM] 设置银子 rid=%lld → %lld\n", rid, value);
    return true;
}

bool PrepareSummonReincarn(RoleInfo& role, std::string* msg, std::string* err)
{
    if (err) err->clear();
    if (msg) msg->clear();
    if (!role.HasData()) { if (err) *err = "角色数据为空"; return false; }
    const long long rid = role.DBNum("id");
    if (rid <= 0) { if (err) *err = "角色未就绪"; return false; }

    std::string nid, name, e;
    if (!SummonStore::GmReincarnReady(rid, &nid, &name, &e))
    {
        if (err) *err = e.empty() ? "召唤兽造状态失败" : e;
        return false;
    }
    if (msg)
    {
        char buf[160];
        std::snprintf(buf, sizeof(buf), "召唤兽「%s」已就绪：0转 Lv100 亲密100000", name.c_str());
        *msg = buf;
    }
    Log("[GM] 召唤兽转生就绪 rid=%lld nid=%s 名称=%s\n", rid, nid.c_str(), name.c_str());
    return true;
}

bool PrepareDivineBeast(RoleInfo& role, std::string* msg, std::string* err)
{
    const long long rid = role.DBNum("id");
    if (rid <= 0) { if (err) *err = "角色未就绪"; return false; }

    std::string nid, name, e;
    if (!SummonStore::GmDivineBeastReady(rid, &nid, &name, &e))
    {
        if (err) *err = e.empty() ? "神兽造状态失败" : e;
        return false;
    }
    SetSilver(role, 6000000, nullptr);
    if (msg)
    {
        char buf[160];
        std::snprintf(buf, sizeof(buf), "神兽「%s」已就绪：Lv100 0转（银子 600W）", name.c_str());
        *msg = buf;
    }
    Log("[GM] 神兽飞升就绪 rid=%lld nid=%s 名称=%s\n", rid, nid.c_str(), name.c_str());
    return true;
}

} // namespace GmAdmin
