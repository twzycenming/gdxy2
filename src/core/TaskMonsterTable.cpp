// 任务怪表工具实现：由 main.cpp 原样搬出（B2 拆分）
// 红线：
//   1) 函数体一行未改，只去掉了 static 链接属性；
//   2) TaskMonsterScriptOfQuest / QuestNameOfScript 里的 static std::string 缓冲
//      **必须保留 static** —— 返回值是 buf.c_str()，去掉 static 就是返回悬垂指针；
//   3) MakeTaskMonsterInfo 里的 rand() 调用顺序一字未动（决定刷怪点，不能乱）。

#include "core/TaskMonsterTable.hpp"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <string.h>
#include <vector>

#include "utils.hpp"            // Log
#include "gdmap.hpp"            // GDMap（只解析 .map，不建纹理）
#include "core/MapUtil.hpp"     // MapPathById
#include "core/TaskMonster.hpp" // TaskSpawnRule / TaskMonster::SpawnRule*
#include "core/QuestCatalog.h"  // QuestDef / QuestCatalog::FindByName / All / Count
#include "core/MapNameTable.hpp"
#include "core/RandomName.hpp"

// ==================== NPC 给完任务的「动态台词」（对齐 lua） ====================
// lua 打海盗.lua:42 生成怪物 之后，NPC菜单 那句 return 是：
//     string.format('最近发现#G%s#W有海盗出没，请到渔村外击退#G#u%s#W#u。', r.位置, r.怪名)
//   r.位置 = '图名(X,Y)'（map:取随机坐标 出来的真坐标）
//   r.怪名 = _随机名称(3)
// 这三件事本工程在接任务时就一次算好并写进任务存档（QuestStore::SetMonsterInfo），
// 刷怪（SpawnTaskMonsters）再读回来，所以「台词里说的那只怪」就是「图上刷出来的那只」。

// QuestCatalog 的 script 是相对 task 目录（"打海盗.lua" / "日常\\日常_抓鬼任务.lua"），
// TaskMonsterData 的 script 是 "scripts/task/..."，这里做一次换算
const char* TaskMonsterScriptOfQuest(const char* questName)
{
    const QuestDef* d = QuestCatalog::FindByName(questName);
    if (!d || !d->script || !*d->script) return nullptr;
    static std::string buf;          // 返回 c_str()，缓冲生命周期靠 static
    buf = "scripts/task/";
    for (const char* p = d->script; *p; ++p) buf += (*p == '\\') ? '/' : *p;
    return buf.c_str();
}

// QuestCatalog 里 script 反查任务名（SpawnTaskMonsters 读任务存档用）
const char* QuestNameOfScript(const char* taskScript)
{
    if (!taskScript || !*taskScript) return nullptr;
    static std::string norm;         // 同上，靠 static 保住缓冲
    norm = taskScript;
    if (norm.compare(0, 12, "scripts/task") == 0) norm = norm.substr(13);   // "scripts/task/" → ""
    const QuestDef* all = QuestCatalog::All();
    for (int i = 0; i < QuestCatalog::Count(); ++i) {
        std::string s = all[i].script ? all[i].script : "";
        for (char& c : s) if (c == '\\') c = '/';
        if (s == norm) return all[i].name;
    }
    return nullptr;
}

