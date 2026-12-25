#include <vector>
#include "core/GameData.hpp"   // 运行时数据表（.inc 已改为从 data/tables/*.dat 装配）

#include "core/NewbieQuest.hpp"

#include "core/DatabaseInit.hpp"     // RoleInfo / U()
#include "core/ItemStore.hpp"
#include "core/MapNameTable.hpp"
#include "core/MapUtil.hpp"
#include "core/QuestStore.hpp"
#include "core/RoleGrowth.hpp"
#include "core/SkillStore.hpp"
#include "core/SummonStore.hpp"
#include "core/TitleStore.hpp"
#include "res/AnimFactory.h"
#include "utils.hpp"

#include "NewbieSkillTable.inc"   // tools/gen_newbie_skills.py 从 lua _一法 生成

#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>

namespace
{

const char* kQuestName = "新手剧情";

// lua task\新手剧情.lua 的 _别名（当前步骤的对外名字）
const char* kAlias[] = {
    /* 1 */ "加入御武盟",
    /* 2 */ "领养时间宠",
    /* 3 */ "学习师门技能",
    /* 4 */ "拜访江湖郎中",
    /* 5 */ "拜访药店老板",
    /* 6 */ "拜访村长",
    /* 7 */ "前往长安",
    /* 8 */ "拜访酒店老板",
    /* 9 */ "拜访药店老板",
    /* 10 */ "拜访冯铁匠",
    /* 11 */ "拜访服装店老板",
    /* 12 */ "拜访杂货店老板",
    /* 13 */ "领取双倍",
    /* 14 */ "大雁塔杀敌",
    /* 15 */ "击杀索命鬼",
    /* 16 */ "拜访钟馗",
    /* 17 */ "钟馗的考验"
};

// 每一步要去的 NPC（或地图入口）。坐标不再写死：
//   1) 先在 NPC 表（NpcMapData，含 GM 坐标覆盖）里按 NPC 名称找真实位置；
//   2) 只有出现同名 NPC 时，才先用 fallbackMap（原写死链接里的地图名）筛出目标图，
//      筛不唯一/找不到时才回退到 fallbackX/Y；
//   3) 第 14 步链接指向「大雁塔一层」地图本身，用该图入口处的引路小妖定位落点。
//   fallbackMap/X/Y 只是同名歧义时的兜底，不再作为正常寻路坐标。
struct StepTargetSpec
{
    const char* npcName;        // nullptr = 本步无链接
    const char* fallbackMap;
    int         fallbackX;
    int         fallbackY;
};

struct StepGuide
{
    const char*          track;      // 追踪文本模板：@MAP@/@LINK@/@X@/@Y@ + 可选 %d 计数
    const char*          detail;     // 详情文本模板
    StepTargetSpec       target;
};

// lua _追踪描述/_说明（1..17；14/17 步带计数）
const StepGuide kGuides[] = {
    /* 1 */ {
        "  前往#G@MAP@(@X@,@Y@)#W找#u#Y#m({@LINK@,@X@,@Y@})御武盟盟主#m#u#W聊聊吧！",
        "#Y任务目的:#r#W前往#G@MAP@(@X@,@Y@)#W找#u#Y#m({@LINK@,@X@,@Y@})御武盟盟主#m#u#W聊聊吧！",
        {"御武盟盟主", "东海渔村", 45, 158}
    },
    /* 2 */ {
        "  前往#G@MAP@(@X@,@Y@)#W找#u#Y#m({@LINK@,@X@,@Y@})宠物领养员#m#u#W聊聊吧！",
        "#Y任务目的:#r#W前往#G@MAP@(@X@,@Y@)#W找#u#Y#m({@LINK@,@X@,@Y@})宠物领养员#m#u#W聊聊吧！",
        {"宠物领养员", "东海渔村", 21, 147}
    },
    /* 3 */ {
        "  前往#G@MAP@(@X@,@Y@)#W找#u#Y#m({@LINK@,@X@,@Y@})法术指导员#m#u#W聊聊吧！",
        "#Y任务目的:#r#W前往#G@MAP@(@X@,@Y@)#W找#u#Y#m({@LINK@,@X@,@Y@})法术指导员#m#u#W聊聊吧！",
        {"法术指导员", "东海渔村", 120, 98}
    },
    /* 4 */ {
        "  前往#G@MAP@(@X@,@Y@)#W找#u#Y#m({@LINK@,@X@,@Y@})江湖郎中#m#u#W聊聊吧！",
        "#Y任务目的:#r#W前往#G@MAP@(@X@,@Y@)#W找#u#Y#m({@LINK@,@X@,@Y@})江湖郎中#m#u#W聊聊吧！",
        {"江湖郎中", "东海渔村", 106, 71}
    },
    /* 5 */ {
        "  前往#G@MAP@(@X@,@Y@)#W找#u#Y#m({@LINK@,@X@,@Y@})药店老板#m#u#W聊聊吧！",
        "#Y任务目的:#r#W前往#G@MAP@(@X@,@Y@)#W找#u#Y#m({@LINK@,@X@,@Y@})药店老板#m#u#W聊聊吧！",
        {"药店老板", "草药店", 22, 78}
    },
    /* 6 */ {
        "  前往#G@MAP@(@X@,@Y@)#W找#u#Y#m({@LINK@,@X@,@Y@})渔村村长#m#u#W聊聊吧！",
        "#Y任务目的:#r#W前往#G@MAP@(@X@,@Y@)#W找#u#Y#m({@LINK@,@X@,@Y@})渔村村长#m#u#W聊聊吧！",
        {"渔村村长", "东海渔村", 113, 42}
    },
    /* 7 */ {
        "  前往#G@MAP@(@X@,@Y@)#W找#u#Y#m({@LINK@,@X@,@Y@})渔夫#m#u#W了解如何去往长安！#r#Y任务提醒:#r#W先将等级提升至#R10#W级，帮助#Y渔村村长#W完成任务或者前往#Y珊瑚海岛#W杀敌，可快速提升等级！",
        "#Y任务目的:#r#W前往#G@MAP@(@X@,@Y@)#W找#u#Y#m({@LINK@,@X@,@Y@})渔夫#m#u#W了解如何去往长安！#r#Y任务提醒:#r#W先将等级提升至#R10#W级，帮助#Y渔村村长#W完成任务或者前往#Y珊瑚海岛#W杀敌，可快速提升等级！",
        {"渔夫", "东海渔村", 180, 16}
    },
    /* 8 */ {
        "  快去旁边#G@MAP@(@X@,@Y@)#W找#u#Y#m({@LINK@,@X@,@Y@})酒店老板#m#u#W谈谈！",
        "#Y任务目的:#r#W快去旁边#G@MAP@(@X@,@Y@)#W找#u#Y#m({@LINK@,@X@,@Y@})酒店老板#m#u#W谈谈！",
        {"酒店老板", "云来酒店", 304, 70}
    },
    /* 9 */ {
        "  去#G@MAP@(@X@,@Y@)#W找#u#Y#m({@LINK@,@X@,@Y@})药店老板#m#u#W交谈，就在全面不远！",
        "#Y任务目的:#r#W去#G@MAP@(@X@,@Y@)#W找#u#Y#m({@LINK@,@X@,@Y@})药店老板#m#u#W交谈，就在全面不远！",
        {"药店老板", "回春堂", 160, 68}
    },
    /* 10 */ {
        "  去#G@MAP@(@X@,@Y@)#W找#u#Y#m({@LINK@,@X@,@Y@})冯铁匠#m#u#W交谈！",
        "#Y任务目的:#r#W去#G@MAP@(@X@,@Y@)#W找#u#Y#m({@LINK@,@X@,@Y@})冯铁匠#m#u#W交谈！",
        {"冯铁匠", "冯记铁铺", 124, 94}
    },
    /* 11 */ {
        "  去#G@MAP@(@X@,@Y@)#W找#u#Y#m({@LINK@,@X@,@Y@})服装店老板#m#u#W看看吧！",
        "#Y任务目的:#r#W去#G@MAP@(@X@,@Y@)#W找#u#Y#m({@LINK@,@X@,@Y@})服装店老板#m#u#W看看吧！",
        {"服装店老板", "长安布庄", 132, 129}
    },
    /* 12 */ {
        "  去#G@MAP@(@X@,@Y@)#W找#u#Y#m({@LINK@,@X@,@Y@})杂货店老板#m#u#W看看吧！",
        "#Y任务目的:#r#W去#G@MAP@(@X@,@Y@)#W找#u#Y#m({@LINK@,@X@,@Y@})杂货店老板#m#u#W看看吧！",
        {"杂货店老板", "长安杂货店", 86, 150}
    },
    /* 13 */ {
        "  去#G@MAP@(@X@,@Y@)#W找#u#Y#m({@LINK@,@X@,@Y@})一品侍卫#m#u#W聊聊吧！",
        "#Y任务目的:#r#W去#G@MAP@(@X@,@Y@)#W找#u#Y#m({@LINK@,@X@,@Y@})一品侍卫#m#u#W聊聊吧！",
        {"一品侍卫", "长安", 422, 232}
    },
    /* 14 */ {
        "  从#G长安城#W前往#u#Y#m({@LINK@,@X@,@Y@})大雁塔一层(@X@,@Y@)#m#u#W杀敌#R%d#W/#G5#W场！",
        "#Y任务目的:#r#W从#G长安城#W前往#u#Y#m({@LINK@,@X@,@Y@})大雁塔一层(@X@,@Y@)#m#u#W杀敌#R%d#W/#G5#W场！",
        {"引路小妖", "大雁塔一层", 109, 212}
    },
    /* 15 */ {
        "  前往#G@MAP@(@X@,@Y@)#W击杀#u#Y#m({@LINK@,@X@,@Y@})索命鬼#m#u#R(挑战难度建议组队)！",
        "#Y任务目的:#r#W前往#G@MAP@(@X@,@Y@)#W击杀#u#Y#m({@LINK@,@X@,@Y@})索命鬼#m#u#R(挑战难度建议组队)！",
        {"索命鬼", "大雁塔一层", 114, 69}
    },
    /* 16 */ {
        "  前往#G@MAP@(@X@,@Y@)#W找#u#Y#m({@LINK@,@X@,@Y@})钟馗#m#u#W谈一谈",
        "#Y任务目的:#r#W前往#G@MAP@(@X@,@Y@)#W找#u#Y#m({@LINK@,@X@,@Y@})钟馗#m#u#W谈一谈",
        {"钟馗", "地府", 30, 58}
    },
    /* 17 */ {
        "  接受钟馗的考验[钟馗抓鬼%d/10次]#r#R(该任务有一定难度，请组队带上小伙伴共同完成。)",
        "#Y任务目的:#r#W接受钟馗的考验[钟馗抓鬼%d/10次]#r#R(该任务有一定难度，请组队带上小伙伴共同完成。)",
        {nullptr, nullptr, 0, 0}
    }
};

const int kStepCount = 17;

struct NpcEntryLite
{
    int mapId = 0;
    int x = 0;
    int y = 0;
};

// NPC 名称 → 全部同名候选（AnimFactory::AllNpcEntries 已经套用了 assets/data/npc_pos.ini 的 GM 覆盖坐标）
const std::unordered_map<std::string, std::vector<NpcEntryLite>>& NewbieNpcIndex()
{
    static const std::unordered_map<std::string, std::vector<NpcEntryLite>> idx = []()
    {
        std::unordered_map<std::string, std::vector<NpcEntryLite>> m;
        const std::vector<Anim::NpcTableRow> rows = Anim::AllNpcEntries();
        for (size_t i = 0; i < rows.size(); ++i)
        {
            if (rows[i].name.empty()) continue;
            m[rows[i].name].push_back({rows[i].mapId, rows[i].x, rows[i].y});
        }
        return m;
    }();
    return idx;
}

struct ResolvedStepLoc
{
    std::string mapName;   // 显示用地图名
    std::string linkKey;   // #m 首段：同名多图时用图号，避免链接解析认错图
    int         x = 0;
    int         y = 0;
};

bool MapNameHasMultipleFiles(const std::string& name)
{
    const std::vector<int> ids = MapNameTable::IdsOf(name);
    int existing = 0;
    for (size_t i = 0; i < ids.size(); ++i)
        if (!MapPathById(ids[i]).empty() && ++existing > 1) return true;
    return false;
}

ResolvedStepLoc ResolveStepLoc(const StepTargetSpec& spec)
{
    if (spec.npcName && *spec.npcName)
    {
        const auto& idx = NewbieNpcIndex();
        auto it = idx.find(spec.npcName);
        if (it != idx.end())
        {
            const NpcEntryLite* pick = nullptr;
            if (it->second.size() == 1)
            {
                pick = &it->second[0];
            }
            else
            {
                // 同名 NPC：优先用写死链接里的地图名筛出唯一一只；筛不唯一就回退写死坐标
                for (size_t i = 0; i < it->second.size(); ++i)
                {
                    if (MapNameTable::NameOf(it->second[i].mapId) != spec.fallbackMap) continue;
                    if (pick) { pick = nullptr; break; }   // 同名同图多只也不猜
                    pick = &it->second[i];
                }
            }
            if (pick)
            {
                ResolvedStepLoc r;
                r.mapName = MapNameTable::NameOf(pick->mapId);
                if (r.mapName.empty()) r.mapName = spec.fallbackMap;
                r.x = pick->x;
                r.y = pick->y;
                // 同名多图（东海渔村/地府/云来酒店…）链接首段改用图号，寻路一定落到这只 NPC 所在的图
                r.linkKey = MapNameHasMultipleFiles(r.mapName) ? std::to_string(pick->mapId) : r.mapName;
                return r;
            }
        }
    }
    // 名字查不到，或同名多候选且无法用地图名区分：才回到写死坐标兜底
    ResolvedStepLoc r;
    r.mapName = spec.fallbackMap ? spec.fallbackMap : "";
    r.linkKey = r.mapName;
    r.x = spec.fallbackX;
    r.y = spec.fallbackY;
    return r;
}

void ReplaceAllText(std::string& s, const std::string& from, const std::string& to)
{
    if (from.empty()) return;
    std::size_t pos = 0;
    while ((pos = s.find(from, pos)) != std::string::npos)
    {
        s.replace(pos, from.size(), to);
        pos += to.size();
    }
}

std::string BuildGuideText(const char* tpl, const StepTargetSpec& spec, int step, int count)
{
    const ResolvedStepLoc loc = ResolveStepLoc(spec);
    std::string s = tpl ? tpl : "";
    ReplaceAllText(s, "@MAP@",  loc.mapName);
    ReplaceAllText(s, "@LINK@", loc.linkKey);
    ReplaceAllText(s, "@X@",    std::to_string(loc.x));
    ReplaceAllText(s, "@Y@",    std::to_string(loc.y));

    if (step == 14 || step == 17)
    {
        char buf[2048];
        std::snprintf(buf, sizeof(buf), s.c_str(), count);
        return ToUtf8Auto(buf);
    }
    return ToUtf8Auto(s.c_str());
}

struct QuestData
{
    int progress = 1;
    int dayan = 0;     // 大雁塔杀敌次数（lua self.大雁杀敌）
    int ghost = 0;     // 钟馗抓鬼次数（lua self.抓鬼）
    int initTalk = 0;  // 首次上线初始对话（lua self.初始对话，只有 0/1）
    bool valid = false;
};

long long Rid(RoleInfo& r)
{
    long long id = r.DBNum("id");
    if (id <= 0) id = r.DataNum("id");
    return id;
}

int Level(RoleInfo& r)
{
    long long lv = r.DataNum("等级");
    if (lv <= 0) lv = r.DBNum("等级");
    return (int)lv;
}

QuestData Load(long long rid)
{
    QuestData d;
    LuaValue v;
    if (!QuestStore::ReadData(rid, kQuestName, &v)) return d;
    d.progress = (int)v[U("进度")].AsNum();
    if (d.progress <= 0) d.progress = 1;
    d.dayan = (int)v[U("大雁杀敌")].AsNum();
    d.ghost = (int)v[U("抓鬼")].AsNum();
    d.initTalk = (int)v[U("初始对话")].AsNum();
    d.valid = true;
    return d;
}

bool Save(long long rid, const QuestData& d)
{
    LuaValue v = LuaValue::Tab();
    v.Set(U("进度"), LuaValue::Num(d.progress));
    v.Set(U("大雁杀敌"), LuaValue::Num(d.dayan));
    v.Set(U("抓鬼"), LuaValue::Num(d.ghost));
    v.Set(U("初始对话"), LuaValue::Num(d.initTalk));
    return QuestStore::WriteData(rid, kQuestName, v);
}

void Say(std::string* chat, const std::string& s)
{
    if (!chat) return;
    if (!chat->empty()) *chat += "\n";
    *chat += "#Y【系统】#W" + s;
}

// lua 接口:提示窗口(...) = 窗口层:提示窗口(中央提示列表 + sysmsg 音效) + 界面层:添加聊天
//   → chat 与 popup 各记一行，弹窗侧按 lua 原文弹（不带 C++ 的 【系统】 前缀）
void SayPop(std::string* chat, std::string* popup, const std::string& s)
{
    Say(chat, s);
    if (!popup) return;
    if (!popup->empty()) *popup += "\n";
    *popup += s;
}

// lua 接口:常规提示(...) = 窗口层:提示窗口(...) —— 只弹中央提示，不写聊天框
void SayNotice(std::string* popup, const std::string& s)
{
    if (!popup) return;
    if (!popup->empty()) *popup += "\n";
    *popup += s;
}

// lua 接口:添加物品(t) 的提示原文：
//   数量>1 → '#Y你获得了#G'..名称..'*'..数量；否则 '#Y你获得了#G'..(原名 or 名称)
void SayGotItem(std::string* chat, std::string* popup, const char* name, int count)
{
    char buf[160];
    if (count > 1)
        std::snprintf(buf, sizeof(buf), "#Y你获得了#G%s*%d", name, count);
    else
        std::snprintf(buf, sizeof(buf), "#Y你获得了#G%s", name);
    SayPop(chat, popup, buf);
}

// lua 接口:添加经验(n) → 提示窗口('#Y你获得了#R'..n..'#Y点经验')
void SayGotExp(std::string* chat, std::string* popup, long long n)
{
    char buf[96];
    std::snprintf(buf, sizeof(buf), "#Y你获得了#R%lld#Y点经验", n);
    SayPop(chat, popup, buf);
}

// ---------------------------------------------------------------------------
//  lua 任务:添加奖励(玩家) —— 按「刚完成的那一步」发奖励
//  未接入的系统（称谓/召唤/领养窗口/装备生成）用提示代替，不吞掉进度
//  师门技能已接「技能」表（法术指导员那一步真正写入 15 个技能）
// ------------------------------------------------------------------------------------------------------------------------------------------
void Grant(RoleInfo& role, int step, std::string* chat, std::string* popup)
{
    const long long rid = Rid(role);
    // lua 添加奖励里每一次 添加任务经验 都是一条 提示窗口（「你获得了X点经验」）。
    // 升级本身 lua 只发 rpc:添加特效('level_up')，没有文字 → 这里不再拼「等级提升到 N 级」。
    auto exp = [&](long long n) {
        if (n <= 0) return;
        const long long before = role.DataNum("等级");
        RoleAddExp(role, n);
        RoleSaveData(role, nullptr);
        // lua 新手剧情每一处都是 添加任务经验(N) → 接口:添加经验 + 参战召唤兽 1.5 倍
        // （对象\角色\接口.lua:1090；新手第 2 步刚发的 小五叶/小浪淘沙 就是那只参战兽）
        SummonStore::GrantBattleExp(rid, n, 1.5,
                                    role.DataNum("等级"), (int)role.DataNum("转生"));
        const long long after = role.DataNum("等级");
        if (after > before)
            Log("[QUEST] 新手剧情 经验 +%lld，升级 %lld→%lld（lua 侧播 level_up 特效）\n",
                n, before, after);
        SayGotExp(chat, popup, n);
    };
    auto item = [&](const char* name, int count) {
        const std::string err = ItemStore::AddNamed(rid, ToUtf8Auto(name), count);
        if (err.empty())
        {
            SayGotItem(chat, popup, name, count);
        }
        else
        {
            // lua：物品_添加 失败走「包裹放不下」的提示；这里保留 C++ 诊断行，只进聊天
            char buf[256];
            std::snprintf(buf, sizeof(buf), "#R物品发放失败：%s（%s）", name, err.c_str());
            Say(chat, buf);
        }
    };

    switch (step)
    {
    case 1:
        item("游侠盟锦囊", 1);
        {
            // lua 玩家:添加称谓('游侠盟小虾米') → 称谓.lua 角色_添加称谓：
            //   入称谓列表 + 设为当前称谓 + rpc:提示窗口('#Y恭喜你获得了一个新的称谓：'..t)
            //   （后面那句 玩家:更换称谓 只是再设一次当前，没有提示）
            bool isNew = false;
            std::string tErr;
            if (AddTitle(role, "游侠盟小虾米", &isNew, &tErr) && isNew)
                SayPop(chat, popup, "#Y恭喜你获得了一个新的称谓：游侠盟小虾米");
            else if (!isNew && !tErr.empty())
                Log("[QUEST] 新手剧情 添加称谓失败：%s\n", tErr.c_str());
        }
        exp(5000);
        break;
    case 2:
        exp(8000);
        {
            // lua task\新手剧情.lua:681-682：玩家:添加召唤(生成召唤{名称=...})
            //   接口.lua:1401-1407 → 每条 '#Y你获得了#G'..名称；失败 '#Y已达到携带上限'
            std::string e1, e2;
            const int s1 = SummonStore::AddNamed(rid, "小五叶", 0, &e1);
            const int s2 = SummonStore::AddNamed(rid, "小浪淘沙", 0, &e2);
            if (s1 > 0) SayPop(chat, popup, "#Y你获得了#G小五叶");
            else        SayPop(chat, popup, "#Y已达到携带上限");
            if (s2 > 0) SayPop(chat, popup, "#Y你获得了#G小浪淘沙");
            else        SayPop(chat, popup, "#Y已达到携带上限");
            if (s1 <= 0 || s2 <= 0)
                Log("[QUEST] 新手剧情 召唤兽发放失败：%s / %s\n", e1.c_str(), e2.c_str());
        }
        item("召唤兽内丹", 1);
        item("召唤兽内丹", 1);
        break;
    case 3:
        exp(10000);
        break;
    case 4:
        item("宠物口粮", 50);
        RoleRecalcStats(role, true);
        RoleSaveData(role, nullptr);
        Say(chat, "#G气血/魔法已全部恢复。");   // lua 双加 没有提示窗口，只进聊天
        exp(12000);
        break;
    case 5:
        item("金针", 50);
        item("八角莲叶", 50);
        exp(20000);
        break;
    case 6:
        exp(30000);
        break;
    case 7:
        exp(69835);
        break;
    case 8:
        RoleRecalcStats(role, true);
        RoleSaveData(role, nullptr);
        Say(chat, "#G气血/魔法已全部恢复。");   // lua 双加 没有提示窗口
        exp(69835);
        break;
    case 9:
        item("月见草", 50);
        item("凤凰尾", 50);
        exp(69835);
        break;
    case 10:
        // lua 是 添加物品(两件新手装备) → 会各弹一条「你获得了…」；
        //   本工程装备生成未接入，所以不冒充弹窗，只进聊天
        Say(chat, "#G冯铁匠送你新手武器与项链（装备生成未接入，仅记录）");
        exp(69835);
        break;
    case 11:
        Say(chat, "#G服装店老板送你新手防具（装备生成未接入，仅记录）");
        exp(69835);
        break;
    case 12:
        // lua 是两条独立 生成物品{高级飞行旗,数量=1} → 两行「你获得了#G高级飞行旗」
        item("高级飞行旗", 1);
        item("高级飞行旗", 1);
        exp(69835);
        break;
    case 13:
        exp(69835);
        break;
    case 14:
        exp(69835);
        break;
    case 15:
        exp(1000000);
        break;
    case 16:
        break;
    case 17:
        exp(794239);
        break;
    default:
        break;
    }
}

// lua 任务:完成进度(玩家, p)：只有 当前==p-1 才生效 → 发旧进度奖励 → 进度 p
//   进度/完成本身在 lua 只 刷新追踪面板（没有提示窗口），所以这里只写聊天
bool Advance(RoleInfo& role, int target, std::string* chat, std::string* popup)
{
    const long long rid = Rid(role);
    QuestData d = Load(rid);
    if (!d.valid) return false;
    if (d.progress != target - 1)
    {
        Log("[QUEST] 新手剧情 进度不符：当前=%d 期望=%d\n", d.progress, target - 1);
        return false;
    }

    Grant(role, d.progress, chat, popup);
    d.progress = target;
    Save(rid, d);

    const char* alias = (d.progress >= 1 && d.progress <= kStepCount) ? kAlias[d.progress - 1] : "已完成";
    Log("[QUEST] 新手剧情 进度 %d → %d（%s）\n", target - 1, target, alias);
    Say(chat, (std::string("#G新手剧情：") + alias + "（进度 " + std::to_string(d.progress) + "/17）").c_str());

    // lua 原文是 `if self.进度 >= 17 then self:删除()`，
    // 但那会在 16→17 时就删掉任务，后面第 17 步的抓鬼计数与 794239 经验永远发不出来，
    // 与同文件 完成抓鬼→完成进度(18) 的设计自相矛盾。这里按「走到 18 才算完成」处理。
    if (d.progress >= kStepCount + 1)
    {
        QuestStore::DeleteQuest(rid, kQuestName);
        Say(chat, "#G【新手剧情】全部完成！");
    }
    return true;
}

// lua 任务:被动学习技能(玩家, n)：按 种族*1000+性别 的 _一法 学 15 个
//   返回本次新增数量；failed 非空表示有写库失败（调用方不要推进进度）
int LearnNewbieSkills(RoleInfo& role, std::string* chat, std::string* failed, std::string* popup)
{
    if (failed) failed->clear();
    const long long rid = Rid(role);
    const int race = (int)role.DataNumDefault("种族", role.DBNum("种族"));
    const int sex  = (int)role.DataNumDefault("性别", role.DBNum("性别"));
    const char* const* names = NewbieSkillSetOf(race * 1000 + sex);
    if (!names)
    {
        Say(chat, "#R技能表里没有这个种族/性别（" + std::to_string(race) + "/" +
                  std::to_string(sex) + "），无法学习师门技能。");
        if (failed) *failed = "no-skill-table";
        return 0;
    }

    int added = 0;
    std::string learned;
    for (int i = 0; i < 15; ++i)
    {
        std::string err;
        bool isNew = false;
        const bool ok = SkillStore::Add(rid, names[i], 1, &err, &isNew);
        if (ok && isNew)
        {
            ++added;
            if (!learned.empty()) learned += "、";
            learned += names[i];
            // lua 任务:被动学习技能 → 玩家:常规提示("恭喜你！你学会了#R" .. t[n] .. "#W。")
            //   常规提示 = 窗口层:提示窗口（中央提示 + sysmsg 音效），没有聊天行
            SayNotice(popup, std::string("恭喜你！你学会了#R") + names[i] + "#W。");
        }
        else if (!ok && !err.empty())
        {
            if (failed && !failed->empty()) *failed += "；";
            if (failed) *failed += std::string(names[i]) + "：" + err;
        }
    }

    if (!learned.empty())
        Log("[SKILL] 新手剧情 学会：%s（逐条按 lua 常规提示弹窗）\n", learned.c_str());
    else if (!failed || failed->empty())
        Say(chat, "#G这 15 个师门技能你已经全部学会了。");   // lua 重复学没有提示，这里只保留聊天说明
    if (failed && !failed->empty())
        Say(chat, "#R有技能写入失败#W：" + *failed);
    return added;
}

}   // namespace

