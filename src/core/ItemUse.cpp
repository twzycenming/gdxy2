#include "core/ItemUse.hpp"

#include "core/DatabaseInit.hpp"
#include "core/ItemLibrary.hpp"
#include "core/ItemStore.hpp"
#include "core/LuaValue.hpp"
#include "core/MoneySignal.hpp"
#include "core/MountStore.hpp"
#include "core/PetEgg.hpp"
#include "core/QuestStore.hpp"
#include "core/RoleGrowth.hpp"
#include "core/SkillStore.hpp"
#include "core/SummonStore.hpp"
#include "core/TaskBuff.hpp"
#include "core/TitleStore.hpp"
#include "war/BattleItems.h"
#include "war/Inventory.h"
#include "utils.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace {

// lua scripts-Server配置/item/**/*.lua 的使用元数据（类别/对象/类型/排序）
struct ItemScriptMeta
{
    const char* name;
    int         category;
    int         object;
    int         condition;
    int         type;
    double      value;
    bool        percent;
    const char* script;
};
#include "core/ItemScriptMeta.inc"

const ItemScriptMeta* FindMeta(const std::string& name)
{
    for (int i = 0; i < kItemScriptMetaCount; ++i)
        if (name == kItemScriptMeta[i].name)
            return &kItemScriptMeta[i];
    return nullptr;
}

bool AddSilver(RoleInfo& role, long long n)
{
    if (n <= 0) return true;
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str())) return false;
    SQLiteDB::Params p;
    p.push_back(n);
    p.push_back((long long)role.DBNum("id"));
    const bool ok = db.Execute(
        "UPDATE \"角色\" SET \"银子\" = \"银子\" + ? WHERE \"id\" = ?", p);
    if (ok) MoneySignal::Touch();
    db.Close();
    return ok;
}

bool AddXianYu(RoleInfo& role, long long n)
{
    if (n <= 0) return true;
    const long long uid = (long long)role.DBNum("uid");
    if (uid <= 0) return false;
    long long cur = 0;
    if (!ItemStore::EnsureAccount(uid, &cur)) return false;
    return ItemStore::SetXianYu(uid, cur + n);
}

long long ItemParamNum(const LuaValue& data, const char* key, long long def)
{
    if (data.type != LuaValue::Type::Table || !data.Has(key)) return def;
    const LuaValue& v = data[U(key)];
    if (v.type == LuaValue::Type::Number) return (long long)v.num;
    if (v.type == LuaValue::Type::String && !v.str.empty()) return std::atoll(v.str.c_str());
    return def;
}

struct SummonChance { const char* name; int chance; };

// lua 礼包/*.lua 的随机召唤表（顺序敏感：命中第一条即停）
static const SummonChance kShenShouBaoJian[] = {
    {"超级蟾蜍",50},{"紫霞仙子",50},{"超级蝙蝠",10},{"超级蜘蛛",50},{"浪淘沙",10},
    {"青霞仙子",50},{"龙太子",50},{"范式之魂",10},{"超级海龟",50},{"范式之魂",10},
    {"春三十娘",50},{"垂云叟",10},{"超级毒蛇",50},{"颜如玉",10},{"白晶晶",50},
    {"五叶",10},{"超级飞鱼",50},{"泾河龙王",10},{"至尊小宝",50},{"牛魔王",50},
};
static const SummonChance kShenShouBaoHe[] = {
    {"超级蟾蜍",50},{"紫霞仙子",50},{"超级蝙蝠",10},{"超级蜘蛛",50},{"浪淘沙",10},
    {"青霞仙子",50},{"龙太子",50},{"范式之魂",10},{"超级海龟",50},{"范式之魂",10},
    {"春三十娘",50},{"垂云叟",10},{"超级毒蛇",50},{"颜如玉",10},{"白晶晶",50},
    {"五叶",10},{"超级飞鱼",50},{"泾河龙王",10},{"至尊小宝",50},{"牛魔王",100},
};
static const SummonChance kWuChangShenShou[] = {
    {"浪淘沙",60},{"范式之魂",60},{"垂云叟",60},{"颜如玉",60},{"五叶",100},
};
static const SummonChance kTianShuSummon[] = {
    {"剑精灵",10},{"罗刹鬼姬",50},{"雷兽",50},{"狮蝎",50},
    {"冥灵妃子",10},{"迦楼罗王",30},{"精卫",30},{"哥俩好",50},
};
static const SummonChance kLongXianWan[] = {
    {"吉祥果",50},{"天龙女",50},{"铁扇公主",50},{"九戒",100},
};
static const char* kShouHuBaoJian[] = {
    "千年灵狐","龙门水将","护山大神","女贼之灵","玉兔","守护火神","守护复活",
    "巡海夜叉","蟹将军","黄巾力士","金身罗汉","百花之灵","渔见愁","霹雳手",
    "狐不皈","避水金睛兽","火麒麟","桃花娘子","净盘使者","守护符咒",
};

