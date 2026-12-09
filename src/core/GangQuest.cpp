#include "core/GangQuest.hpp"

#include <cmath>
#include <cstdlib>
#include <ctime>

#include "core/ActivityLimit.hpp"
#include "core/DatabaseInit.hpp"
#include "core/ItemStore.hpp"
#include "core/MoneySignal.hpp"
#include "core/QuestStore.hpp"
#include "core/RewardPool.hpp"
#include "core/RoleGrowth.hpp"
#include "core/SummonStore.hpp"
#include "core/TaskDaily.hpp"
#include "core/TaskReward.hpp"
#include "core/GangStore.hpp"
#include "core/MapNameTable.hpp"
#include "core/RandomName.hpp"
#include "SQLiteDB.h"
#include "utils.hpp"

namespace
{

const char* const kWeed  = "锄头";
const char* const kOrder = "订单";
const char* const kDebt  = "帮派欠银";

const char* const kPosMedicine[] = {
    "灵芝","佛手","香叶","九转龙涎香","天龙水","鬼切草","羊脂仙露","旋复花","曼佗罗花",
    "仙狐涎","白药","和合散","大还丹","黑玉断续膏","金创药","丹桂丸","归神散",
    "风水混元丹","羚羊角","紫石英","百兽灵丸","定神香"
};
const char* const kPosPet[]   = { "夜叉","猪怪","小妖","牛妖" };
const char* const kPosMan[]   = { "药店老板","龙天兵","酒店老板" };
const char* const kPosOrder[] = { "广源酒馆","三才酒馆","长寿酒馆","傲来国酒馆" };
const char* const kPosWild[]  = { "龙窟三层","龙窟四层","凤巢三层","凤巢四层" };
const char* const kPosPlant[] = { "青灵草","血色茶花","千年寒冰" };

// lua _详情（下标从 1 起，这里整体前移一位）
const char* const kDetail[14] = {
    "",
    "帮中药材储量告急,去帮总管找#G%s#W来#46(当前第#R%s#W次，剩余#R%d#W分钟)",
    "在帮派内完成#G%s#W次清理杂草(当前第#R%s#W次，剩余#R%d#W分钟)",
    "帮里需要一批看门的召唤兽,你去给我抓一只#G%s#W来!(当前第#R%s#W次，剩余#R%d#W分钟)",
    "去长安,洛阳,傲来,长寿的#G%s#W打听一下酒价,看谁愿意接收订单(当前第#R%s#W次，剩余#R%d#W分钟)",
    "去找#G%s#W拿回他欠我们帮的银子。(当前第#R%s#W次，剩余#R%d#W分钟)",
    "帮里的人员名单被叛徒放到锦盒里准备送给斧头帮,被#G%s#W截获了,去把锦盒拿回来#51(当前第#R%s#W次，剩余#R%d#W分钟)",
    "去#G%s#W解决骚扰路人的妖怪#54(当前第#R%s#W次，剩余#R%d#W分钟)",
    "前往天宫寻找#G%s#W看他能不能找到武官确切的位置(当前第#R%s#W次，剩余#R%d#W分钟)",
    "近日帮内种植的灵植大规模枯萎,务必要找到#G%s#W,才可以救活灵植(当前第#R%s#W次，剩余#R%d#W分钟)",
    "由于你长期对帮派做出贡献，意外的收到了一条神秘任务#89(当前第#R%s#W次，剩余#R%d#W分钟)",
    "已查明武官位置,前往#G%s#W(当前第#R%s#W次，剩余#R%d#W分钟)",
    "已经把订单提交了,回去找#G%s#W交付任务吧(当前第#R%s#W次，剩余#R%d#W分钟)",
    "已收回了欠银,回去找#G%s#W交付任务吧(当前第#R%s#W次，剩余#R%d#W分钟)",
};

long long RoleLevel(const RoleInfo& r)
{
    long long lv = r.DataNumDefault("等级", 0);
    if (lv <= 0) lv = r.DBNum("等级");
    return lv > 0 ? lv : 1;
}

int RoleRebirth(const RoleInfo& r)
{
    return (int)r.DataNumDefault("转生", 0);
}

bool GetNum(const LuaValue& q, const char* key, long long* out)
{
    if (q.type != LuaValue::Type::Table || !q.Has(U(key))) return false;
    const LuaValue& v = q[U(key)];
    if (v.type != LuaValue::Type::Number) return false;
    if (out) *out = v.num;
    return true;
}

std::string GetStr(const LuaValue& q, const char* key)
{
    if (q.type != LuaValue::Type::Table || !q.Has(U(key))) return std::string();
    const LuaValue& v = q[U(key)];
    if (v.type != LuaValue::Type::String) return std::string();
    return v.str;
}

// lua 计算成就(等级,分类)
long long AchieveOf(long long level, int cat)
{
    static const long long kBase[11] = { 0, 20, 25, 30, 25, 30, 35, 35, 35, 30, 100 };
    double bonus = 0.0;
    if (level >= 30 && level <= 70)       bonus = 0.5;
    else if (level >= 71 && level <= 100) bonus = 1.0;
    else if (level >= 101 && level <= 140) bonus = 1.0;
    else if (level >= 141 && level <= 180) bonus = 1.0;
    if (cat < 1 || cat > 10) return 0;
    return kBase[cat] + (long long)std::floor(bonus * (double)level);
}

// 帮派成就（数据.帮派数据.帮派成就）直接加
void AddGangAchievement(RoleInfo& role, long long n)
{
    if (n <= 0) return;
    if (role.data.type != LuaValue::Type::Table) role.data = LuaValue::Tab();
    if (!role.data.Has(U("帮派数据")))
        role.data.Set(U("帮派数据"), LuaValue::Tab());
    LuaValue& gd = role.data[U("帮派数据")];
    if (gd.type != LuaValue::Type::Table) gd = LuaValue::Tab();
    long long cur = 0;
    if (gd.Has(U("帮派成就")) && gd[U("帮派成就")].type == LuaValue::Type::Number)
        cur = gd[U("帮派成就")].num;
    gd.Set(U("帮派成就"), LuaValue::Num(cur + n));
}

int Rand(int maxInclusive)
{
    if (maxInclusive <= 0) return 0;
    return rand() % maxInclusive + 1;
}

int RandRange(int lo, int hi)
{
    if (hi <= lo) return lo;
    return lo + rand() % (hi - lo + 1);
}

}   // namespace