namespace NewbieQuest
{

// 师门技能名表（供战斗里按外形种族挑技能用；_一法 表口径，key = 种族*1000 + 性别）
std::vector<std::string> SkillSetOf(int race, int sex)
{
    std::vector<std::string> out;
    const std::vector<const char*>* row = NewbieSkillSetVecOf(race * 1000 + sex);
    if (!row) return out;
    for (size_t i = 0; i < row->size(); ++i) {
        const char* nm = (*row)[i];
        if (nm && nm[0]) out.push_back(nm);
    }
    return out;
}

int Progress(long long roleId)
{
    QuestData d = Load(roleId);
    if (!d.valid) return 0;
    return d.progress;
}

std::string AliasOf(long long roleId)
{
    QuestData d = Load(roleId);
    if (!d.valid) return "";
    if (d.progress < 1 || d.progress > kStepCount) return "已完成";
    return kAlias[d.progress - 1];
}

std::string TrackText(long long roleId)
{
    QuestData d = Load(roleId);
    if (!d.valid || d.progress < 1) return "";
    if (d.progress > kStepCount) return "#G【新手剧情】已经全部完成。";

    const StepGuide& g = kGuides[d.progress - 1];
    const int cnt = (d.progress == 14) ? d.dayan : (d.progress == 17 ? d.ghost : 0);
    return BuildGuideText(g.track, g.target, d.progress, cnt);
}

// 任务窗详情直接给 RichText 富文本（支持 #m(...) 超链接段、#u 下划线、#r 换行），
// 所以这里不做任何标记清洗：lua 的 _说明 原文照搬，点链接走 main 注入的寻路回调。
std::string DetailText(long long roleId)
{
    QuestData d = Load(roleId);
    if (!d.valid || d.progress < 1) return "";
    if (d.progress > kStepCount) return "#G【新手剧情】已经全部完成。";

    const StepGuide& g = kGuides[d.progress - 1];
    const int cnt = (d.progress == 14) ? d.dayan : (d.progress == 17 ? d.ghost : 0);
    return BuildGuideText(g.detail, g.target, d.progress, cnt);
}

// lua 任务:任务上线(玩家)：首次上线 → 打开对话 + 添加任务经验(400,"新手剧情")
//   对话那条（打开对话("你好#35\nmenu\n", 2315, 10086)）依赖 lua 合成的对话对象 10086，
//   C++ 没有对应 NPC/选项，这里只对齐「400 任务经验 + 提示窗口」这条可见反馈。
//   添加任务经验 → 接口:添加经验 → rpc:提示窗口('#Y你获得了#R400#Y点经验')；lua 里升级本身无文字。
void OnLogin(RoleInfo& role, std::string* chat, std::string* popup)
{
    const long long rid = Rid(role);
    QuestData d = Load(rid);
    if (!d.valid || d.progress < 1) return;
    if (d.initTalk) return;          // lua self.初始对话 只在首次
    d.initTalk = 1;
    Save(rid, d);

    const long long before = (long long)Level(role);
    RoleAddExp(role, 400);
    RoleSaveData(role, nullptr);
    SummonStore::GrantBattleExp(rid, 400, 1.5,   // 同上：添加任务经验 的召唤兽那一半
                                role.DataNum("等级"), (int)role.DataNum("转生"));
    SayGotExp(chat, popup, 400);
    Log("[QUEST] 新手剧情 任务上线 首次上线 +400 任务经验（%lld→%lld 级）\n",
        before, (long long)Level(role));
}

bool OnNpcDialog(RoleInfo& role, const std::string& npcName, int mapId,
                     std::string* appendTalk, TransferReq* xfer, std::string* chat,
                     std::string* popup)
{
    const long long rid = Rid(role);
    QuestData d = Load(rid);
    if (!d.valid || d.progress < 1 || d.progress > kStepCount) return false;

    const int p = d.progress;
    const int lv = Level(role);

    // ---- 打开对话就推进的三步（lua 里无条件 完成进度）----
    if (p == 6 && npcName == "渔村村长")
    {
        Advance(role, 7, chat, popup);
        return true;
    }
    if (p == 13 && npcName == "一品侍卫")
    {
        Advance(role, 14, chat, popup);
        return true;
    }
    if (p == 16 && npcName == "钟馗" && mapId == 1122)
    {
        if (Advance(role, 17, chat, popup))
        {
            QuestData nd = Load(rid);
            nd.ghost = 0;
            Save(rid, nd);
        }
        return true;
    }

    // ---- 需要点菜单选项的步骤：把 lua 追加的那段 menu 机搬到台词末尾 ----
    if (!appendTalk) return false;

    // 旧版第 3 步“未接入”直接推进到 4：老存档进度 >3 但技能表为空时，仍给学习选项
    if (p > 3 && npcName == "法术指导员" && SkillStore::Count(rid) == 0)
    {
        *appendTalk = "1|学习技能\n2|我是来旅游的。";
        return true;
    }

    switch (p)
    {
    case 1:
        if (npcName == "御武盟盟主")
        {
            *appendTalk = "1|好呢！我正想向高手请教呢！\n2|算了，自己动手丰衣足食。";
            return true;
        }
        break;
    case 3:
        if (npcName == "法术指导员")
        {
            *appendTalk = "1|学习技能\n2|我是来旅游的。";
            return true;
        }
        break;
    case 4:
        if (npcName == "江湖郎中")
        {
            *appendTalk = "1|是啊，我伤的厉害，快救治我吧。\n2|算了，活泼着呢！没有什么大碍。";
            return true;
        }
        break;
    case 7:
        if (npcName == "渔夫" && lv < 10)
        {
            // lua _台词[6]：等级不到 10 级时渔夫不给去长安
            Say(chat, "#Y少侠，外面很危险！还是先找#Y渔村村长#W磨练磨练，将等级提升至10级后再来吧！");
            return true;
        }
        break;
    case 15:
        if (npcName == "索命鬼" && mapId == 1004)
        {
            *appendTalk = "1|我接受你的考验\n2|鬼才信你的话";
            return true;
        }
        break;
    default:
        break;
    }
    return false;
}

bool OnNpcMenu(RoleInfo& role, const std::string& npcName, int mapId,
                   const std::string& flag, TransferReq* xfer, std::string* chat,
                   std::string* popup)
{
    const long long rid = Rid(role);
    QuestData d = Load(rid);
    if (!d.valid || d.progress < 1 || d.progress > kStepCount) return false;

    const int p = d.progress;
    const int lv = Level(role);

    auto is1 = [&](const char* f) { return flag == f; };

    // 旧版第 3 步只提示“未接入”就直接推进到 4，导致老存档越过学技能。
    // 这类角色（进度 > 3 但「技能」表一条都没有）再点法术指导员时补学，不推进进度。
    if (p > 3 && npcName == "法术指导员" && is1("1") && SkillStore::Count(rid) == 0)
    {
        std::string failed;
        const int added = LearnNewbieSkills(role, chat, &failed, popup);
        Log("[SKILL] 老存档补学师门技能 added=%d failed=%s\n", added, failed.c_str());
        return true;
    }

    switch (p)
    {
    case 1:   // 御武盟盟主 → 加入
        if (npcName == "御武盟盟主" && is1("1")) { Advance(role, 2, chat, popup); return true; }
        if (npcName == "御武盟盟主" && is1("2"))
        {
            Say(chat, "#W算了，自己动手丰衣足食。");
            return true;
        }
        break;

    case 2:   // 宠物领养员：lua 菜单 i=='4'（对话在进度 2 时把 1| 换成 4|）→ 打开宠物领养窗口，
              //         领养返回 1/2 后再 完成进度(3)。窗口本身由 main 打开，这里只举手。
        if (npcName == "宠物领养员" && (is1("4") || is1("1")))
        {
            if (xfer) xfer->petAdopt = true;
            return true;
        }
        break;

    case 3:   // 法术指导员 → 学技能（lua 新手剧情:569-585：按 种族*1000+性别 学 15 个门派技能）
        if (npcName == "法术指导员" && is1("1"))
        {
            std::string failed;
            LearnNewbieSkills(role, chat, &failed, popup);

            // lua：学完 15 个后 完成进度(4)；写入失败保持进度 3，避免“没技能却推进剧情”
            if (failed.empty())
            {
                Advance(role, 4, chat, popup);
                return true;
            }
            Log("[SKILL] 法术指导员 学技能失败，进度保持 3：%s\n", failed.c_str());
            return true;
        }
        break;

    case 4:   // 江湖郎中 → 治疗
        if (npcName == "江湖郎中" && is1("1")) { Advance(role, 5, chat, popup); return true; }
        break;

    case 5:   // 药店老板(东海渔村 1210)
        if (npcName == "药店老板" && mapId == 1210 && is1("3")) { Advance(role, 6, chat, popup); return true; }
        break;

    case 7:   // 渔夫 → 去长安（要求 10 级）
        if (npcName == "渔夫" && is1("3"))
        {
            if (lv < 10)
            {
                Say(chat, "#R等级不足 10 级，渔夫不肯带你过海。");
                return true;
            }
            if (Advance(role, 8, chat, popup))
            {
                if (xfer)
                {
                    xfer->mapId = 1001;
                    xfer->gx = 342;
                    xfer->gy = 18;
                    xfer->pending = true;
                }
            }
            return true;
        }
        break;

    case 8:   // 酒店老板(长安 1030)
        if (npcName == "酒店老板" && mapId == 1030 && is1("4")) { Advance(role, 9, chat, popup); return true; }
        break;

    case 9:   // 药店老板(长安 1016)
        if (npcName == "药店老板" && mapId == 1016 && is1("3")) { Advance(role, 10, chat, popup); return true; }
        break;

    case 10:  // 冯铁匠
        if (npcName == "冯铁匠" && is1("3")) { Advance(role, 11, chat, popup); return true; }
        break;

    case 11:  // 服装店老板
        if (npcName == "服装店老板" && is1("3")) { Advance(role, 12, chat, popup); return true; }
        break;

    case 12:  // 杂货店老板
        if (npcName == "杂货店老板" && is1("2")) { Advance(role, 13, chat, popup); return true; }
        break;

    case 15:  // 索命鬼 → 进入战斗
        // lua 新手剧情.lua:649-654：i=="1" → 玩家:进入战斗('scripts/task/新手剧情.lua', NPC)
        //   战斗入口在 main.cpp（索命鬼 菜单选项 1 → npcBattleReq → EnterBattle），
        //   进度 15→16 由 lua 任务:战斗结束 的口径在 OnBattleEnd（胜利）里推进。
        //   这里不再「假判胜利」直接 Advance，避免点一下就把剧情战斗跳过。
        if (npcName == "索命鬼" && mapId == 1004 && is1("1")) return true;
        break;

    default:
        break;
    }
    return false;
}

bool OnPetAdopted(RoleInfo& role, std::string* chat, std::string* popup)
{
    // lua 任务:任务NPC菜单 → 宠物领养员 i=='4'：领养/替换成功且 self.进度 == 2 → 完成进度(3)
    QuestData d = Load(Rid(role));
    if (!d.valid || d.progress != 2) return false;
    return Advance(role, 3, chat, popup);
}

bool OnBattleEnd(RoleInfo& role, int mapId, bool win, std::string* chat,
                 std::string* popup)
{
    const long long rid = Rid(role);
    QuestData d = Load(rid);
    if (!d.valid) return false;

    // lua 任务:玩家战斗结束 —— 地图 1004（大雁塔）打满 5 场
    if (mapId == 1004 && win && d.progress == 14)
    {
        d.dayan += 1;
        Save(rid, d);
        char buf[120];
        std::snprintf(buf, sizeof(buf), "#G大雁塔杀敌 %d/5 场", d.dayan);
        Say(chat, buf);
        if (d.dayan >= 5) Advance(role, 15, chat, popup);
        return true;
    }
    // lua 任务:战斗结束 —— 索命鬼胜利（进度 15）
    if (mapId == 1004 && win && d.progress == 15)
    {
        Advance(role, 16, chat, popup);
        return true;
    }
    // 钟馗抓鬼 10 次（进度 17）
    if (d.progress == 17 && win)
    {
        d.ghost += 1;
        Save(rid, d);
        char buf[120];
        std::snprintf(buf, sizeof(buf), "#G钟馗抓鬼 %d/10 次", d.ghost);
        Say(chat, buf);
        if (d.ghost >= 10) Advance(role, 18, chat, popup);
        return true;
    }
    return false;
}

}   // namespace NewbieQuest


