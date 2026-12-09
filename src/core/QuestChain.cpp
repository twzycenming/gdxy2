#include <vector>
#include "core/GameData.hpp"   // 运行时数据表（.inc 已改为从 data/tables/*.dat 装配）

#include "core/QuestChain.hpp"

#include "core/LuaValue.hpp"
#include "core/QuestCatalog.h"
#include "core/QuestStore.hpp"
#include "core/TaskReward.hpp"
#include "core/MapNameTable.hpp"
#include "utils.hpp"
#include "war/Inventory.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <ctime>

namespace
{

#include "core/QuestChainData.inc"

long long Now() { return (long long)std::time(nullptr); }

const LuaValue* Field(const LuaValue& d, const char* k)
{
    if (d.type != LuaValue::Type::Table || !d.tab) return nullptr;
    auto it = d.tab->find(std::string(k));
    return it == d.tab->end() ? nullptr : &it->second;
}

long long NumOf(const LuaValue& d, const char* k, long long def = 0)
{
    const LuaValue* v = Field(d, k);
    return (v && v->type == LuaValue::Type::Number) ? v->num : def;
}

std::string StrOf(const LuaValue& d, const char* k)
{
    const LuaValue* v = Field(d, k);
    return (v && v->type == LuaValue::Type::String) ? v->str : std::string();
}

// lua 获取当日剩余时间()（初始化.lua：当天 23:59:55 前跑到）
long long SecondsLeftToday()
{
    std::time_t t = std::time(nullptr);
    std::tm lt = *std::localtime(&t);
    lt.tm_hour = 23; lt.tm_min = 59; lt.tm_sec = 55;
    std::time_t end = std::mktime(&lt);
    long long left = (long long)(end - t);
    return left > 0 ? left : 60;
}

int Rand(int n) { return n <= 0 ? 0 : (int)(std::rand() % n); }

// lua 任务:置任务 —— 随机分类/地图/NPC（分类 1 再抽一个蟠桃园战斗怪，分类 3 抽一件装备）
std::string RollNextRound(LuaValue& d, long long roleId, long long keepRound, long long expireAt)
{
    d.Set("环数", LuaValue::Num(keepRound));
    d.Set("时间", LuaValue::Num(expireAt > 0 ? expireAt : Now() + SecondsLeftToday()));
    const int cat = 1 + Rand(3);
    d.Set("分类", LuaValue::Num(cat));

    const int mapId = kChainMapIds[Rand(kChainMapCount)];
    d.Set("地图", LuaValue::Num(mapId));

    // NPC表[map] 里的条目：先数这张图有几条，再随机抽
    int cnt = 0;
    int first = -1;
    for (int i = 0; i < kNpcTableCount; ++i)
    {
        if (kNpcTable[i].mapId != mapId) continue;
        if (first < 0) first = i;
        ++cnt;
    }
    if (first < 0 || cnt == 0)
    {
        // 保底：整表随机一条
        first = 0;
        cnt = kNpcTableCount;
    }
    int pick = first + Rand(cnt);
    // 只允许落在同一张地图的行上（避免抽到别的图的坐标）
    while (kNpcTable[pick].mapId != kNpcTable[first].mapId && pick > first) --pick;
    const ChainNpcRow& npc = kNpcTable[pick];
    d.Set("NPC名称", LuaValue::Str(npc.name));
    d.Set("NPCx", LuaValue::Num(npc.x));
    d.Set("NPCy", LuaValue::Num(npc.y));

    const ChainBattleRow* battle = nullptr;
    if (cat == 1) battle = &kBattleTable[Rand(kBattleTableCount)];

    if (cat == 3)
    {
        // lua: self.物品 = 取任务链随机装备(); 玩家:添加物品{...}
        const std::string item = kChainEquip[Rand(kChainEquipCount)];
        d.Set("物品", LuaValue::Str(item));
        if (roleId > 0)
        {
            const std::string err = Inventory::Get().AddNamed(item, 1);
            if (!err.empty()) Log("[CHAIN] 任务链装备发放失败 %s：%s\n", item.c_str(), err.c_str());
        }
    }
    else
    {
        d.Set("物品", LuaValue::Str(std::string()));
    }

    // 台词（lua 置任务 里 对话[分类]，每类 1/6 句随机）
    if (cat == 1 && battle)
    {
        d.Set("战斗名称", LuaValue::Str(battle->name));
        d.Set("战斗外形", LuaValue::Num(battle->shape));
        d.Set("战斗随从外形", LuaValue::Num(battle->mateShape));
        d.Set("战斗x", LuaValue::Num(battle->x));
        d.Set("战斗y", LuaValue::Num(battle->y));
        char b[512];
        snprintf(b, sizeof b,
                 "#R%s#W的钱被一个叫做#R%s#W的怪物抢了，最近在#R蟠桃园后#W看见过，你去把他杀了，然后去告诉%s吧！",
                 npc.name, battle->name, npc.name);
        return b;
    }
    const std::string item = StrOf(d, "物品");
    if (cat == 3)
    {
        static const char* kT[] = {
            "上次#R%s#W托我带一件#G%s#W，现在找到了，你能帮我送过去吗？",
            "不就是#G%s#W吗？我这里多的是，#R%s#W要我就给他一个了，你帮忙送过去吧。",
            "本来懒得理#R%s#W，看他找#G%s#W快找疯了，就帮他实现下他的愿望吧。",
            "我当#G%s#W是什么宝贝，这破烂东西好像#R%s#W正着急找呢，遇到他就帮我带回去吧。",
            "上次经过#R%s#W家见#G%s#W，一时兴起就拿了回来，我看也该还回去了。",
            "#R%s#W好像正在找#G%s#W，看你也是一个好心人，能不能劳驾给帮忙带过去~",
        };
        const int k = Rand(6);
        char b[512];
        if (k == 1 || k == 2 || k == 3)
            snprintf(b, sizeof b, kT[k], item.c_str(), npc.name);
        else
            snprintf(b, sizeof b, kT[k], npc.name, item.c_str());
        return b;
    }
    static const char* kT2[] = {
        "#R%s#W四处错乱，害了不少无辜生灵了，却不知藏身何处了，劳请将之找出来~",
        "见到#R%s#W的时候帮我带句话,说我最近很忙,一直没时间,改天一定去拜访。",
        "上次被#R%s#W欺负了，你帮我找找他在哪，我好叫人报仇去~",
        "原来#R%s#W是神仙啊，真是闯祸了，昨天来的时候还被我家的狗咬了一口，你能帮我去给赔个不是吗？我是不敢去了。",
        "#R%s#W是仙就了不起了，我就是看他不爽，帮我找找在哪我去给他点颜色看看？",
        "#R%s#W这妖孽，好在还没有形成祸害，还速请探知方位，好去收服。",
    };
    char b[512];
    snprintf(b, sizeof b, kT2[Rand(6)], npc.name);
    return b;
}

std::vector<long long> g_partyDefault(long long roleId)
{
    std::vector<long long> v;
    v.push_back(roleId);
    return v;
}

QuestChain::PartyProvider g_party = g_partyDefault;

}   // namespace