struct BundleEntry { const char* name; int count; };
static const BundleEntry kLianHuaBundle[] = {
    {"九彩云龙珠",297},{"血玲珑",99},{"内丹精华",99},
};
static const BundleEntry kHighLianHuaBundle[] = {
    {"九彩云龙珠",297},{"血玲珑",99},{"内丹精华",99},
};

} // namespace

// lua 道具脚本里声明的 类别 码（1=药物 3=材料 8/10=道具 11=礼包）；
// 没脚本的道具返回 0（客户端 物品类别 里没有对应项，按默认 '道具' 显示）
int ItemScriptCategory(const std::string& name)
{
    const ItemScriptMeta* m = FindMeta(name);
    return m ? m->category : 0;
}

// lua 脚本里的 类型 码：1=加气血 2=加魔法 3=双加（条件/对象等字段见 ItemScriptMeta）
int ItemScriptType(const std::string& name)
{
    const ItemScriptMeta* m = FindMeta(name);
    return m ? m->type : 0;
}


ItemUseResult RoleUseItem(RoleInfo& role, int slotIndex)
{
    ItemUseResult out;

    const std::vector<InvSlot>& slots = Inventory::Get().Slots();
    if (slotIndex < 0 || slotIndex >= (int)slots.size())
    {
        out.msg = "该物品无法使用。";
        return out;
    }
    const InvSlot& s = slots[slotIndex];
    if (s.count <= 0)
    {
        out.msg = "该物品无法使用。";
        return out;
    }

    // 坐骑相关物品：lua scripts\item\道具\*.lua 的物品:使用
    //   召唤卡 → 角色:检测坐骑/添加坐骑；经验书/熟练丹/筋骨提气丸/亡魂草
    //   都要求“当前乘骑的坐骑”，与 lua 的 对象:取乘骑坐骑() 一致。
    const std::string itemName = s.name;
    auto consumeMountItem = [&](const std::string& msg) -> ItemUseResult {
        const int before = (int)Inventory::Get().Slots().size();
        if (!Inventory::Get().TakeAt(slotIndex, 1))
        {
            out.msg = "该物品无法使用。";
            return out;
        }
        out.code = ((int)Inventory::Get().Slots().size() < before) ? 2 : 1;
        out.msg = msg;
        return out;
    };
    auto mountRoleParams = [&](long long* rid, int* race) {
        if (rid) *rid = (long long)role.DBNum("id");
        int r = (int)role.DBNum("种族");
        if (r <= 0) r = (int)role.DataNum("种族");
        if (r < 1 || r > 4) r = 1;
        if (race) *race = r;
    };
    auto ridingMount = [&](MountStore::Mount* outMount, std::string* err) -> bool {
        long long rid = 0;
        int race = 1;
        mountRoleParams(&rid, &race);
        std::vector<MountStore::Mount> list;
        if (rid <= 0 || !MountStore::LoadAll(rid, race, list))
        {
            if (err) *err = "读取坐骑失败";
            return false;
        }
        for (const auto& m : list)
            if (m.riding)
            {
                if (outMount) *outMount = m;
                return true;
            }
        if (err) *err = "#Y请先将要操作的坐骑设置乘骑状态！";
        return false;
    };

    if (itemName.size() >= 5 && itemName.find("坐骑召唤卡") != std::string::npos)
    {
        static const char* kNum = "一二三四五六";
        int seat = 0;
        for (int i = 0; i < 6; ++i)
            if (itemName.find(std::string(1, kNum[i])) != std::string::npos)
            {
                seat = i + 1;
                break;
            }
        if (seat < 1)
        {
            out.msg = "召唤卡参数无法识别。";
            return out;
        }
        long long rid = 0;
        int race = 1;
        mountRoleParams(&rid, &race);
        std::string err;
        MountStore::Mount m;
        if (MountStore::Add(rid, race, seat, &err, &m) != 1)
        {
            out.msg = err.empty() ? "已拥有同类坐骑,无法继续获得" : err;
            return out;
        }
        return consumeMountItem("#G获得坐骑：" + m.name);
    }

    if (itemName == "坐骑经验书" || itemName == "坐骑熟练丹" ||
        itemName == "筋骨提气丸" || itemName == "亡魂草")
    {
        MountStore::Mount m;
        std::string err;
        if (!ridingMount(&m, &err))
        {
            out.msg = err;
            return out;
        }
        long long rid = 0;
        int race = 1;
        mountRoleParams(&rid, &race);
        if (itemName == "坐骑经验书")
        {
            MountStore::AddExp(rid, m.nid, 500, &err, &m);
            return consumeMountItem("#W你的坐骑#Y" + m.name + "#W增加了#R500#W点经验。");
        }
        if (itemName == "坐骑熟练丹")
        {
            MountStore::AddProficiency(rid, m.nid, 200, &err, &m);
            return consumeMountItem("#W你的坐骑#Y" + m.name + "#W增加了#R200#W点技能熟练度。");
        }
        if (itemName == "筋骨提气丸")
        {
            if (!MountStore::EnhanceInitial(rid, m.nid, &err, &m))
            {
                out.msg = err;
                return out;
            }
            return consumeMountItem("#G你的坐骑初值提升了。");
        }
        if (!MountStore::ClearSkills(rid, m.nid, &err))
        {
            out.msg = err;
            return out;
        }
        return consumeMountItem("#G已经成功清除坐骑的所有技能。");
    }


    // ---- scripts\item\召唤兽\召唤兽内丹.lua：人物使用 → 3 个内丹精华 ----
    // lua: (self.等级 or 1) <= 30 and (self.转生 or 0) == 0 and (self.点化 or 0) == 0
    //      self.数量 = self.数量 - 1；对象:添加物品 { 内丹精华*3 }
    if (itemName == "召唤兽内丹")
    {
        LuaValue itemData;
        const bool hasData = (!s.nid.empty()) && ItemStore::LoadItemData(s.nid, &itemData);
        if (!hasData || itemData.type != LuaValue::Type::Table)
            itemData = LuaValue::Tab();
        auto num = [&](const char* k, long long def) -> long long {
            if (!itemData.Has(k)) return def;
            const LuaValue& v = itemData[U(k)];
            if (v.type == LuaValue::Type::Number) return v.num;
            if (v.type == LuaValue::Type::String && !v.str.empty()) return std::atoll(v.str.c_str());
            return def;
        };
        const long long lv      = num("等级", 1);
        const long long reincarn = num("转生", 0);
        const long long dianhua = num("点化", 0);
        if (!(lv <= 30 && reincarn == 0 && dianhua == 0))
        {
            // lua 不满足条件时什么都不做
            out.msg.clear();
            return out;
        }

        // 先加 3 个内丹精华，再扣内丹；加法失败（空间不足）时不扣内丹
        const std::string addErr = Inventory::Get().AddNamed("内丹精华", 3);
        if (!addErr.empty())
        {
            out.msg = "#Y" + addErr;
            return out;
        }
        const int before = (int)Inventory::Get().Slots().size();
        if (!Inventory::Get().TakeAt(slotIndex, 1))
        {
            Inventory::Get().TakeNamed("内丹精华", 3);   // 回滚
            out.msg = "该物品无法使用。";
            return out;
        }
        out.code = ((int)Inventory::Get().Slots().size() < before) ? 2 : 1;
        out.msg = "#G获得内丹精华*3";
        return out;
    }

    // ---- 元气蛋：lua item\道具\元气蛋.lua 的 物品:使用 ----
    //   血气没满时「使用」在 lua 里不会被调（只有野怪 添加血气 到 100 才自动使用），
    //   这里是右键手动使用：未满只提示，不消耗；满了才抽奖。
    if (itemName == PetEgg::kItemName)
    {
        const long long rid  = (long long)role.DBNum("id");
        const PetEgg::Info st = PetEgg::Status(rid);
        auto failEgg = [&](const std::string& m) { out.code = 0; out.msg = m; return out; };
        if (!st.owned) return failEgg("#Y你身上没有元气蛋。");
        if (st.blood < st.max)
            return failEgg("#Y元气蛋的生命气息还没积满（" + std::to_string(st.blood) + "/" +
                        std::to_string(st.max) + "），带它去野外战斗吧。");
        // lua 物品:使用：抽奖 → 银子 10 万 + 经验 100 万 + 数量-1（蛋已被 Hatch 扣掉）
        const PetEgg::Tick t = PetEgg::Hatch(role, rid);
        Inventory::Get().ReloadFromDb();
        out.code = 2;                       // 蛋没了 → 让背包窗口整格刷新
        if (!t.reward.empty())
            out.msg = t.gotSummon ? ("#G元气蛋孵化了！你获得了召唤兽：" + t.reward)
                                  : ("#G元气蛋孵化了！你获得了" + t.reward + "×1");
        else
            out.msg = "#Y元气蛋用掉了，但这次什么都没孵出来。";
        return out;
    }

    // ---- lua 物品脚本：人物可用（对象 & 1）的专属效果 ----
    //   BattleItemTable 是战斗/药品用的粗表，很多非药品被误标成 +HP200；
    //   这里以 ItemScriptMeta.inc（直接从 lua 脚本抽）为准，先处理专属脚本。
    const ItemScriptMeta* meta = FindMeta(itemName);
    auto finish = [&](const std::string& msg) -> ItemUseResult {
        const int before = (int)Inventory::Get().Slots().size();
        if (!Inventory::Get().TakeAt(slotIndex, 1))
        {
            out.msg = "该物品无法使用。";
            return out;
        }
        out.code = ((int)Inventory::Get().Slots().size() < before) ? 2 : 1;
        out.msg = msg;
        return out;
    };
    auto fail = [&](const std::string& msg) -> ItemUseResult {
        out.code = 0;
        out.msg = msg;
        return out;
    };
    auto teleport = [&](int mapId, int tx, int ty) -> ItemUseResult {
        ItemUseResult r = finish("#Y你使用了" + itemName);
        if (r.code == 0) return r;
        r.teleportMap = mapId;
        r.teleportX   = tx;
        r.teleportY   = ty;
        return r;
    };
    auto addExp = [&](long long n) -> ItemUseResult {
        if (!RoleAddExp(role, n)) return fail("#Y 你等级已经达到上限，无法食用！");
        return finish("#G你使用了" + itemName + "，增加了" + std::to_string(n) + "点经验");
    };
    auto randomSummon = [&](const SummonChance* list, int count,
                            const char* fallback) -> ItemUseResult {
        const char* pick = fallback;
        for (int i = 0; i < count; ++i)
            if ((rand() % 100 + 1) <= list[i].chance) { pick = list[i].name; break; }
        std::string err;
        const long long rid = (long long)role.DBNum("id");
        if (SummonStore::AddNamed(rid, pick, 0, &err) <= 0)
            return fail("#Y你的召唤兽栏已满，无法获得" + std::string(pick));
        return finish("#G你获得了召唤兽：" + std::string(pick));
    };
    auto addBundle = [&](const BundleEntry* list, int count) -> ItemUseResult {
        std::vector<std::pair<std::string,int>> added;
        for (int i = 0; i < count; ++i)
        {
            const std::string err = Inventory::Get().AddNamed(list[i].name, list[i].count);
            if (!err.empty())
            {
                for (auto& a : added) Inventory::Get().TakeNamed(a.first, a.second);
                return fail("#Y" + err);
            }
            added.push_back({list[i].name, list[i].count});
        }
        return finish("#G你打开了" + itemName);
    };

    if (meta && (meta->object & 1) == 0)
    {
        // 召唤/孩子/材料类：lua 服务端也不允许人物直接使用
        out.msg = "该物品无法使用。";
        return out;
    }

    if (meta && meta->object & 1)
    {
        // ---- 坐骑召唤卡（一~六坐骑：按座位生成，重复座位拒绝） ----
        int mountSeat = 0;
        if (itemName == "一坐骑召唤卡") mountSeat = 1;
        else if (itemName == "二坐骑召唤卡") mountSeat = 2;
        else if (itemName == "三坐骑召唤卡") mountSeat = 3;
        else if (itemName == "四坐骑召唤卡") mountSeat = 4;
        else if (itemName == "五坐骑召唤卡") mountSeat = 5;
        else if (itemName == "六坐骑召唤卡") mountSeat = 6;
        if (mountSeat > 0)
        {
            const long long rid = (long long)role.DBNum("id");
            int race = (int)role.DataNum("种族");
            if (race <= 0) race = 1;
            std::string err;
            if (MountStore::Add(rid, race, mountSeat, &err) <= 0)
                return fail("#Y已拥有同类坐骑,无法继续获得");
            return finish("#Y你获得了新的坐骑");
        }

        // ---- 坐骑经验书 / 熟练丹 / 亡魂草 / 筋骨提气丸（只作用于“乘骑”中的坐骑） ----
        if (itemName == "坐骑经验书" || itemName == "坐骑熟练丹" ||
            itemName == "亡魂草" || itemName == "筋骨提气丸")
        {
            const long long rid = (long long)role.DBNum("id");
            int race = (int)role.DataNum("种族");
            if (race <= 0) race = 1;
            std::vector<MountStore::Mount> mounts;
            MountStore::LoadAll(rid, race, mounts);
            const MountStore::Mount* riding = nullptr;
            for (const auto& m : mounts) if (m.riding) { riding = &m; break; }
            if (!riding) return fail("#Y请先将要操作的坐骑设置乘骑状态！");

            std::string err;
            if (itemName == "坐骑经验书")
            {
                if (!MountStore::AddExp(rid, riding->nid, 500, &err))
                    return fail("#Y" + (err.empty() ? std::string("增加坐骑经验失败") : err));
                return finish("#W你的坐骑#Y" + riding->name + "#W增加了#R500#W点经验。");
            }
            if (itemName == "坐骑熟练丹")
            {
                if (!MountStore::AddProficiency(rid, riding->nid, 200, &err))
                    return fail("#Y" + (err.empty() ? std::string("增加坐骑熟练失败") : err));
                return finish("#W你的坐骑#Y" + riding->name + "#W增加了#R200#W点技能熟练度。");
            }
            if (itemName == "亡魂草")
            {
                if (!MountStore::ClearSkills(rid, riding->nid, &err))
                    return fail("#Y" + (err.empty() ? std::string("清除坐骑技能失败") : err));
                return finish("已经成功清除坐骑的所有技能。");
            }
            if (itemName == "筋骨提气丸")
            {
                if (!MountStore::EnhanceInitial(rid, riding->nid, &err))
                    return fail("#Y" + (err.empty() ? std::string("提升坐骑初值失败") : err));
                return finish("#Y你的坐骑初值提升了");
            }
        }

        // ---- 经验丹（人参果/人参果王/超级人参果王/测试人参果王） ----
        if (itemName == "人参果")      return addExp(150000);
        if (itemName == "人参果王")    return addExp(1888888);
        if (itemName == "超级人参果王")return addExp(18000000);
        if (itemName == "测试人参果王")return addExp(99999999);

        // ---- 法术熟练（蟠桃/蟠桃王/大米饭；lua 随机挑一个未满技能 +N） ----
        long long profAdd = 0;
        if (itemName == "蟠桃")   profAdd = 60;
        if (itemName == "蟠桃王") profAdd = 666;
        if (itemName == "大米饭") profAdd = 25000;
        if (profAdd > 0)
        {
            std::vector<SkillStore::Skill> skills;
            const long long rid = (long long)role.DBNum("id");
            if (!SkillStore::LoadAll(rid, skills) || skills.empty())
                return fail("#Y你还没有学会法术。");
            static const char* kNoProf[] = {
                "银索金铃","将军令","大势锤","七宝玲珑塔","黑龙珠","幽冥鬼手",
                "大手印","绝情鞭","情网","宝莲灯","金箍儿","锦襕袈裟",
                "白骨爪","化蝶"
            };
            const long long cap = SkillStore::ProfCap((int)role.DBNum("转生"));
            std::vector<int> eligible;
            for (int i = 0; i < (int)skills.size(); ++i)
            {
                bool skip = false;
                for (const char* n : kNoProf)
                    if (skills[i].name == n) { skip = true; break; }
                if (!skip && skills[i].prof < cap) eligible.push_back(i);
            }
            if (eligible.empty())
                return fail("#Y你的所有法术熟练度已经达到上限！");
            const int idx = eligible[rand() % eligible.size()];
            const std::string skillName = skills[idx].name;
            const long long after = SkillStore::AddProficiency(rid, skillName, profAdd, cap);
            if (after < 0) return fail("#Y增加法术熟练度失败。");
            return finish("#W你的法术#Y" + skillName + "#W增加了#R" +
                          std::to_string(profAdd) + "#W点熟练度。");
        }

        // ---- 清盈果：+50 体力（lua 物品脚本；表里误标成 +200 气血） ----
        if (itemName == "清盈果")
        {
            long long cap = role.DataNum("体力上限");
            if (cap <= 0) cap = 90;
            long long cur = role.DataNum("体力");
            cur = std::min(cap, cur + 50);
            role.data.Set(U("体力"), LuaValue::Num(cur));
            return finish("#Y你恢复了50点体力！");
        }

        // ---- 星梦石：按物品 参数 扣 5 点属性到潜力；超级星梦石：人物全洗点 ----
        if (itemName == "星梦石")
        {
            LuaValue data;
            std::string attr;
            if (!s.nid.empty() && ItemStore::LoadItemData(s.nid, &data) &&
                data.type == LuaValue::Type::Table && data.Has("参数"))
            {
                const LuaValue& p = data["参数"];
                if (p.type == LuaValue::Type::String) attr = p.str;
            }
            if (attr.empty())
            {
                static const char* kAttrs[4] = { "根骨", "灵性", "力量", "敏捷" };
                attr = kAttrs[rand() % 4];
                if (data.type != LuaValue::Type::Table) data = LuaValue::Tab();
                data.Set("参数", LuaValue::Str(attr));
                if (!s.nid.empty()) ItemStore::UpdateData(s.nid, data);
            }
            std::string err;
            if (!RoleReduceAttribute(role, attr, &err))
                return fail("#Y" + (err.empty() ? std::string("你没有可扣的属性点了") : err));
            return finish("#Y洗点成功,你的" + attr + "减少了5点");
        }
        if (itemName == "超级星梦石")
        {
            // lua 接口:人物洗点 先检查装备；背包位置 257..268 是已穿戴装备
            for (const auto& it : Inventory::Get().Slots())
                if (it.pos >= 257 && it.pos <= 268 && it.count > 0)
                    return fail("#Y请先卸下人物装备！");
            std::string err;
            if (!RoleResetAllAttributes(role, &err))
                return fail("#Y" + (err.empty() ? std::string("人物洗点失败") : err));
            return finish("#Y人物洗点成功，属性点已全部返还");
        }

        // ---- 清理型道具 ----
        if (itemName == "百里香")
        {
            if (TaskBuff::Remaining((long long)role.DBNum("id"), "摄妖香") <= 0)
                return fail("#Y当前身上没有摄妖香状态");
            std::string err;
            if (!TaskBuff::Clear((long long)role.DBNum("id"), "摄妖香", &err))
                return fail("#Y" + err);
            return finish("#Y你解除了摄妖香的效果");
        }
        if (itemName == "还原丹" || itemName == "还我漂漂丹")
        {
            if (TaskBuff::Remaining((long long)role.DBNum("id"), "变身卡") <= 0)
                return fail(itemName == "还原丹"
                    ? "#Y当前身上没有变身卡状态"
                    : "#Y你并没有使用变身卡");
            std::string err;
            if (!TaskBuff::Clear((long long)role.DBNum("id"), "变身卡", &err))
                return fail("#Y" + err);
            return finish("#Y你解除了变身卡的效果");
        }

        // ---- 灵兽蛋：lua item/道具/灵兽蛋.lua 使用(对象) ----
        //   取任务 灵兽降世；有 孵蛋成功 才孵化：删任务 + 添加坐骑(参数)；否则提示
        if (itemName == "灵兽蛋")
        {
            long long rid = 0;
            int race = 1;
            mountRoleParams(&rid, &race);
            int seat = 1;
            LuaValue data;
            if (!s.nid.empty() && ItemStore::LoadItemData(s.nid, &data))
                seat = (int)ItemParamNum(data, "参数", 1);
            if (seat < 1 || seat > 6) seat = 1;
            if (!QuestStore::HasQuest(rid, "灵兽降世"))
                return fail("#Y这似乎是颗坏蛋....");
            LuaValue q;
            if (!QuestStore::ReadData(rid, "灵兽降世", &q) || !q.Has(U("孵蛋成功")))
                return fail("#Y这颗蛋还不到出世的时候！");
            std::string err;
            MountStore::Mount m;
            if (MountStore::Add(rid, race, seat, &err, &m) != 1)
                return fail("#Y" + (err.empty() ? std::string("已拥有同类坐骑,无法继续获得") : err));
            QuestStore::DeleteQuest(rid, "灵兽降世");
            return finish("#G灵兽降世，" + m.name + "成为了你的坐骑！");
        }

        // ---- 银票：参数=银两（默认 100 万） ----
        if (itemName == "银票")
        {
            LuaValue data;
            long long amount = 1000000;
            if (!s.nid.empty() && ItemStore::LoadItemData(s.nid, &data))
                amount = ItemParamNum(data, "参数", amount);
            if (!AddSilver(role, amount)) return fail("#Y增加银子失败。");
            return finish("#Y增加了" + std::to_string(amount) + "两银子");
        }

        // ---- 仙玉卡 / 点卡 ----
        long long xianyu = 0;
        if (itemName == "10点仙玉卡")   xianyu = 10;
        else if (itemName == "50点仙玉卡")  xianyu = 50;
        else if (itemName == "100点仙玉卡") xianyu = 100;
        else if (itemName == "200点仙玉卡") xianyu = 200;
        else if (itemName == "1000点仙玉卡")xianyu = 1000;
        else if (itemName == "5000点仙玉卡")xianyu = 5000;
        else if (itemName == "仙玉卡")      xianyu = 1000;
        else if (itemName == "点卡")        xianyu = 10000;
        if (xianyu > 0)
        {
            if (!AddXianYu(role, xianyu)) return fail("#Y增加仙玉失败。");
            return finish("#Y增加了" + std::to_string(xianyu) + "点仙玉");
        }

        // ---- 随机变色丹 → 变色丹 ----
        if (itemName == "随机变色丹")
        {
            const std::string err = Inventory::Get().AddNamed("变色丹", 1);
            if (!err.empty()) return fail("#Y" + err);
            return finish("#G你获得了变色丹");
        }

        // ---- 炼化礼包 / 高级炼化礼包（固定三件） ----
        if (itemName == "炼化礼包")
            return addBundle(kLianHuaBundle, (int)(sizeof(kLianHuaBundle)/sizeof(kLianHuaBundle[0])));
        if (itemName == "高级炼化礼包")
            return addBundle(kHighLianHuaBundle, (int)(sizeof(kHighLianHuaBundle)/sizeof(kHighLianHuaBundle[0])));

        // ---- 随机召唤礼包 ----
        if (itemName == "神兽宝鉴")
            return randomSummon(kShenShouBaoJian,
                (int)(sizeof(kShenShouBaoJian)/sizeof(kShenShouBaoJian[0])), "超级毒蛇");
        if (itemName == "随机神兽宝盒")
            return randomSummon(kShenShouBaoHe,
                (int)(sizeof(kShenShouBaoHe)/sizeof(kShenShouBaoHe[0])), "超级毒蛇");
        if (itemName == "随机五常神兽宝盒")
            return randomSummon(kWuChangShenShou,
                (int)(sizeof(kWuChangShenShou)/sizeof(kWuChangShenShou[0])), "猴精");
        if (itemName == "随机天书召唤兽")
            return randomSummon(kTianShuSummon,
                (int)(sizeof(kTianShuSummon)/sizeof(kTianShuSummon[0])), "狮蝎");
        if (itemName == "龙涎丸宝卷")
            return randomSummon(kLongXianWan,
                (int)(sizeof(kLongXianWan)/sizeof(kLongXianWan[0])), "猴精");
        if (itemName == "守护宝鉴")
        {
            const int n = (int)(sizeof(kShouHuBaoJian)/sizeof(kShouHuBaoJian[0]));
            const char* pick = kShouHuBaoJian[rand() % n];
            std::string err;
            if (SummonStore::AddNamed((long long)role.DBNum("id"), pick, 0, &err) <= 0)
                return fail("#Y你的召唤兽栏已满，无法获得" + std::string(pick));
            return finish("#G你获得了召唤兽：" + std::string(pick));
        }

        // ---- 固定传送符（lua 对象:切换地图(id,x,y)） ----
        if (itemName == "三界符")      return teleport(1122, 33, 55);
        if (itemName == "宝象遁行符")  return teleport(101529, 88, 86);
        if (itemName == "鬼狱灵反符")  return teleport(1124, 18, 16);
        if (itemName == "灵兽天行符")  return teleport(101349, 114, 86);

        // ---- 任我行：有 地图/坐标 数据就传送，否则按 道具/任我行.lua 给称谓 ----
        if (itemName == "任我行")
        {
            LuaValue data;
            int mapId = 0, px = 0, py = 0;
            if (!s.nid.empty() && ItemStore::LoadItemData(s.nid, &data) &&
                data.type == LuaValue::Type::Table)
            {
                if (data.Has("地图") && data["地图"].type == LuaValue::Type::Table &&
                    data["地图"].Has("id"))
                    mapId = (int)ItemParamNum(data["地图"], "id", 0);
                if (data.Has("坐标") && data["坐标"].type == LuaValue::Type::Table)
                {
                    px = (int)ItemParamNum(data["坐标"], "X", 0);
                    py = (int)ItemParamNum(data["坐标"], "Y", 0);
                }
            }
            if (mapId > 0 && px > 0 && py > 0) return teleport(mapId, px, py);
            bool isNew = false;
            std::string err;
            AddTitle(role, "任我行", &isNew, &err);
            return finish(isNew ? "#Y恭喜你获得了一个新的称谓：任我行"
                                : "#Y你已经拥有称谓：任我行");
        }
    }

    // 优先按「物品」表里的真实名字取效果（同 id 多名字：默认/香草，名字才准）
    const BattleItemDef* d = s.name.empty() ? nullptr : BattleItemByName(s.name.c_str());
    if (!d) d = BattleItemById(s.itemId);

    // lua 药物脚本：类别=1，类型位段 1=气血 2=魔法 3=双加
    if (meta && meta->category == 1 && meta->type != 0)
    {
        const bool useHp = (meta->type & 1) != 0;
        const bool useMp = (meta->type & 2) != 0;
        const long long curHp  = role.DataNum("气血");
        const long long maxHp  = role.DataNum("最大气血");
        const long long curMp  = role.DataNum("魔法");
        const long long maxMp  = role.DataNum("最大魔法");
        const bool fullHp = (maxHp > 0 && curHp >= maxHp);
        const bool fullMp = (maxMp > 0 && curMp >= maxMp);

        if (useHp && useMp && fullHp && fullMp) return fail("#Y你已经满状态！");
        if (useHp && !useMp && fullHp)          return fail("#Y你已经满血！");
        if (useMp && !useHp && fullMp)          return fail("#Y你已经满魔！");

        long long addHp = 0, addMp = 0;
        if (useHp) addHp = meta->percent ? (long long)((double)maxHp * meta->value + 0.5)
                                         : (long long)meta->value;
        if (useMp) addMp = meta->percent ? (long long)((double)maxMp * meta->value + 0.5)
                                         : (long long)meta->value;
        if (addHp <= 0 && addMp <= 0) return fail("#Y该物品无法使用。");

        long long newHp = std::min(maxHp > 0 ? maxHp : curHp + addHp, curHp + addHp);
        long long newMp = std::min(maxMp > 0 ? maxMp : curMp + addMp, curMp + addMp);
        role.data.Set(U("气血"), LuaValue::Num(newHp));
        role.data.Set(U("魔法"), LuaValue::Num(newMp));

        const int before = (int)Inventory::Get().Slots().size();
        if (!Inventory::Get().TakeAt(slotIndex, 1))
        {
            role.data.Set(U("气血"), LuaValue::Num(curHp));
            role.data.Set(U("魔法"), LuaValue::Num(curMp));
            out.msg = "该物品无法使用。";
            return out;
        }
        out.code  = ((int)Inventory::Get().Slots().size() < before) ? 2 : 1;
        out.kind  = (useHp && useMp) ? 3 : (useHp ? 1 : 2);
        out.value = newHp - curHp;
        out.valueMp = newMp - curMp;
        return out;
    }

    // 没有 lua 脚本元数据的旧物品：仍走 BattleItemDef
    if (!d) d = BattleItemByName(itemName.c_str());
    if (meta && meta->category != 1)
    {
        // 材料/召唤兽/孩子/普通道具：脚本不是药品，不能套 +HP200
        out.msg = "该物品无法使用。";
        return out;
    }

    // 服务端口径：item.人物是否可用 才走 物品:使用；专属脚本/无药效 一律“无法使用”。
    // （药品脚本里 加血/加蓝 两类效果就是 BattleItemDef 的 kind 1/2 + value）
    if (!d || d->kind == 0 || d->custom || !d->hero)
    {
        out.msg = "该物品无法使用。";
        return out;
    }

    const char* curKey   = nullptr;
    const char* maxKey   = nullptr;
    const char* fullMsg  = nullptr;
    switch (d->kind)
    {
    case 1: curKey = "气血"; maxKey = "最大气血"; fullMsg = "你已经满血！"; break;
    case 2: curKey = "魔法"; maxKey = "最大魔法"; fullMsg = "你已经满魔！"; break;
    default:
        out.msg = "该物品无法使用。";
        return out;
    }

    const long long cur = role.DataNum(curKey);
    const long long max = role.DataNum(maxKey);
    if (max > 0 && cur >= max)          // lua: 判断是否满血 → 提示，不扣数量
    {
        out.msg = fullMsg;
        return out;
    }

    // 效果值：lua 药品脚本写死 100/400/1000…；表里少数写成 "+HP35%"（百分比，如 地狱灵芝）
    long long add = d->value;
    if (add <= 0)
    {
        out.msg = "该物品无法使用。";
        return out;
    }
    if (d->desc && std::strchr(d->desc, '%') && max > 0)
        add = (long long)((double)max * (double)d->value / 100.0 + 0.5);

    long long now = cur + add;
    if (max > 0 && now > max) now = max;      // 增减气血 的封顶口径
    role.data.Set(U(curKey), LuaValue::Num(now));

    // lua 药品脚本最后一步：self.数量 = self.数量 - 1（数量<=0 → 删除该行）
    const int before = (int)slots.size();
    if (!Inventory::Get().TakeAt(slotIndex, 1))
    {
        role.data.Set(U(curKey), LuaValue::Num(cur));   // 回滚
        out.msg = "该物品无法使用。";
        return out;
    }

    out.code  = ((int)Inventory::Get().Slots().size() < before) ? 2 : 1;
    out.kind  = d->kind;
    out.value = now - cur;
    return out;
}