namespace GangQuest
{

const char* const kQuest = "日常_帮派任务";

int Counter(const RoleInfo& role)
{
    const TaskDaily::Def* d = TaskDaily::Find(kQuest);
    if (d) return TaskDaily::Counter(role, *d);
    return (int)role.DataNumDefault("帮派次数", 0);
}

bool Load(long long roleId, State& s)
{
    s = State();
    LuaValue q;
    if (!QuestStore::ReadData(roleId, kQuest, &q)) return false;
    if (q.type != LuaValue::Type::Table) return false;
    s.has = true;
    long long cat = 0;
    if (GetNum(q, "分类", &cat)) s.cat = (int)cat;
    GetNum(q, "位置", &s.pos);
    s.posText = GetStr(q, "位置");
    s.spec    = GetStr(q, "指定NPC");
    GetNum(q, "时间", &s.expire);
    return true;
}

std::string DetailText(long long roleId)
{
    State s;
    if (!Load(roleId, s) || !s.has) return std::string();

    RoleInfo role;
    if (!LoadRole(roleId, role)) return std::string();
    const int count = Counter(role);
    const long long now = (long long)std::time(nullptr);
    long long leftMin = s.expire > 0 ? (s.expire - now) / 60 : 0;
    if (leftMin < 0) leftMin = 0;

    char buf[512];
    // 分类 8：武官位置查出来以后换 11 号文案
    if (s.cat == 8 && s.posText != "千里眼" && !s.posText.empty())
    {
        snprintf(buf, sizeof buf, kDetail[11], s.posText.c_str(), std::to_string(count).c_str(),
                 (int)leftMin);
        return buf;
    }
    // 分类 4：订单交给指定酒馆后换 12 号文案
    if (s.cat == 4 && s.spec == "帮派总管")
    {
        snprintf(buf, sizeof buf, kDetail[12], s.posText.c_str(), std::to_string(count).c_str(),
                 (int)leftMin);
        return buf;
    }
    // 分类 5：拿到银票后换 13 号文案
    if (s.cat == 5 && s.posText == "帮派总管")
    {
        snprintf(buf, sizeof buf, kDetail[13], s.posText.c_str(), std::to_string(count).c_str(),
                 (int)leftMin);
        return buf;
    }
    if (s.cat < 1 || s.cat > 10) return std::string();

    const std::string pos = !s.posText.empty() ? s.posText : std::to_string(s.pos);
    snprintf(buf, sizeof buf, kDetail[s.cat], pos.c_str(), std::to_string(count).c_str(),
             (int)leftMin);
    return buf;
}

StartResult Start(RoleInfo& role, long long roleId, std::string* msg)
{
    auto setMsg = [&](const std::string& m) { if (msg) *msg = m; };

    State s;
    if (Load(roleId, s) && s.has)
    {
        setMsg("你身上有尚未完成的任务！");
        return START_HAS_QUEST;
    }
    const long long lv = RoleLevel(role);
    const int rebirth = RoleRebirth(role);
    if (lv < 30)
    {
        setMsg("你的等级太低了,30级以后再来吧。");
        return START_LOW_LEVEL;
    }
    const int used = ActivityUsed(role, "帮派任务");
    if (used >= 30)
    {
        setMsg("你做的够多了,明天再来吧");
        return START_DAILY_LIMIT;
    }

    // ---- 分类骰子（lua NPC:领取帮派任务）----
    const int count = Counter(role);           // 领取时看的是「上一次」的次数
    const bool highLv = (lv >= 70 || rebirth >= 1);
    int cat = 0;
    if (count <= 1)
    {
        cat = Rand(3);
    }
    else if (count == 2)
    {
        cat = highLv ? 8 : Rand(3);
    }
    else if (count > 2 && count < 6)
    {
        if (count == 4 && Rand(100) <= 25 && highLv && used <= 30) cat = Rand(10);
        else                                                      cat = Rand(6);
    }
    else if (count > 5)
    {
        if (count == 9 && Rand(100) <= 25 && highLv && used <= 30) cat = Rand(10);
        else                                                      cat = RandRange(4, 9);
    }

    LuaValue q = LuaValue::Tab();
    q.Set(U("分类"), LuaValue::Num(cat));
    const long long expire = (long long)std::time(nullptr) + 30 * 60;
    q.Set(U("时间"), LuaValue::Num(expire));

    std::string posText;
    switch (cat)
    {
    case 1: posText = kPosMedicine[rand() % (sizeof(kPosMedicine) / sizeof(char*))]; break;
    case 2:
        q.Set(U("位置"), LuaValue::Num(3));
        ItemStore::AddNamed(roleId, kWeed, 1);
        break;
    case 3: posText = kPosPet[rand() % (sizeof(kPosPet) / sizeof(char*))]; break;
    case 4:
        ItemStore::AddNamed(roleId, kOrder, 1);
        posText = "酒店老板";
        q.Set(U("指定NPC"), LuaValue::Str(
            kPosOrder[rand() % (sizeof(kPosOrder) / sizeof(char*))]));
        break;
    case 5: posText = kPosMan[rand() % (sizeof(kPosMan) / sizeof(char*))]; break;
    case 6: posText = "无名侠女"; break;
    case 7: posText = kPosWild[rand() % (sizeof(kPosWild) / sizeof(char*))]; break;
    case 8: posText = "千里眼"; break;
    case 9: posText = kPosPlant[rand() % (sizeof(kPosPlant) / sizeof(char*))]; break;
    case 10: break;                       // 神秘任务没有位置
    default: break;
    }
    if (!posText.empty()) q.Set(U("位置"), LuaValue::Str(posText));

    if (!QuestStore::AddQuest(roleId, kQuest))
    {
        setMsg("接取帮派任务失败（任务写入出错）");
        return START_ADD_FAIL;
    }
    if (!QuestStore::WriteData(roleId, kQuest, q))
    {
        setMsg("接取帮派任务失败（任务数据写入出错）");
        return START_ADD_FAIL;
    }

    // 帮派次数 +1（>10 回 1）
    int bumped = 1;
    if (const TaskDaily::Def* d = TaskDaily::Find(kQuest)) bumped = TaskDaily::Bump(role, *d);
    RoleSaveData(role, nullptr);
    ActivityBump(role, "帮派任务");

    Log("[GANGQ] 接取 分类%d 位置=%s 次数=%d 活动次数=%d\n",
        cat, posText.c_str(), bumped, ActivityUsed(role, "帮派任务"));
    if (msg)
    {
        // lua _最后对话[分类]
        static const char* kAccept[11] = {
            "",
            "帮中的药材已经不多了,你帮我找些#G%s#W来#46",
            "帮里很久没有清理杂草了,我给你一把锄头,你到帮里清理一下杂章#32",
            "帮里需要一批看门的召唤兽,你去给我抓一只#G%s#W来!",
            "最近帮里要订一批酒,你去长安,洛阳,傲来,长寿的酒店老板打听一下价格去,看看要不要订酒#23",
            "#G%s#W欠我们帮的银子还没有还,你去顺便要—下。",
            "帮里的人员名单被叛徒放到锦盒里准备送给斧头帮,被#G无名侠女#W截获了,你去把锦盒拿回来#51",
            "听说#G%s#W经常有骚扰路人的妖怪#54,你去把它们干掉#54",
            "听说今日有一武官#G%s#W时常欺压民众#78,你去找千里眼问问他所在何处,然后把他解决了吧",
            "近日帮中种植的一些灵植总是无缘无故的枯萎,据说#G%s#W可以改善灵植的生长环境,你去帮我找个来",
            "由于你长期对帮派做出贡献，意外的收到了一条神秘任务#89",
        };
        char buf[512];
        snprintf(buf, sizeof buf, kAccept[cat], posText.c_str());
        *msg = buf;
    }
    return START_OK;
}

bool Cancel(RoleInfo& role, long long roleId, std::string* msg)
{
    State s;
    if (!Load(roleId, s) || !s.has)
    {
        if (msg) *msg = "你身上没有帮派任务。";
        return false;
    }
    // lua 任务取消：删除指定物品 锄头 / 订单
    {
        std::vector<DbItem> bag;
        if (ItemStore::LoadBag(roleId, bag))
            for (const auto& it : bag)
                if (it.name == kWeed || it.name == kOrder) ItemStore::Delete(it.nid);
    }
    QuestStore::DeleteQuest(roleId, kQuest);
    Log("[GANGQ] 取消 分类%d\n", s.cat);
    if (msg) *msg = "#Y帮派任务已取消。";
    return true;
}

RewardPreview Preview(const RoleInfo& role, int cat, int count, int used)
{
    RewardPreview r;
    const long long lv = RoleLevel(role);
    r.silver = lv * 120 + (long long)count * 2000;
    r.exp = (long long)std::floor(
        (double)(lv * 1000 + 10000) * (1.0 + (double)count / 10.0) * 2.0);
    if (used > 30)
    {
        r.exp /= 2;
        r.silver = 0;
        r.drop = false;
    }
    if (cat == 10)
    {
        r.exp *= 10;
        r.silver *= 10;
        r.drop = true;
    }
    r.achievement = AchieveOf(lv, cat);
    r.pool = (count == 10) ? 1001 : 1002;
    return r;
}

bool Complete(RoleInfo& role, long long roleId, std::string* msg,
              std::vector<std::string>* outPopups)
{
    State s;
    if (!Load(roleId, s) || !s.has)
    {
        if (msg) *msg = "你身上没有帮派任务。";
        return false;
    }
    // lua 任务:完成：删除指定物品('帮派欠银') + 删除任务 + 掉落包
    {
        std::vector<DbItem> bag;
        if (ItemStore::LoadBag(roleId, bag))
            for (const auto& it : bag)
                if (it.name == kDebt) ItemStore::Delete(it.nid);
    }
    QuestStore::DeleteQuest(roleId, kQuest);

    const int count = Counter(role);
    const int used  = ActivityUsed(role, "帮派任务");
    const RewardPreview r = Preview(role, s.cat, count, used);

    if (r.silver > 0 && TaskReward::AddSilver(roleId, r.silver))
    {
        // lua 添加银子 → '#Y你获得了#R<n>#Y两银子'
        if (outPopups)
        {
            char b[96];
            std::snprintf(b, sizeof b, "#Y你获得了#R%lld#Y两银子", r.silver);
            outPopups->push_back(b);
        }
    }
    if (r.exp > 0)
    {
        const bool expOk = RoleAddExp(role, r.exp);
        RoleSaveData(role, nullptr);
        // lua 添加经验 → '#Y你获得了#R<n>#Y点经验'（到上限不弹）
        if (expOk && outPopups)
        {
            char b[96];
            std::snprintf(b, sizeof b, "#Y你获得了#R%lld#Y点经验", r.exp);
            outPopups->push_back(b);
        }
    }
    AddGangAchievement(role, r.achievement);
    // lua 添加帮派成就 → '#Y你获得了#R<n>#Y点帮派成就'
    if (r.achievement > 0 && outPopups)
    {
        char b[96];
        std::snprintf(b, sizeof b, "#Y你获得了#R%lld#Y点帮派成就", r.achievement);
        outPopups->push_back(b);
    }
    if (role.HasData()) RoleSaveData(role, nullptr);
    GangStore::AddConstruction(role, 50);

    std::string dropName;
    int dropQty = 0;
    if (r.drop)
        RewardPool::Grant(roleId, r.pool, RoleLevel(role), RoleRebirth(role),
                          &dropName, &dropQty);
    // lua 添加物品 → 数量>1 '名称*数量'，否则 '名称'
    if (!dropName.empty() && outPopups)
    {
        char b[256];
        if (dropQty > 1)
            std::snprintf(b, sizeof b, "#Y你获得了#G%s*%d", dropName.c_str(), dropQty);
        else
            std::snprintf(b, sizeof b, "#Y你获得了#G%s", dropName.c_str());
        outPopups->push_back(b);
    }

    char buf[512];
    if (dropName.empty())
        snprintf(buf, sizeof buf, "#G帮派任务完成！#W银子 %lld、经验 %lld、帮派成就 %lld、"
                 "帮派建设 +50。", r.silver, r.exp, r.achievement);
    else
        snprintf(buf, sizeof buf, "#G帮派任务完成！#W银子 %lld、经验 %lld、帮派成就 %lld、"
                 "帮派建设 +50，另得#Y%s#W×%d。",
                 r.silver, r.exp, r.achievement, dropName.c_str(), dropQty);
    Log("[GANGQ] 完成 分类%d 次数%d 银子%lld 经验%lld 成就%lld 池%d → %s\n",
        s.cat, count, r.silver, r.exp, r.achievement, r.pool,
        dropName.empty() ? "无" : dropName.c_str());
    if (msg) *msg = buf;
    return true;
}

bool OnNpcGive(RoleInfo& role, long long roleId, const std::string& npcName,
               const std::string& itemName, int qty, std::string* msg)
{
    if (npcName != "帮派总管" || qty <= 0) return false;
    State s;
    if (!Load(roleId, s) || !s.has) return false;
    if (s.cat != 1 && s.cat != 9) return false;
    if (itemName != s.posText)
    {
        if (msg) *msg = "你给我什么东西？";
        return false;
    }
    std::string done;
    Complete(role, roleId, &done);
    if (msg) *msg = "#G做的不错,这是你的奖励";
    return true;
}

bool OnNpcTalk(RoleInfo& role, long long roleId, const std::string& npcName,
               const std::string& mapName, std::string* talk, int* battleCat)
{
    State s;
    if (!Load(roleId, s) || !s.has) return false;

    // 分类 4：把订单交给 指定NPC 那张图里的 酒店老板 / 郭三才
    if (s.cat == 4 && s.spec != "帮派总管" && mapName == s.spec)
    {
        if (npcName == "酒店老板" || npcName == "郭三才")
        {
            std::vector<DbItem> bag;
            if (ItemStore::LoadBag(roleId, bag))
                for (const auto& it : bag)
                    if (it.name == kOrder) ItemStore::Delete(it.nid);
            LuaValue q;
            if (QuestStore::ReadData(roleId, kQuest, &q))
            {
                q.Set(U("指定NPC"), LuaValue::Str("帮派总管"));
                QuestStore::WriteData(roleId, kQuest, q);
            }
            if (talk) *talk = "你的订单我收下了,马上给你们送过去#32";
            Log("[GANGQ] 分类4 订单交给 %s（%s）\n", npcName.c_str(), mapName.c_str());
            return true;
        }
    }

    // 分类 5：指定 NPC 在指定地图 → 收债（lua 99% 进战斗，这里先只推进「直接给银票」）
    if (s.cat == 5 && s.posText == npcName)
    {
        const bool here =
            (npcName == "药店老板" && mapName == "长寿村丹房") ||
            (npcName == "龙天兵"   && mapName == "长寿村打铁铺") ||
            (npcName == "酒店老板" && mapName == "长寿酒馆");
        if (here && s.posText != "帮派总管")
        {
            // lua: if math.random(100) <= 99 then 进入战斗（胜利后才给银票）else 直接给
            if (Rand(100) <= 99)
            {
                if (battleCat) *battleCat = 5;
                if (talk) *talk = "好大的胆子,敢来我这里收账,给我上！";
                Log("[GANGQ] 分类5 收债 %s（%s）→ 进入战斗\n", npcName.c_str(), mapName.c_str());
                return true;
            }
            ItemStore::AddNamed(roleId, kDebt, 1);
            LuaValue q;
            if (QuestStore::ReadData(roleId, kQuest, &q))
            {
                q.Set(U("位置"), LuaValue::Str("帮派总管"));
                QuestStore::WriteData(roleId, kQuest, q);
            }
            if (talk) *talk = "哎呦,真是有眼不识泰山,这是您的银票,快收好";
            Log("[GANGQ] 分类5 收债 %s（%s）→ 帮派欠银\n", npcName.c_str(), mapName.c_str());
            return true;
        }
    }

    // 分类 6：无名侠女 —— 见面直接开打（lua 任务NPC对话 → 进入战斗 → 完成）
    if (s.cat == 6 && npcName == "无名侠女")
    {
        if (battleCat) *battleCat = 6;
        if (talk) *talk = "看招！";
        Log("[GANGQ] 分类6 无名侠女 → 进入战斗\n");
        return true;
    }

    // 分类 8：千里眼 —— 在 lua 里是「给 1000 两才告诉武官位置」
    if (s.cat == 8 && npcName == "千里眼" && s.posText == "千里眼")
    {
        if (talk) *talk = "我可以帮找到你想找的人,但是嘛...这手续费是少不了的,"
                          "看你也是做好事,就收你1000两吧!";
        return true;
    }
    return false;
}

bool HandOverSummon(RoleInfo& role, long long roleId, std::string* msg)
{
    State s;
    if (!Load(roleId, s) || !s.has || s.cat != 3)
    {
        if (msg) *msg = "我要的召唤兽呢";
        return false;
    }
    std::vector<SummonStore::Summon> list;
    if (!SummonStore::LoadAll(roleId, list))
    {
        if (msg) *msg = "我要的召唤兽呢";
        return false;
    }
    for (const auto& sm : list)
    {
        if (sm.name == s.posText)
        {
            std::string err;
            if (!SummonStore::Release(roleId, sm.nid, &err))
            {
                if (msg) *msg = "我要的召唤兽呢";
                return false;
            }
            std::string done;
            Complete(role, roleId, &done);
            if (msg) *msg = "#G做的不错,这是你的奖励";
            Log("[GANGQ] 分类3 交付召唤兽 %s\n", sm.name.c_str());
            return true;
        }
    }
    if (msg) *msg = "我要的召唤兽呢";
    return false;
}

long long BumpWeed(long long roleId)
{
    LuaValue q;
    if (!QuestStore::ReadData(roleId, kQuest, &q)) return -1;
    long long pos = 0;
    if (!GetNum(q, "位置", &pos)) return -1;
    if (pos <= 0) return 0;
    q.Set(U("位置"), LuaValue::Num(pos - 1));
    QuestStore::WriteData(roleId, kQuest, q);
    return pos - 1;
}

// ---- 战斗编队（lua 任务:战斗初始化）----
//   分类 5/6/7/8 的怪都是「生成战斗怪物{…终值…}」：气血/魔法/攻击/速度 直接用脚本数字，
//   抗性 金木水火土 各 20，等级 = 玩家.等级（这里由调用方填）。
int BattleSlots(int cat, BattleSlot* out, int maxN)
{
    if (!out || maxN <= 0) return 0;
    auto set = [&](int i, const char* nm, int shape, double hp, double mp, double atk,
                   double spd, const char* sk) {
        out[i].name  = nm;
        out[i].shape = shape;
        out[i].hp    = hp;
        out[i].mp    = mp;
        out[i].atk   = atk;
        out[i].spd   = spd;
        out[i].skill = sk;
        out[i].resist = 20;
    };
    if (cat == 5)   // 收债：三只打手
    {
        if (maxN < 3) return 0;
        for (int i = 0; i < 3; ++i) set(i, "打手", 2087, 12542, 8000, 6800, 150, "");
        return 3;
    }
    if (cat == 6)   // 无名侠女 + 2 银狐
    {
        if (maxN < 3) return 0;
        set(0, "无名侠女", 2015, 89542, 18000, 8000, 320, "离魂咒");
        set(1, "银狐", 2039, 28042, 8000, 9000, 220, "");
        set(2, "银狐", 2039, 28042, 8000, 9000, 220, "");
        return 3;
    }
    if (cat == 7)   // 骚扰路人的妖怪 + 2 帮凶
    {
        if (maxN < 3) return 0;
        set(0, "骚扰路人的妖怪", 2070, 66542, 18000, 1300, 290, "蛟龙出海");
        set(1, "帮凶", 2070, 36542, 8000, 1200, 190, "");
        set(2, "帮凶", 2070, 36542, 8000, 1200, 190, "");
        return 3;
    }
    if (cat == 8)   // 武官 + 2 帮凶（外形 2038）
    {
        if (maxN < 3) return 0;
        set(0, "武官", 2082, 36542, 18000, 5000, 220, "");
        set(1, "帮凶", 2038, 23542, 8000, 12000, 150, "");
        set(2, "帮凶", 2038, 23542, 8000, 12000, 150, "");
        return 3;
    }
    return 0;
}

int CategoryOfScript(const std::string& script)
{
    if (script.find("scripts/task/日常/日常_帮派任务.lua") == 0)
    {
        const size_t hp = script.find('#');
        if (hp != std::string::npos) return std::atoi(script.c_str() + hp + 1);
        return 0;
    }
    return 0;
}

bool OnBattleWin(RoleInfo& role, long long roleId, int cat, std::string* msg,
                 std::vector<std::string>* outPopups)
{    State s;
    if (!Load(roleId, s) || !s.has) return false;
    if (s.cat != cat) { Log("[GANGQ] 战斗胜利但任务分类已变(%d≠%d)\n", s.cat, cat); return false; }
    if (cat == 5)
    {
        ItemStore::AddNamed(roleId, kDebt, 1);
        LuaValue q;
        if (QuestStore::ReadData(roleId, kQuest, &q))
        {
            q.Set(U("位置"), LuaValue::Str("帮派总管"));
            QuestStore::WriteData(roleId, kQuest, q);
        }
        if (msg) *msg = "哎呦,真是有眼不识泰山,这是您的银票,快收好";
        Log("[GANGQ] 分类5 战斗胜利 → 帮派欠银×1，位置改帮派总管\n");
        return true;
    }
    if (cat == 6 || cat == 7 || cat == 8)
    {
        std::string done;
        Complete(role, roleId, &done, outPopups);
        if (msg) *msg = done;
        Log("[GANGQ] 分类%d 战斗胜利 → 完成\n", cat);
        return true;
    }
    return false;
}

// ---- 分类 8：千里眼（任务NPC给予 的收钱 + 生成怪物）----
int WuguanMapPool(int* out, int maxN)
{
    static const int kMaps[6] = {1179, 1180, 1188, 1189, 1217, 1473};
    if (!out || maxN <= 0) return 0;
    const int n = (6 < maxN) ? 6 : maxN;
    for (int i = 0; i < n; ++i) out[i] = kMaps[i];
    return n;
}

bool WuguanInfo(long long roleId, std::string* name, int* mapId, long long* expireAt)
{
    QuestStore::MonsterInfo mi;
    if (!QuestStore::GetMonsterInfo(roleId, kQuest, &mi) || !mi.valid) return false;
    if (mi.mapId == 0 || mi.name.empty()) return false;
    if (name) *name = mi.name;
    if (mapId) *mapId = mi.mapId;
    if (expireAt) *expireAt = mi.expireAt;
    return true;
}

bool OnNpcGiveMoney(RoleInfo& role, long long roleId, const std::string& npcName,
                    long long cash, std::string* msg)
{
    if (npcName != "千里眼" || cash < 1000) return false;
    State s;
    if (!Load(roleId, s) || !s.has) return false;
    if (s.cat != 8 || s.posText != "千里眼") return false;
    // 玩家:扣除银子(1000) —— 照 NpcShop 的写法，带 >= 余额条件防扣成负数
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        if (msg) *msg = "#R扣除银两失败（数据库打不开）";
        return true;
    }
    const bool ok = db.Execute(
        "UPDATE \"角色\" SET \"银子\" = \"银子\" - ? WHERE \"id\" = ? AND \"银子\" >= ?",
        {(int64_t)1000, (int64_t)roleId, (int64_t)1000});
    const bool hit = ok && db.Changes() > 0;
    if (hit) MoneySignal::Touch();
    db.Close();
    if (!hit)
    {
        if (msg) *msg = "#R你的银两不够";
        Log("[GANGQ] 千里眼 收钱失败（银子不足或写库失败）\n");
        return true;
    }