namespace QuestChain
{

const char kQuestName[] = "日常_任务链";

bool IsChainQuest(const std::string& name) { return name == kQuestName; }

void SetPartyProvider(PartyProvider p) { g_party = p ? p : g_partyDefault; }

std::vector<long long> PartyMembers(long long roleId)
{
    std::vector<long long> v = g_party(roleId);
    if (v.empty()) v.push_back(roleId);
    return v;
}

bool Load(long long roleId, State* st)
{
    if (st) *st = State();
    if (!QuestStore::HasQuest(roleId, kQuestName)) return false;

    LuaValue d;
    if (!QuestStore::ReadData(roleId, kQuestName, &d)) return false;

    State s;
    s.category      = (int)NumOf(d, "分类", 0);
    s.mapId         = (int)NumOf(d, "地图", 0);
    s.npcName       = StrOf(d, "NPC名称");
    s.npcX          = (int)NumOf(d, "NPCx", 0);
    s.npcY          = (int)NumOf(d, "NPCy", 0);
    s.battleName    = StrOf(d, "战斗名称");
    s.battleMapId   = kBattleMapId;
    s.battleShape   = (int)NumOf(d, "战斗外形", 0);
    s.battleMateShape = (int)NumOf(d, "战斗随从外形", 0);
    s.battleX       = (int)NumOf(d, "战斗x", 0);
    s.battleY       = (int)NumOf(d, "战斗y", 0);
    s.item          = StrOf(d, "物品");
    s.round         = (int)NumOf(d, "环数", 1);
    s.expireAt      = NumOf(d, "时间", 0);
    s.valid         = s.category > 0 && s.mapId > 0 && !s.npcName.empty();
    if (st) *st = s;
    return s.valid;
}

bool Prepare(long long roleId, std::string* talk, std::string* err)
{
    (void)err;
    LuaValue d = LuaValue::Tab();
    LuaValue old;
    if (QuestStore::ReadData(roleId, kQuestName, &old) && old.type == LuaValue::Type::Table)
        d = std::move(old);

    // lua 添加任务：时间 = os.time() + 获取当日剩余时间()；环数 = 1
    const std::string t = RollNextRound(d, roleId, 1, 0);
    if (!QuestStore::WriteData(roleId, kQuestName, d))
    {
        Log("[CHAIN] 任务链数据写入失败\n");
        return false;
    }
    if (talk) *talk = t;
    Log("[CHAIN] 任务链首环：分类%d 图%d %s(%d,%d) 装备=%s 战斗=%s\n",
        (int)NumOf(d, "分类"), (int)NumOf(d, "地图"), StrOf(d, "NPC名称").c_str(),
        (int)NumOf(d, "NPCx"), (int)NumOf(d, "NPCy"), StrOf(d, "物品").c_str(),
        StrOf(d, "战斗名称").c_str());
    return true;
}

bool FinishRound(long long roleId, long long level, FinishInfo* out, std::string* nextTalk)
{
    if (out) *out = FinishInfo();
    if (!QuestStore::HasQuest(roleId, kQuestName)) return false;

    LuaValue d;
    if (!QuestStore::ReadData(roleId, kQuestName, &d)) return false;

    const int round = (int)NumOf(d, "环数", 1);
    long long expireAt = NumOf(d, "时间", 0);

    // lua 任务:完成 —— 金钱 = floor(5000 + 5000*(等级/15) + 环数*100)
    //                  math.random(100) <= 10 → 金钱 * 5（天降福星）
    long long silver = (long long)std::floor(5000.0 + 5000.0 * ((double)level / 15.0) + round * 100.0);
    const bool surprise = (std::rand() % 100) < 10;
    if (surprise) silver *= 5;
    if (silver < 0) silver = 0;

    // 队伍结算位置：现在只有自己，接 AI 假人后这里自然多几个人
    const std::vector<long long> members = PartyMembers(roleId);
    for (size_t i = 0; i < members.size(); ++i)
    {
        if (members[i] <= 0) continue;
        if (!TaskReward::AddSilver(members[i], (int)silver))
            Log("[CHAIN] 银子落库失败 rid=%lld\n", members[i]);
    }
    if (out)
    {
        out->silver = (int)silver;
        out->surprise = surprise;
        out->round = round;
        out->members = (int)members.size();
    }

    // 里程碑
    std::string gift;
    int giftCount = 0;
    bool finished = false;
    switch (round)
    {
    case 5:   gift = "乌金";       giftCount = 1; break;
    case 10:  gift = "金刚石";     giftCount = 1; break;
    case 20:  gift = "寒铁";       giftCount = 1; break;
    case 40:  gift = "百炼精铁";   giftCount = 1; break;
    case 60:  gift = "龙之鳞";     giftCount = 1; break;
    case 80:  gift = "千年寒铁";   giftCount = 1; break;
    case 120: gift = "天外飞石";   giftCount = 1; break;
    case 160: gift = "盘古精铁";   giftCount = 1; break;
    case 200:
        gift = "补天神石";
        giftCount = (std::rand() % 100) < 30 ? 2 : 1;
        finished = true;
        break;
    default: break;
    }
    if (!gift.empty())
    {
        const std::string err = Inventory::Get().AddNamed(gift, giftCount);
        if (!err.empty()) Log("[CHAIN] 里程碑物品发放失败 %s：%s\n", gift.c_str(), err.c_str());
        if (out)
        {
            out->item = gift;
            out->itemCount = giftCount;
        }
    }

    if (finished)
    {
        // lua: 任务取消 + 删除
        QuestStore::DeleteQuest(roleId, kQuestName);
        if (out) out->finished = true;
        Log("[CHAIN] 任务链 200 环完成，任务已删除（补天神石×%d）\n", giftCount);
        return true;
    }

    // 环数 + 1 后重新置任务（lua 完成() 返回 true 后调用 置任务()）
    const std::string t = RollNextRound(d, roleId, round + 1, expireAt);
    if (!QuestStore::WriteData(roleId, kQuestName, d))
        Log("[CHAIN] 任务链下一环写入失败\n");
    if (nextTalk) *nextTalk = t;
    Log("[CHAIN] 第%d环完成 → 第%d环 分类%d 图%d %s 银两%lld%s\n",
        round, round + 1, (int)NumOf(d, "分类"), (int)NumOf(d, "地图"),
        StrOf(d, "NPC名称").c_str(), silver, surprise ? "（天降福星 5 倍）" : "");
    return true;
}

bool Expired(long long roleId)
{
    LuaValue d;
    if (!QuestStore::ReadData(roleId, kQuestName, &d)) return false;
    const long long t = NumOf(d, "时间", 0);
    return t > 0 && Now() >= t;
}

bool Cancel(long long roleId) { return QuestStore::DeleteQuest(roleId, kQuestName); }

std::string DetailText(long long roleId)
{
    State s;
    if (!Load(roleId, &s)) return std::string();
    const std::string mapName = MapNameTable::NameOf(s.mapId);
    const long long left = s.expireAt > 0 ? (s.expireAt - Now()) : 0;
    char b[512];
    if (s.category == 1)
    {
        // lua 任务链 __详情[1]: 链接是 #m({地图名,格x,格y})名称#m（任务追踪 只认这一种协议）
        snprintf(b, sizeof b,
            "#Y任务目的:#r#W击杀#Y#u%s#W#u中的#u#G#m({%s,%d,%d})%s#m#u#W后前往#Y#u%s#W#u找#u#G#m({%s,%d,%d})%s#m#u#W复命。#r任务进度:%d/200#r剩余时间:%lld分钟",
            MapNameTable::NameOf(kBattleMapId).c_str(), MapNameTable::NameOf(kBattleMapId).c_str(),
            s.battleX, s.battleY, s.battleName.c_str(),
            mapName.c_str(), mapName.c_str(), s.npcX, s.npcY, s.npcName.c_str(), s.round, left / 60);
        return b;
    }
    if (s.category == 2)
    {
        snprintf(b, sizeof b,
            "#Y任务目的:#r#W找到#Y#u%s#W#u中的#u#G#m({%s,%d,%d})%s#m#u#W。#r任务进度:%d/200#r剩余时间:%lld分钟",
            mapName.c_str(), mapName.c_str(), s.npcX, s.npcY, s.npcName.c_str(), s.round, left / 60);
        return b;
    }
    snprintf(b, sizeof b,
        "#Y任务目的:#r#W将#G%s#W交给#Y#u%s#W#u中的#u#G#m({%s,%d,%d})%s#m#u#W。#r任务进度:%d/200#r剩余时间:%lld分钟",
        s.item.c_str(), mapName.c_str(), mapName.c_str(), s.npcX, s.npcY, s.npcName.c_str(), s.round, left / 60);
    return b;
}

}   // namespace QuestChain
