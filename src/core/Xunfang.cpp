#include <vector>
#include "core/GameData.hpp"   // 运行时数据表（.inc 已改为从 data/tables/*.dat 装配）

#include "core/Xunfang.hpp"

#include "core/LuaValue.hpp"
#include "core/QuestStore.hpp"
#include "utils.hpp"

#include <algorithm>
#include <ctime>

namespace
{

#include "core/XunfangData.inc"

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

namespace Xunfang
{

const char kQuestName[] = "日常_寻芳任务";

bool IsQuest(const std::string& name) { return name == kQuestName; }

int MapId()      { return kXunfangMapId; }
int NpcX()       { return kXunfangNpcX; }
int NpcY()       { return kXunfangNpcY; }
int NpcShape()   { return kXunfangNpcShape; }
const char* NpcMenuFlag() { return "是的没错"; }

std::vector<MonRef> MobsForProgress(int progress)
{
    std::vector<MonRef> v;
    if (progress < 1 || progress > kXunfangRingCount) return v;
    const XunfangRing& r = kXunfangRing[progress - 1];
    for (int i = 0; i < r.count; ++i)
        v.push_back(MonRef{ r.mons[i].name, r.mons[i].shape });
    return v;
}

bool Prepare(long long roleId)
{
    LuaValue d = LuaValue::Tab();
    LuaValue old;
    if (QuestStore::ReadData(roleId, kQuestName, &old) && old.type == LuaValue::Type::Table)
        d = std::move(old);

    // lua 任务初始化：进度 = 1、积分 = 0；添加任务：时间 = os.time() + 7200
    d.Set("进度", LuaValue::Num(1));
    d.Set("积分", LuaValue::Num(0));
    d.Set("时间", LuaValue::Num(Now() + 7200));
    if (!QuestStore::WriteData(roleId, kQuestName, d))
    {
        Log("[XUNFANG] 数据写入失败\n");
        return false;
    }
    Log("[XUNFANG] 寻芳任务开始：进度 1/12，2 小时内完成，NPC 在幻境 %d (%d,%d)\n",
        kXunfangMapId, kXunfangNpcX, kXunfangNpcY);
    return true;
}

int Progress(long long roleId)
{
    LuaValue d;
    if (!QuestStore::ReadData(roleId, kQuestName, &d)) return 0;
    return (int)NumOf(d, "进度", 1);
}

int Score(long long roleId)
{
    LuaValue d;
    if (!QuestStore::ReadData(roleId, kQuestName, &d)) return 0;
    return (int)NumOf(d, "积分", 0);
}

bool Expired(long long roleId)
{
    LuaValue d;
    if (!QuestStore::ReadData(roleId, kQuestName, &d)) return false;
    const long long t = NumOf(d, "时间", 0);
    return t > 0 && Now() >= t;
}

WinInfo OnBattleWin(long long roleId)
{
    WinInfo w;
    LuaValue d;
    if (!QuestStore::ReadData(roleId, kQuestName, &d)) return w;
    if (!QuestStore::HasQuest(roleId, kQuestName)) return w;

    const int prog = (int)NumOf(d, "进度", 1);
    if (prog < 1 || prog > 12) return w;

    // lua：self.积分 = self.积分 + 50 + self.进度 * 10
    const int gain = 50 + prog * 10;
    const int score = (int)NumOf(d, "积分", 0) + gain;
    const int next = prog + 1;
    d.Set("积分", LuaValue::Num(score));
    d.Set("进度", LuaValue::Num(next));
    QuestStore::WriteData(roleId, kQuestName, d);

    w.ok = true;
    w.gain = gain;
    w.score = score;
    w.progress = next;

    // lua：进度 >= 13 → 完成(玩家)：积分入账 + 活动次数 + 切回长安
    if (next >= 13)
    {
        int settled = 0;
        SettleScore(roleId, &settled);
        QuestStore::DeleteQuest(roleId, kQuestName);
        w.finished = true;
        Log("[XUNFANG] 12 道封印全破，寻芳积分 +%d，任务删除\n", settled);
    }
    Log("[XUNFANG] 第%d环胜利 临时积分 +%d（累计%d）→ 进度 %d\n", prog, gain, score, next);
    return w;
}

bool SettleScore(long long roleId, int* settled)
{
    LuaValue d;
    if (!QuestStore::ReadData(roleId, kQuestName, &d))
    {
        if (settled) *settled = 0;
        return false;
    }
    const int score = (int)NumOf(d, "积分", 0);
    if (settled) *settled = score;
    if (score <= 0) return false;

    // lua 奖励(玩家)：玩家.积分.寻芳积分 = +self.积分；增加活动限制次数('寻芳任务')
    //   本工程没有「玩家积分」表，暂时落到角色数据表的 寻芳积分 键（与 lua 同名）
    std::string err;
    RoleInfo* role = nullptr;
    (void)role;
    // 积分落库：写到 角色 表的自定义数据（与 TaskDaily 的计数同一条通路）
    //   这里只提示，数值落库由 main 调 RoleAddData 完成（避免本模块依赖 RoleInfo）
    Log("[XUNFANG] 寻芳积分结算 %d（由 main 落库到角色数据 寻芳积分）\n", score);
    (void)err;
    return true;
}

bool Cancel(long long roleId) { return QuestStore::DeleteQuest(roleId, kQuestName); }

std::string DetailText(long long roleId)
{
    const int prog = Progress(roleId);
    const int score = Score(roleId);
    const int cleared = prog - 1;
    char b[320];
    snprintf(b, sizeof b,
        "#Y任务目的：#r解救被封印的花神#r#G目前已破除#Y%d/12#G道封印。#r#G目前获得积分#Y%d。",
        cleared < 0 ? 0 : cleared, score);
    return b;
}

}   // namespace Xunfang