    // 生成怪物：地图池随机一张 + 随机姓名 + 30 分钟期限（坐标由 NpcSpawner 落地）
    int maps[6];
    const int mn = WuguanMapPool(maps, 6);
    const int mapId = maps[Rand(mn) - 1];
    const std::string wname = RandomName::Gen(3);
    QuestStore::MonsterInfo mi;
    mi.mapId = mapId;
    mi.gx = 0;
    mi.gy = 0;
    mi.name = wname;
    mi.loc.clear();
    mi.expireAt = (s.expire > 0) ? s.expire : ((long long)std::time(nullptr) + 1800);
    mi.valid = true;
    QuestStore::SetMonsterInfo(roleId, kQuest, mi);
    // lua 生成怪物 当场就把 位置 写成「地图(x,y)击杀武官名」；本工程坐标要等玩家进图才落地，
    // 这里先写「地图击杀武官名」——两个作用：① 详情立刻换成 11 号文案；
    // ② 位置不再是「千里眼」，玩家重复给钱不会重复生成（与 lua 第二行判断一致）。
    {
        const std::string tmpLoc = MapNameTable::NameOf(mapId) + "击杀武官" + wname;
        LuaValue q;
        if (QuestStore::ReadData(roleId, kQuest, &q))
        {
            q.Set(U("位置"), LuaValue::Str(tmpLoc));
            QuestStore::WriteData(roleId, kQuest, q);
        }
    }
    if (msg)
    {
        char b[320];
        snprintf(b, sizeof b, "#Y我已经查到武官#G%s#Y此刻正在#G%s#Y附近闲逛,赶快过去吧!",
                 wname.c_str(), MapNameTable::NameOf(mapId).c_str());
        *msg = b;
    }
    Log("[GANGQ] 千里眼 收 1000 两 → 生成武官「%s」图%d 期限%lld\n",
        wname.c_str(), mapId, mi.expireAt);
    return true;
}

int AmbushCat(long long roleId, const std::string& mapName)
{
    State s;
    if (!Load(roleId, s) || !s.has) return 0;
    if (s.cat != 7) return 0;
    if (s.posText != mapName) return 0;
    // lua：任务特殊暗雷 → if math.random(100) <= 25
    if (Rand(100) > 25) return 0;
    Log("[GANGQ] 分类7 暗雷触发（%s）\n", mapName.c_str());
    return 7;
}

}   // namespace GangQuest
