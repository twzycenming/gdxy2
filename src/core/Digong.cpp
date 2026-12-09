#include <vector>
#include "core/GameData.hpp"   // 运行时数据表（.inc 已改为从 data/tables/*.dat 装配）

#include "core/Digong.hpp"

#include "core/LuaValue.hpp"
#include "core/QuestStore.hpp"
#include "utils.hpp"

#include <cmath>
#include <ctime>

namespace
{

#include "core/DigongData.inc"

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

}   // namespace

namespace Digong
{

const char kQuestName[] = "日常_地宫挑战";

bool IsQuest(const std::string& name) { return name == kQuestName; }

int DungeonLevelOf(long long playerLevel)
{
    // 幻灵鼠：100~119→1，120~139→2，140~180→3
    if (playerLevel >= 140) return 3;
    if (playerLevel >= 120) return 2;
    if (playerLevel >= 100) return 1;
    return 0;
}

bool Prepare(long long roleId, long long playerLevel, int diff, std::string* err)
{
    if (diff < 1) diff = 1;
    if (diff > 2) diff = 2;
    const int dl = DungeonLevelOf(playerLevel);
    if (dl <= 0)
    {
        if (err) *err = "你的等级不足,无法挑战地宫";
        Log("[DIGONG] 等级 %lld 不够（要 100 级以上）\n", playerLevel);
        return false;
    }

    LuaValue d = LuaValue::Tab();
    LuaValue old;
    if (QuestStore::ReadData(roleId, kQuestName, &old) && old.type == LuaValue::Type::Table)
        d = std::move(old);

    // lua 添加任务：副本等级 / 难度 / 时间 = os.time() + 3600；坐标由 取随机坐标 定
    d.Set("副本等级", LuaValue::Num(dl));
    d.Set("难度", LuaValue::Num(diff));
    d.Set("时间", LuaValue::Num(Now() + 3600));
    d.Set("地图", LuaValue::Num(0));      // 生成 NPC 时写
    d.Set("x", LuaValue::Num(0));
    d.Set("y", LuaValue::Num(0));
    d.Set("外形", LuaValue::Num(0));
    if (!QuestStore::WriteData(roleId, kQuestName, d))
    {
        if (err) *err = "任务数据写入失败";
        return false;
    }
    Log("[DIGONG] 地宫挑战开始：副本等级%d（%d 级地宫）难度%d（%s）\n",
        dl, 80 + 20 * dl, diff, kDigongBossSuffix[diff - 1]);
    return true;
}

bool Load(long long roleId, State* st)
{
    if (st) *st = State();
    if (!QuestStore::HasQuest(roleId, kQuestName)) return false;

    LuaValue d;
    if (!QuestStore::ReadData(roleId, kQuestName, &d)) return false;

    State s;
    s.dungeonLevel = (int)NumOf(d, "副本等级", 0);
    s.diff         = (int)NumOf(d, "难度", 1);
    s.mapId        = (int)NumOf(d, "地图", 0);
    s.gx           = (int)NumOf(d, "x", 0);
    s.gy           = (int)NumOf(d, "y", 0);
    s.shape        = (int)NumOf(d, "外形", 0);
    s.expireAt     = NumOf(d, "时间", 0);
    s.valid        = s.dungeonLevel >= 1 && s.diff >= 1;
    if (st) *st = s;
    return s.valid;
}

// 保存妖王位置：gx/gy 用 lua 口径（gy 从地图底边算），任务详情 #m 链接也按这个口径
bool SavePlace(long long roleId, int mapId, int gx, int gy, int shape)
{
    LuaValue d;
    if (!QuestStore::ReadData(roleId, kQuestName, &d)) return false;
    d.Set("地图", LuaValue::Num(mapId));
    d.Set("x", LuaValue::Num(gx));
    d.Set("y", LuaValue::Num(gy));
    d.Set("外形", LuaValue::Num(shape));
    return QuestStore::WriteData(roleId, kQuestName, d);
}

std::vector<MonRef> Mobs(int dungeonLevel, int diff)
{
    std::vector<MonRef> v;
    if (dungeonLevel < 1 || dungeonLevel > kDigongLevelCount) return v;
    if (diff < 1) diff = 1;
    if (diff > 2) diff = 2;
    const DigongRound& r = kDigongRound[dungeonLevel - 1][diff - 1];
    for (int i = 0; i < r.count; ++i)
        v.push_back(MonRef{ r.mons[i].name, r.mons[i].shape });
    return v;
}

bool Expired(long long roleId)
{
    LuaValue d;
    if (!QuestStore::ReadData(roleId, kQuestName, &d)) return false;
    const long long t = NumOf(d, "时间", 0);
    return t > 0 && Now() >= t;
}

bool Cancel(long long roleId) { return QuestStore::DeleteQuest(roleId, kQuestName); }

FinishInfo OnWin(long long roleId, long long playerLevel)
{
    FinishInfo f;
    LuaValue d;
    if (!QuestStore::ReadData(roleId, kQuestName, &d)) return f;

    const int dl = (int)NumOf(d, "副本等级", 1);
    const int diff = (int)NumOf(d, "难度", 1);

    // lua 掉落包：经验 = 50000 * (玩家.等级 * 0.15)
    f.exp = (int)std::floor(50000.0 * ((double)playerLevel * 0.15));
    // 功绩 = 100 + 50*(副本等级-1) + (难度-1)*200
    f.merit = 100 + 50 * (dl - 1) + (diff - 1) * 200;

    QuestStore::DeleteQuest(roleId, kQuestName);
    f.finished = true;
    Log("[DIGONG] 地宫挑战完成：副本等级%d 难度%d 经验%d 功绩%d（任务已删）\n",
        dl, diff, f.exp, f.merit);
    return f;
}

std::string DetailText(long long roleId)
{
    State s;
    if (!Load(roleId, &s)) return std::string();
    char b[320];
    if (s.gx > 0)
        snprintf(b, sizeof b,
            "#Y任务目的：#r#W请速去幻境,#u#G#m({幻境,%d,%d})（%d,%d）#m#u#W镇杀妖魔。",
            s.gx, s.gy, s.gx, s.gy);
    else
        snprintf(b, sizeof b,
            "#Y任务目的：#r#W请速去幻境寻找妖王（%d 级地宫·%s），镇杀妖魔。",
            80 + 20 * s.dungeonLevel, kDigongBossSuffix[s.diff - 1]);
    return b;
}

}   // namespace Digong