// 取任务刷怪规则里该脚本的目标图，再在图上随机一个可走格（lua 地图:随机坐标）
//   只解析 .map 数据、不建纹理 → GDMap::init 的 renderer 传 nullptr 即可
bool MakeTaskMonsterInfo(const char* script, QuestStore::MonsterInfo* mi)
{
    if (!script || !*script || !mi) return false;
    const TaskSpawnRule* rule = nullptr;
    for (int i = 0; i < TaskMonster::SpawnRuleCount(); ++i) {
        const TaskSpawnRule* r = TaskMonster::SpawnRuleAt(i);
        if (r && r->script && strcmp(r->script, script) == 0) { rule = r; break; }
    }
    if (!rule || rule->mapId <= 0) return false;

    const std::string path = MapPathById(rule->mapId);
    if (path.empty()) { Log("[NPC] 任务怪目标图 %d 找不到地图文件\n", rule->mapId); return false; }

    GDMap tmp;
    tmp.init(path, nullptr);
    if (tmp.width <= 0 || tmp.height <= 0) {
        Log("[NPC] 任务怪目标图 %d 地图数据读失败\n", rule->mapId);
        return false;
    }
    const int cols = tmp.width / 20, rows = tmp.height / 20;
    int gx = 0, gy = 0;
    bool ok = false;
    // 两轮：先挑「可走 + 没被遮罩盖住 + 离地图边缘 8 格」的格（边缘几格常是黑边/未绘制），
    // 挑不到再放宽到「可走」即可
    for (int round = 0; round < 2 && !ok; ++round) {
        for (int t = 0; t < 400; ++t) {
            const int mgx = (cols > 16) ? 8 : 3;
            const int mgy = (rows > 16) ? 8 : 3;
            const int spanX = (cols > 2 * mgx) ? cols - 2 * mgx : 1;
            const int spanY = (rows > 2 * mgy) ? rows - 2 * mgy : 1;
            int cx = mgx + rand() % spanX;
            int cy = mgy + rand() % spanY;
            if (tmp.astar_has_point(cy * 1000 + cx)) continue;   // has_point = 障碍，跳过
            if (round == 0 && tmp.IsCellObscured(cx, cy)) continue;   // 别刷在石头/树/房子底下
            gx = cx; gy = cy; ok = true; break;
        }
    }
    if (!ok) { Log("[NPC] 任务怪目标图 %d 找不到可走格\n", rule->mapId); return false; }

    mi->mapId = rule->mapId;
    mi->gx    = gx;
    // lua 地图:随机坐标() 返回值是「格，y 从地图底边算」：
    //   local x,y = math.random(宽度), math.random(高度)   -- y 是顶部行
    //   return x, self.高度 - y                            -- 对外返回底边坐标
    // 这里 cy 是顶部行，必须翻成底边坐标再写任务数据，否则任务提示的 y
    // 会和玩家 HUD / 小地图的底边坐标上下颠倒。
    mi->gy    = rows - gy;
    // lua self.位置 = string.format('%s(%d,%d)', map.名称, X, Y)；X/Y 与玩家坐标同一口径
    mi->loc   = MapNameTable::NameOf(rule->mapId) + "(" + std::to_string(gx) + "," + std::to_string(mi->gy) + ")";
    mi->name  = RandomName::Gen(3);          // lua self.怪名 = _随机名称(3)
    // lua 打海盗.lua: self.时间 = os.time() + ttl（ttl 来自 TaskMonsterData 的该脚本行）
    mi->expireAt = (rule->ttlSec > 0) ? (long long)time(nullptr) + rule->ttlSec : 0;
    mi->valid = true;
    return true;
}

// 把 lua string.format 的模板填上。
//   普通台词（打海盗/抓鬼/修罗/鬼王…）：%s 依次是 位置、怪名（各脚本自己的顺序，照旧）
//   带地图链接的台词（模板里有 #m({%s,%s,%s})%s#m，如 打图任务）：
//     lua 是 string.format(tpl, self.位置, map.名称, self.坐标.x, self.坐标.y, self.怪名, 剩余分钟)
//     即 %s 依次 位置 / 地图名 / 格x / 格y / 怪名，%d 是剩余分钟 —— 按这个顺序填，
//     否则会出现 #m({张三丰,,}) 这种「怪名跑到地图名槽位、链接文字为空」的坏链接。
namespace
{
int MinutesLeft(long long expireAt)
{
    if (expireAt <= 0) return 0;
    long long left = expireAt - (long long)time(nullptr);
    if (left < 0) left = 0;
    return (int)(left / 60);
}

std::string FillByArgs(const char* tmpl, const std::vector<std::string>& args)
{
    std::size_t ai = 0;
    std::string out;
    for (const char* p = tmpl; *p; ++p) {
        if (p[0] == '%' && p[1] == '%') { out += '%'; ++p; continue; }
        if (p[0] == '%' && (p[1] == 's' || p[1] == 'd' || p[1] == 'u')) {
            out += (ai < args.size()) ? args[ai] : std::string();
            ++ai;
            ++p;
            continue;
        }
        out += *p;
    }
    return out;
}
}   // namespace

std::string FillQuestTalk(const char* tmpl, const QuestStore::MonsterInfo& mi)
{
    if (!tmpl || !*tmpl) return std::string();
    std::vector<std::string> args;
    if (strstr(tmpl, "#m({") != nullptr)
    {
        args.push_back(mi.loc);                                             // self.位置
        args.push_back(mi.mapId > 0 ? MapNameTable::NameOf(mi.mapId) : std::string());   // map.名称
        args.push_back(std::to_string(mi.gx));                              // self.坐标.x
        args.push_back(std::to_string(mi.gy));                              // self.坐标.y
        args.push_back(mi.name);                                            // self.怪名
        args.push_back(std::to_string(MinutesLeft(mi.expireAt)));           // 剩余分钟
    }
    else
    {
        // lua 鬼王任务 台词（NpcMenuAction '从地府逃出去的#G#u%s#W#u…在#Y%s#W…'）
        // 参数顺序是 怪名在前、位置在后；其余日常台词都是 位置在前、怪名在后。
        if (strstr(tmpl, "从地府逃出去的") != nullptr)
        {
            args.push_back(mi.name);
            args.push_back(mi.loc);
        }
        else
        {
            args.push_back(mi.loc);
            args.push_back(mi.name);
        }
    }
    return FillByArgs(tmpl, args);
}

std::string FillQuestTalk(const char* tmpl, const std::string& loc, const std::string& monName)
{
    if (!tmpl || !*tmpl) return std::string();
    return FillByArgs(tmpl, std::vector<std::string>{ loc, monName });
}
