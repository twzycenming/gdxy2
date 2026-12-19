#include "world/NpcSpawner.h"

#include <stdio.h>
#include <algorithm>
#include <unordered_map>
#include <ctime>

#include "core/utils.hpp"    // Log
#include "core/MapUtil.hpp"  // MapIdFromPath
#include "core/DatabaseInit.hpp"   // U()：UTF-8 键名转字节

#include "core/TaskMonster.hpp"
#include "core/TaskMonsterTable.hpp"
#include "core/QuestStore.hpp"
#include "core/QuestNpc.hpp"
#include "core/StoryQuest.hpp"
#include "core/QuestChain.hpp"
#include "core/Xunfang.hpp"
#include "core/Digong.hpp"
#include "core/Datu.hpp"
#include "core/IslandFind.hpp"
#include "core/Disha.hpp"
#include "core/FieldEvent.hpp"
#include "core/Shimen.hpp"
#include "core/MapNameTable.hpp"
#include "core/RandomName.hpp"
#include "core/GangQuest.hpp"

// C2 拆分：原 main.cpp 第 1667~2542 行的「NPC 生成 / 任务刷新」lambda 族（11 个），
// 逐字搬出，只把它们引用的 main 局部状态换成 NpcSpawnCtx 的引用，逻辑未改。
// 调用点仍在原来的位置（初始化 + 切图 + 任务怪补刷）。

void ScatterPlayers(NpcSpawnCtx& c)
{
    auto& renderer   = c.renderer;
    auto& font       = c.font;
    auto& map        = c.map;
    auto& roleId     = c.roleId;
    auto& npcList    = c.npcList;
    auto& simPlayer  = c.simPlayer;
    auto& questWindow    = c.questWindow;
    auto& questNpcReq    = c.questNpcReq;
    auto& currentMapFile = c.currentMapFile;
    if (!map) return;
    int wpx = map->width, hpx = map->height;
    int cellRows = hpx / 20, cellCols = wpx / 20;
    const int EDGE_MARGIN = 96;                       // 离地图边缘至少 96px（免得人贴在边线上、身子出图）
    std::vector<int> cells;                           // 可走点（id = 行*1000 + 列）
    cells.reserve((size_t)cellRows * cellCols / 2 + 16);
    for (int ii = 0; ii < cellRows; ++ii) {
        int py = ii * 20 + 10;
        if (py < EDGE_MARGIN || py > hpx - EDGE_MARGIN) continue;
        for (int jj = 0; jj < cellCols; ++jj) {
            int px = jj * 20 + 10;
            if (px < EDGE_MARGIN || px > wpx - EDGE_MARGIN) continue;
            int id = ii * 1000 + jj;
            if (!map->astar_has_point(id)) cells.push_back(id);   // has_point = 障碍，取反才是可走
        }
    }
    if (cells.empty()) { Log("[SIM] 本图没有可投放的可走点，跳过撒点\n"); return; }
    // 彼此最小间距随地图大小自适应：短边的 1/6
    float spread  = (float)std::min(wpx, hpx) / 6.0f;
    float spread2 = spread * spread;
    std::vector<std::pair<float,float>> used;
    used.reserve(16);
    int placed = 0;
    for (auto& npc : npcList) {
        if (npc.type != NpcType::Player) continue;
        if (&npc == simPlayer) continue;              // 被跟随的那个不动
        float px = 0, py = 0;
        for (int t = 0; t < 200; ++t) {
            int id = cells[rand() % (int)cells.size()];
            px = (float)((id % 1000) * 20 + 10);
            py = (float)((id / 1000) * 20 + 10);
            bool ok = true;
            for (auto& u : used) {
                float dx = px - u.first, dy = py - u.second;
                if (dx * dx + dy * dy < spread2) { ok = false; break; }
            }
            if (ok) break;
        }
        used.push_back({ px, py });
        npc.worldX = px / 20.0f;
        npc.worldY = py / 20.0f;
        npc.homeX = npc.spawnX = npc.worldX * 20.0f;
        npc.homeY = npc.spawnY = npc.worldY * 20.0f;
        npc.path.clear(); npc.pathIdx = 0; npc.walking = false;
        npc.wanderTimer = 0.3f + (rand() % 20) / 10.0f;
        // 不在这里同步 EnsureLoaded：10 个模拟玩家各带 run/walk/stand 三套动画，
        // 进图前一次性解码会常驻几十 MB。交给主循环按距离懒加载，离开视野再释放。
        Log("[SIM] 投放#%d %s -> 格(%.1f,%.1f) 像素(%.0f,%.0f)\n",
            placed + 1, npc.name.c_str(), npc.worldX, npc.worldY, px, py);
        ++placed;
    }
    Log("[SIM] 随机投放模拟玩家 %d 个（本图可走点 %d 个，最小间距 %.0fpx）\n",
        placed, (int)cells.size(), spread);
}

// 按一条刷怪规则往本图刷任务怪。
//   第 1 只固定落在任务存档里记下的坐标 —— 也就是任务栏 / 任务详情里写的那个点，
//   这样玩家走到那个坐标一定能看到怪（旧实现在这里还会再判一次「可走 + 没被遮罩」，
//   判失败就换成随机点，于是任务栏坐标那格空着，玩家找不到怪）。
static int SpawnTaskMonstersOfRule(NpcSpawnCtx& c, int mapId, const TaskSpawnRule* r,
                                   const QuestStore::MonsterInfo& mi, bool hasInfo)
{
    auto& map     = c.map;
    auto& npcList = c.npcList;
    if (!map || !r || !r->script) return 0;
    int shapeN = 0;
    while (shapeN < 4 && r->shapes[shapeN] > 0) ++shapeN;
    if (shapeN <= 0) return 0;

    int tn = 0;
    const TaskUnitTpl* tpls = TaskMonster::UnitsForScript(r->script, &tn);
    const int spawnN   = 2;
    const int cellCols = map->width  / 20;
    const int cellRows = map->height / 20;
    int spawned = 0;
    for (int i = 0; i < spawnN; ++i)
    {
        int gx = 0, gy = 0, ok = 0;
        // QuestStore::MonsterInfo 里的 gy 是 lua 坐标（y 从底边算）；
        // NpcInfo::worldY / astar 格 id 是顶部原点，所以这里翻成 topY。
        if (i == 0 && hasInfo && mi.gx > 0 && mi.gy > 0 && mi.gy < cellRows)
        {
            gx = mi.gx;
            gy = cellRows - mi.gy;
            ok = 1;     // 任务记下的那只：无条件落在记下的格子（lua 随机坐标 已保证可走）
        }
        for (int round = 0; round < 2 && !ok; ++round) {
            for (int t = 0; t < 200; ++t) {
                const int mgx = (cellCols > 16) ? 8 : 3;   // 离边缘 8 格（边缘常是黑边）
                const int mgy = (cellRows > 16) ? 8 : 3;
                const int spanC = (cellCols > 2 * mgx) ? cellCols - 2 * mgx : 1;
                const int spanR = (cellRows > 2 * mgy) ? cellRows - 2 * mgy : 1;
                int cx = mgx + rand() % spanC;
                int cy = mgy + rand() % spanR;
                if (map->astar_has_point(cy * 1000 + cx)) continue;   // has_point = 障碍
                if (round == 0 && map->IsCellObscured(cx, cy)) continue;
                gx = cx; gy = cy; ok = 1; break;
            }
        }
        if (!ok) { Log("[TASKMON] 图 %d 找不到可走点，跳过刷怪\n", mapId); break; }

        NpcInfo npc;
        npc.id      = r->shapes[rand() % shapeN];
        npc.type    = NpcType::Static;        // 任务怪站桩（lua 里它没有 NPC更新 就不动）
        // 名字：有任务记录就用 lua 的 怪名（_随机名称），否则用模板名
        npc.name    = (hasInfo && !mi.name.empty()) ? mi.name
                      : ((tn > 0) ? tpls[0].name : "任务怪");
        npc.script  = r->script;
        npc.avatarId = npc.id;
        npc.isTaskMon   = true;
        npc.taskScript  = r->script;
        npc.ttl         = (float)r->ttlSec;
        npc.worldX = (float)gx;
        npc.worldY = (float)gy;
        npc.homeX = npc.spawnX = npc.worldX * 20.0f;
        npc.homeY = npc.spawnY = npc.worldY * 20.0f;
        Log("[TASKMON] 刷怪 #%d 图%d %s 外形%d 格(%d,%d) 顶部格(%d,%d) 存活%ds 脚本=%s\n",
            i + 1, mapId, npc.name.c_str(), npc.id, gx, cellRows - gy, gx, gy, r->ttlSec, r->script);
        npcList.push_back(std::move(npc));
        ++spawned;
    }
    return spawned;
}

void SpawnTaskMonsters(NpcSpawnCtx& c, int mapId)
{
    auto& npcList = c.npcList;
    for (auto it = npcList.begin(); it != npcList.end(); ) {
        if (it->isTaskMon) it = npcList.erase(it);
        else ++it;
    }
    if (!c.map) return;

    // lua 口径：任务怪是「接任务时的 生成怪物」刷出来的 → 只有身上真带着这条任务才刷。
    // 一张图可能挂多条刷怪规则（长安 1001 就有 修罗 / 抓鬼 / 鬼王 三条），
    // 旧实现 RuleForMap 只取第一条（修罗），于是接了抓鬼却在图上刷的是修罗怪，
    // 任务栏写的那个坐标始终没有抓鬼怪 → 任务做不了。
    int spawned = 0;
    for (int i = 0; i < TaskMonster::SpawnRuleCount(); ++i)
    {
        const TaskSpawnRule* r = TaskMonster::SpawnRuleAt(i);
        if (!r || !r->script || r->mapId != mapId) continue;
        const char* qn = QuestNameOfScript(r->script);
        if (!qn) continue;
        if (!QuestStore::HasQuest(c.roleId, qn)) continue;
        QuestStore::MonsterInfo mi;
        const bool hasInfo = QuestStore::GetMonsterInfo(c.roleId, qn, &mi);
        Log("[TASKMON] 图%d 刷怪规则 %s 命中（任务「%s」在身）\n", mapId, r->script, qn);
        spawned += SpawnTaskMonstersOfRule(c, mapId, r, mi, hasInfo);
    }
    if (spawned <= 0)
        Log("[TASKMON] 图 %d 没有「身上带着的」任务怪规则，本图不刷任务怪\n", mapId);

    // erase / push_back 都会让 simPlayer 指向的旧元素失效 → 重新定位
    c.simPlayer = nullptr;
    for (auto& npc : npcList)
        if (npc.type == NpcType::Player) { c.simPlayer = &npc; break; }
}

void EnsureTaskMonsters(NpcSpawnCtx& c, int mapId)
{
    if (!c.map) return;
    int spawned = 0;
    for (int i = 0; i < TaskMonster::SpawnRuleCount(); ++i)
    {
        const TaskSpawnRule* r = TaskMonster::SpawnRuleAt(i);
        if (!r || !r->script || r->mapId != mapId) continue;
        const char* qn = QuestNameOfScript(r->script);
        if (!qn || !QuestStore::HasQuest(c.roleId, qn)) continue;
        int alive = 0;
        for (auto& npc : c.npcList)
            if (npc.isTaskMon && npc.taskScript == r->script && npc.visible) ++alive;
        if (alive > 0) continue;
        QuestStore::MonsterInfo mi;
        const bool hasInfo = QuestStore::GetMonsterInfo(c.roleId, qn, &mi);
        spawned += SpawnTaskMonstersOfRule(c, mapId, r, mi, hasInfo);
        Log("[TASKMON] 补刷 %s（本图已无该脚本的任务怪，任务「%s」还在）\n", r->script, qn);
    }
    if (spawned > 0)
    {
        c.simPlayer = nullptr;
        for (auto& npc : c.npcList)
            if (npc.type == NpcType::Player) { c.simPlayer = &npc; break; }
    }
}

void RefreshGangWuguan(NpcSpawnCtx& c)
{
    auto& renderer   = c.renderer;
    auto& font       = c.font;
    auto& map        = c.map;
    auto& roleId     = c.roleId;
    auto& npcList    = c.npcList;
    auto& simPlayer  = c.simPlayer;
    auto& currentMapFile = c.currentMapFile;
    if (roleId <= 0 || !c.map) return;
    const std::string qName = "日常_帮派任务";

    auto relink = [&]() {
        simPlayer = nullptr;
        for (auto& n : npcList)
            if (n.type == NpcType::Player) { simPlayer = &n; break; }
    };
    auto dropNpc = [&]() {
        bool changed = false;
        for (auto it = npcList.begin(); it != npcList.end(); )
        {
            if (it->questNpc == qName) { it = npcList.erase(it); changed = true; }
            else ++it;
        }
        if (changed) relink();
    };

    if (!QuestStore::HasQuest(roleId, qName)) { dropNpc(); return; }
    GangQuest::State st;
    if (!GangQuest::Load(roleId, st) || !st.has) { dropNpc(); return; }
    // 只有分类 8、且千里眼已经收过钱（位置不再是「千里眼」）才召武官
    if (st.cat != 8 || st.posText == "千里眼" || st.posText.empty()) { dropNpc(); return; }

    QuestStore::MonsterInfo mi;
    if (!GangQuest::WuguanInfo(roleId, &mi.name, &mi.mapId, &mi.expireAt))
    { dropNpc(); return; }

    const int curMap = MapIdFromPath(currentMapFile);
    if (mi.mapId != curMap) { dropNpc(); return; }   // 武官在别的图：本图不生成

    const long long now = (long long)time(nullptr);
    if (mi.expireAt > 0 && mi.expireAt <= now)
    {
        Log("[GANGQ] 武官到期（%s），撤掉并结束分类8\n", mi.loc.c_str());
        dropNpc();
        return;
    }

    bool exists = false;
    for (auto& n : npcList)
        if (n.questNpc == qName) { exists = true; break; }
    if (exists) return;

    // 地图:取随机坐标() —— 随机可走格（避开障碍与被遮罩的格），同情花
    const int cellCols = map->width / 20;
    const int cellRows = map->height / 20;
    int gx = 0, gy = 0, ok = 0;
    for (int round = 0; round < 2 && !ok; ++round)
    {
        for (int t = 0; t < 200; ++t)
        {
            const int mgx = (cellCols > 16) ? 8 : 3;
            const int mgy = (cellRows > 16) ? 8 : 3;
            const int spanC = (cellCols > 2 * mgx) ? cellCols - 2 * mgx : 1;
            const int spanR = (cellRows > 2 * mgy) ? cellRows - 2 * mgy : 1;
            int cx = mgx + rand() % spanC;
            int cy = mgy + rand() % spanR;
            if (map->astar_has_point(cy * 1000 + cx)) continue;
            if (round == 0 && map->IsCellObscured(cx, cy)) continue;
            gx = cx; gy = cy; ok = 1; break;
        }
    }
    if (!ok) { Log("[GANGQ] 图 %d 找不到可走点，武官先不生成\n", curMap); return; }

    NpcInfo npc;
    npc.id        = 2082;              // lua 添加NPC.外形
    npc.name      = mi.name.empty() ? std::string("武官") : mi.name;
    npc.script    = "scripts/task/日常/日常_帮派任务.lua";
    npc.type      = NpcType::Static;
    npc.avatarId  = 2082;
    npc.questNpc  = qName;
    npc.worldX    = (float)gx;
    npc.worldY    = (float)gy;
    npc.homeX = npc.spawnX = npc.worldX * 20.0f;
    npc.homeY = npc.spawnY = npc.worldY * 20.0f;
    npc.ttl       = (mi.expireAt > 0) ? (float)(mi.expireAt - now) : 1800.0f;
    npcList.push_back(std::move(npc));
    relink();

    // 写回位置文本（lua 生成怪物：self.位置 = '地图(x,y)击杀武官名'）
    const int luaY = cellRows - gy;
    QuestStore::MonsterInfo write;
    write.mapId = curMap;
    write.gx = gx;
    write.gy = luaY;
    write.name = npcList.back().name;
    write.loc = MapNameTable::NameOf(curMap) + "(" + std::to_string(gx) + "," +
                std::to_string(luaY) + ")击杀武官" + write.name;
    write.expireAt = mi.expireAt;
    write.valid = true;
    QuestStore::SetMonsterInfo(roleId, qName, write);
    // 任务数据里的 位置 也换成这段文本（详情 11 号文案读它）
    LuaValue q;
    if (QuestStore::ReadData(roleId, qName, &q))
    {
        q.Set(U("位置"), LuaValue::Str(write.loc));
        QuestStore::WriteData(roleId, qName, q);
    }
    Log("[GANGQ] 武官「%s」生成 图%d 格(%d,%d) 顶部格(%d,%d) 位置=%s\n",
        write.name.c_str(), curMap, gx, luaY, gx, gy, write.loc.c_str());
}

void RefreshQuestNpc(NpcSpawnCtx& c)
{

    auto& renderer   = c.renderer;
    auto& font       = c.font;
    auto& map        = c.map;
    auto& roleId     = c.roleId;
    auto& npcList    = c.npcList;
    auto& simPlayer  = c.simPlayer;
    auto& questWindow    = c.questWindow;
    auto& questNpcReq    = c.questNpcReq;
    auto& currentMapFile = c.currentMapFile;
    if (roleId <= 0) return;
    const std::string qName = "日常_情花任务";
    auto dropNpc = [&]() {
        bool changed = false;
        for (auto it = npcList.begin(); it != npcList.end(); )
        {
            if (it->questNpc == qName) { it = npcList.erase(it); changed = true; }
            else ++it;
        }
        if (changed)
        {
            simPlayer = nullptr;
            for (auto& n : npcList)
                if (n.type == NpcType::Player) { simPlayer = &n; break; }
        }
    };

    if (!QuestStore::HasQuest(roleId, qName)) { dropNpc(); return; }
    if (QuestNpc::Expired(roleId, qName))
    {
        Log("[QUESTNPC] %s 到期（30 分钟），按 lua 任务:任务更新 删除任务并撤 NPC\n", qName.c_str());
        QuestStore::DeleteQuest(roleId, qName);
        dropNpc();
        if (questWindow.IsOpen()) questWindow.LoadFromDb(roleId);
        return;
    }

    // 换外形请求（花苗→花苞→花朵）
    for (auto& npc : npcList)
    {
        if (npc.questNpc != qName) continue;
        if (questNpcReq.shape > 0 && npc.id != questNpcReq.shape)
        {
            Log("[QUESTNPC] 情花换外形 %d → %d\n", npc.id, questNpcReq.shape);
            npc.id = questNpcReq.shape;
            npc.avatarId = npc.id;
            npc.sprite.reset();
            npc.loaded = false;
            npc.EnsureLoaded(renderer, font);
        }
        if (!questNpcReq.name.empty() && questNpcReq.name[0] == '#')
        {
            // "#KEEP:n"（lua self.倒时 = os.time()+20：长成后情花再站 n 秒）
            npc.ttl = (float)atoi(questNpcReq.name.c_str() + 6);
            Log("[QUESTNPC] 情花倒时 %.0f 秒后消失\n", npc.ttl);
        }
    }

    const int curMap = MapIdFromPath(currentMapFile);
    QuestStore::MonsterInfo mi;
    const bool hasMi = QuestStore::GetMonsterInfo(roleId, qName, &mi);
    bool exists = false;
    for (auto& n : npcList)
        if (n.questNpc == qName) { exists = true; break; }
    if (exists) return;
    // 情花种在 1208 / 1001 随机一图（lua _地图）；玩家不在那张图就先不生成
    if (hasMi && mi.mapId != 0 && mi.mapId != curMap) return;

    // 地图:取随机坐标() —— 随机可走格（避开障碍与被遮罩的格）
    const int cellCols = map->width / 20;
    const int cellRows = map->height / 20;
    int gx = 0, gy = 0, ok = 0;
    for (int round = 0; round < 2 && !ok; ++round)
    {
        for (int t = 0; t < 200; ++t)
        {
            const int mgx = (cellCols > 16) ? 8 : 3;
            const int mgy = (cellRows > 16) ? 8 : 3;
            const int spanC = (cellCols > 2 * mgx) ? cellCols - 2 * mgx : 1;
            const int spanR = (cellRows > 2 * mgy) ? cellRows - 2 * mgy : 1;
            int cx = mgx + rand() % spanC;
            int cy = mgy + rand() % spanR;
            if (map->astar_has_point(cy * 1000 + cx)) continue;
            if (round == 0 && map->IsCellObscured(cx, cy)) continue;
            gx = cx; gy = cy; ok = 1; break;
        }
    }
    if (!ok) { Log("[QUESTNPC] 图 %d 找不到可走点，情花先不生成\n", curMap); return; }

    const int prog = QuestNpc::Progress(roleId, qName);
    int shape = 3109;
    if (prog == 2) shape = 3110;
    else if (prog >= 3) shape = 3111;

    NpcInfo npc;
    npc.id        = shape;
    npc.name      = "情花";
    npc.script    = "scripts/task/日常/日常_情花任务.lua";
    npc.type      = NpcType::Static;
    npc.avatarId  = shape;
    npc.questNpc  = qName;
    npc.worldX    = (float)gx;
    npc.worldY    = (float)gy;
    npc.homeX = npc.spawnX = npc.worldX * 20.0f;
    npc.homeY = npc.spawnY = npc.worldY * 20.0f;
    npcList.push_back(std::move(npc));
    simPlayer = nullptr;
    for (auto& n : npcList)
        if (n.type == NpcType::Player) { simPlayer = &n; break; }

    // 写回任务数据：位置文本 + 真坐标（任务详情/追踪面板要读）
    //   npc.worldY 是顶部原点；任务提示里的 Y 必须用 lua 口径（从地图底边算），
    //   否则玩家按提示找花时会跑到上下相反的位置。
    const int luaY = cellRows - gy;
    QuestStore::MonsterInfo write;
    write.mapId = curMap;
    write.gx = gx;
    write.gy = luaY;
    write.name = "情花";
    write.loc = MapNameTable::NameOf(curMap) + "(" + std::to_string(gx) + "," + std::to_string(luaY) + ")";
    const long long now = (long long)time(nullptr);
    write.expireAt = (hasMi && mi.expireAt > 0) ? mi.expireAt : now + 30 * 60;
    write.valid = true;
    QuestStore::SetMonsterInfo(roleId, qName, write);
    Log("[QUESTNPC] 情花生成 图%d 格(%d,%d) 顶部格(%d,%d) 外形%d 位置=%s 剩余%lld分钟\n",
        curMap, gx, luaY, gx, gy, shape, write.loc.c_str(), (write.expireAt - now) / 60);
    questNpcReq.shape = 0;     // 用完即清
    questNpcReq.name.clear();
}

void RefreshFiveRingNpc(NpcSpawnCtx& c)
{
    auto& renderer   = c.renderer;
    auto& font       = c.font;
    auto& map        = c.map;
    auto& roleId     = c.roleId;
    auto& npcList    = c.npcList;
    auto& simPlayer  = c.simPlayer;
    auto& questWindow    = c.questWindow;
    auto& questNpcReq    = c.questNpcReq;
    auto& currentMapFile = c.currentMapFile;
    if (roleId <= 0) return;
    const std::string qName = "日常_五环任务";

    auto dropNpc = [&]() {
        bool changed = false;
        for (auto it = npcList.begin(); it != npcList.end(); )
        {
            if (it->questNpc == qName) { it = npcList.erase(it); changed = true; }
            else ++it;
        }
        if (changed)
        {
            simPlayer = nullptr;
            for (auto& n : npcList)
                if (n.type == NpcType::Player) { simPlayer = &n; break; }
        }
    };

    if (!QuestStore::HasQuest(roleId, qName)) { dropNpc(); return; }
    if (QuestNpc::Expired(roleId, qName))
    {
        Log("[QUESTNPC] 五环任务到期（30 分钟），按 lua 任务:任务更新 删除任务并撤 NPC\n");
        QuestStore::DeleteQuest(roleId, qName);
        dropNpc();
        if (questWindow.IsOpen()) questWindow.LoadFromDb(roleId);
        return;
    }

    QuestNpc::StepInfo st;
    if (!QuestNpc::CurrentStep(roleId, qName, &st) || !st.valid) { dropNpc(); return; }

    const int curMap = MapIdFromPath(currentMapFile);
    bool exists = false;
    bool dropped = false;
    for (auto it = npcList.begin(); it != npcList.end(); )
    {
        if (it->questNpc == qName)
        {
            if (it->id != st.shape || it->name != st.name)
            {
                it = npcList.erase(it);
                dropped = true;
                continue;
            }
            exists = true;
        }
        ++it;
    }
    if (dropped)
    {
        simPlayer = nullptr;
        for (auto& n : npcList)
            if (n.type == NpcType::Player) { simPlayer = &n; break; }
    }
    if (exists) return;
    if (st.mapId != curMap) return;

    const int cellRows = map->height / 20;
    int gx = 0, topY = 0;
    if (st.fixedGx > 0 && st.fixedGy > 0)
    {
        // lua 固定点（如 长安城东(170,212)）是底边坐标；worldY 要顶部原点
        gx = st.fixedGx;
        topY = cellRows - st.fixedGy;
    }
    else
    {
        const int cellCols = map->width / 20;
        int ok = 0;
        for (int round = 0; round < 2 && !ok; ++round)
        {
            for (int t = 0; t < 200; ++t)
            {
                const int mgx = (cellCols > 16) ? 8 : 3;
                const int mgy = (cellRows > 16) ? 8 : 3;
                const int spanC = (cellCols > 2 * mgx) ? cellCols - 2 * mgx : 1;
                const int spanR = (cellRows > 2 * mgy) ? cellRows - 2 * mgy : 1;
                int cx = mgx + rand() % spanC;
                int cy = mgy + rand() % spanR;
                if (map->astar_has_point(cy * 1000 + cx)) continue;
                if (round == 0 && map->IsCellObscured(cx, cy)) continue;
                gx = cx; topY = cy; ok = 1; break;
            }
        }
        if (!ok) { Log("[QUESTNPC] 图 %d 找不到可走点，五环本段先不生成\n", curMap); return; }
    }
    if (topY <= 0 || topY >= cellRows)
    {
        Log("[QUESTNPC] 五环 fixed=(%d,%d) 越界，本段先不生成\n", st.fixedGx, st.fixedGy);
        return;
    }

    const int luaY = cellRows - topY;

    NpcInfo npc;
    npc.id        = st.shape;
    npc.name      = st.name;
    npc.script    = "scripts/task/日常/日常_五环任务.lua";
    npc.type      = NpcType::Static;
    npc.avatarId  = st.shape;
    npc.questNpc  = qName;
    npc.worldX    = (float)gx;
    npc.worldY    = (float)topY;
    npc.homeX = npc.spawnX = npc.worldX * 20.0f;
    npc.homeY = npc.spawnY = npc.worldY * 20.0f;
    npcList.push_back(std::move(npc));
    simPlayer = nullptr;
    for (auto& n : npcList)
        if (n.type == NpcType::Player) { simPlayer = &n; break; }

    // 追踪/任务窗要读位置与怪名；gy 统一为 lua 底边坐标
    QuestStore::MonsterInfo write;
    write.mapId = curMap;
    write.gx = gx;
    write.gy = luaY;
    write.name = st.name;
    write.loc = MapNameTable::NameOf(curMap) + "(" + std::to_string(gx) + "," + std::to_string(luaY) + ")";
    QuestStore::MonsterInfo oldMi;
    const bool hasOld = QuestStore::GetMonsterInfo(roleId, qName, &oldMi);
    write.expireAt = (hasOld && oldMi.expireAt > 0) ? oldMi.expireAt : (long long)time(nullptr) + 30 * 60;
    write.valid = true;
    QuestStore::SetMonsterInfo(roleId, qName, write);
    Log("[QUESTNPC] 五环 第%d段 %s 生成 图%d 格(%d,%d) 顶部格(%d,%d) 外形%d\n",
        QuestNpc::Progress(roleId, qName), st.name.c_str(), curMap,
        gx, luaY, gx, topY, st.shape);
}

void RefreshChainNpc(NpcSpawnCtx& c)
{
    auto& renderer   = c.renderer;
    auto& font       = c.font;
    auto& map        = c.map;
    auto& roleId     = c.roleId;
    auto& npcList    = c.npcList;
    auto& simPlayer  = c.simPlayer;
    auto& questWindow    = c.questWindow;
    auto& questNpcReq    = c.questNpcReq;
    auto& currentMapFile = c.currentMapFile;
    if (roleId <= 0) return;
    const std::string qName = QuestChain::kQuestName;

    auto dropNpc = [&]() {
        bool changed = false;
        for (auto it = npcList.begin(); it != npcList.end(); )
        {
            if (it->questNpc == qName) { it = npcList.erase(it); changed = true; }
            else ++it;
        }
        if (changed)
        {
            simPlayer = nullptr;
            for (auto& n : npcList)
                if (n.type == NpcType::Player) { simPlayer = &n; break; }
        }
    };

    if (!QuestStore::HasQuest(roleId, qName)) { dropNpc(); return; }
    if (QuestChain::Expired(roleId))
    {
        Log("[CHAIN] 任务链到期，按 lua 任务取消 + 删除\n");
        QuestChain::Cancel(roleId);
        dropNpc();
        if (questWindow.IsOpen()) questWindow.LoadFromDb(roleId);
        return;
    }

    QuestChain::State st;
    if (!QuestChain::Load(roleId, &st)) { dropNpc(); return; }

    // 分类 1 → 蟠桃园后的战斗 NPC；分类 2/3 → 目标 NPC
    const int wantMap   = (st.category == 1) ? st.battleMapId : st.mapId;
    const int wantShape = (st.category == 1) ? st.battleShape : 2100;
    const std::string wantName = (st.category == 1) ? st.battleName : st.npcName;
    const int wantX = (st.category == 1) ? st.battleX : st.npcX;
    const int wantY = (st.category == 1) ? st.battleY : st.npcY;

    bool exists = false;
    bool dropped = false;
    for (auto it = npcList.begin(); it != npcList.end(); )
    {
        if (it->questNpc == qName)
        {
            if (it->id != wantShape || it->name != wantName)
            {
                it = npcList.erase(it);
                dropped = true;
                continue;
            }
            exists = true;
        }
        ++it;
    }
    if (dropped)
    {
        simPlayer = nullptr;
        for (auto& n : npcList)
            if (n.type == NpcType::Player) { simPlayer = &n; break; }
    }
    if (exists) return;
    if (wantMap != MapIdFromPath(currentMapFile)) return;

    // QuestChain 里 NPCy/战斗y 来自 lua npc.lua / 任务链数据，都是底边坐标；
    // NpcInfo.worldY 是顶部原点，这里翻一次再渲染。
    const int cellRows = map->height / 20;
    const int topY = cellRows - wantY;
    if (topY <= 0 || topY >= cellRows)
    {
        Log("[CHAIN] 第%d环 坐标(%d,%d) 越界，暂不生成\n", st.round, wantX, wantY);
        return;
    }

    NpcInfo npc;
    npc.id        = wantShape;
    npc.name      = wantName;
    npc.script    = "scripts/task/日常/日常_任务链.lua";
    npc.type      = NpcType::Static;
    npc.avatarId  = wantShape;
    npc.questNpc  = qName;
    npc.worldX    = (float)wantX;
    npc.worldY    = (float)topY;
    npc.homeX = npc.spawnX = npc.worldX * 20.0f;
    npc.homeY = npc.spawnY = npc.worldY * 20.0f;
    npcList.push_back(std::move(npc));
    simPlayer = nullptr;
    for (auto& n : npcList)
        if (n.type == NpcType::Player) { simPlayer = &n; break; }

    QuestStore::MonsterInfo write;
    write.mapId = wantMap;
    write.gx = wantX;
    write.gy = wantY;
    write.name = wantName;
    write.loc = MapNameTable::NameOf(wantMap) + "(" + std::to_string(wantX) + "," + std::to_string(wantY) + ")";
    write.expireAt = st.expireAt;
    write.valid = true;
    QuestStore::SetMonsterInfo(roleId, qName, write);
    Log("[CHAIN] 第%d环 NPC 生成：分类%d 图%d %s(%d,%d) 顶部格(%d,%d) 外形%d\n",
        st.round, st.category, wantMap, wantName.c_str(), wantX, wantY,
        wantX, topY, wantShape);
}


// ---- 寻芳任务：寻芳幻境(1291) 的「封印的花神」(65,65) 外形 3061 ----
void RefreshXunfangNpc(NpcSpawnCtx& c)
{
    auto& renderer   = c.renderer;
    auto& font       = c.font;
    auto& map        = c.map;
    auto& roleId     = c.roleId;
    auto& npcList    = c.npcList;
    auto& simPlayer  = c.simPlayer;
    auto& questWindow    = c.questWindow;
    auto& questNpcReq    = c.questNpcReq;
    auto& currentMapFile = c.currentMapFile;
    if (roleId <= 0) return;
    const std::string qName = Xunfang::kQuestName;

    auto dropNpc = [&]() {
        bool changed = false;
        for (auto it = npcList.begin(); it != npcList.end(); )
        {
            if (it->questNpc == qName) { it = npcList.erase(it); changed = true; }
            else ++it;
        }
        if (changed)
        {
            simPlayer = nullptr;
            for (auto& n : npcList)
                if (n.type == NpcType::Player) { simPlayer = &n; break; }
        }
    };

    if (!QuestStore::HasQuest(roleId, qName)) { dropNpc(); return; }
    if (Xunfang::Expired(roleId))
    {
        Log("[XUNFANG] 2 小时到期，任务取消\n");
        Xunfang::Cancel(roleId);
        dropNpc();
        if (questWindow.IsOpen()) questWindow.LoadFromDb(roleId);
        return;
    }

    bool exists = false;
    for (auto& n : npcList)
        if (n.questNpc == qName) { exists = true; break; }
    if (exists) return;
    if (Xunfang::MapId() != MapIdFromPath(currentMapFile)) return;

    // Xunfang::NpcY() 是 lua 固定坐标（从地图底边算），worldY 要顶部原点
    const int cellRows = map->height / 20;
    const int luaY = Xunfang::NpcY();
    const int topY = cellRows - luaY;

    NpcInfo npc;
    npc.id        = Xunfang::NpcShape();
    npc.name      = "封印的花神";
    npc.script    = "scripts/npc/副本/寻芳/封印的花神.lua";
    npc.type      = NpcType::Static;
    npc.avatarId  = npc.id;
    npc.questNpc  = qName;
    npc.worldX    = (float)Xunfang::NpcX();
    npc.worldY    = (float)topY;
    npc.homeX = npc.spawnX = npc.worldX * 20.0f;
    npc.homeY = npc.spawnY = npc.worldY * 20.0f;
    npcList.push_back(std::move(npc));
    simPlayer = nullptr;
    for (auto& n : npcList)
        if (n.type == NpcType::Player) { simPlayer = &n; break; }

    QuestStore::MonsterInfo write;
    write.mapId = Xunfang::MapId();
    write.gx = Xunfang::NpcX();
    write.gy = luaY;
    write.name = "封印的花神";
    write.loc = MapNameTable::NameOf(Xunfang::MapId()) + "(" +
                std::to_string(Xunfang::NpcX()) + "," + std::to_string(luaY) + ")";
    write.expireAt = 0;
    write.valid = true;
    QuestStore::SetMonsterInfo(roleId, qName, write);
    Log("[XUNFANG] 封印的花神 生成 图%d (%d,%d) 顶部格(%d,%d) 进度%d/12\n",
        Xunfang::MapId(), Xunfang::NpcX(), luaY,
        Xunfang::NpcX(), topY, Xunfang::Progress(roleId));
}


// ---- 地宫挑战：当前地图随机坐标生成「千年妖王 / 万年妖王」（lua map:添加NPC）----
void RefreshDigongNpc(NpcSpawnCtx& c)
{
    auto& renderer   = c.renderer;
    auto& font       = c.font;
    auto& map        = c.map;
    auto& roleId     = c.roleId;
    auto& npcList    = c.npcList;
    auto& simPlayer  = c.simPlayer;
    auto& questWindow    = c.questWindow;
    auto& questNpcReq    = c.questNpcReq;
    auto& currentMapFile = c.currentMapFile;
    if (roleId <= 0) return;
    const std::string qName = Digong::kQuestName;

    auto dropNpc = [&]() {
        bool changed = false;
        for (auto it = npcList.begin(); it != npcList.end(); )
        {
            if (it->questNpc == qName) { it = npcList.erase(it); changed = true; }
            else ++it;
        }
        if (changed)
        {
            simPlayer = nullptr;
            for (auto& n : npcList)
                if (n.type == NpcType::Player) { simPlayer = &n; break; }
        }
    };

    if (!QuestStore::HasQuest(roleId, qName)) { dropNpc(); return; }
    Digong::State ds;
    if (!Digong::Load(roleId, &ds)) { dropNpc(); return; }
    if (ds.expireAt > 0 && (long long)time(nullptr) >= ds.expireAt)
    {
        Log("[DIGONG] 1 小时到期，任务取消\n");
        Digong::Cancel(roleId);
        dropNpc();
        if (questWindow.IsOpen()) questWindow.LoadFromDb(roleId);
        return;
    }

    bool exists = false;
    for (auto& n : npcList)
        if (n.questNpc == qName) { exists = true; break; }
    if (exists) return;

    const int curMap = MapIdFromPath(currentMapFile);
    const int cellCols = map->width / 20;
    const int cellRows = map->height / 20;
    // Digong 存档里的 x/y 是 lua 口径（y 从底边算）；worldY 需要顶部原点
    int gx = ds.gx, luaY = ds.gy, shape = ds.shape;
    int topY = cellRows - luaY;
    if (gx <= 0 || luaY <= 0 || topY <= 0 || topY >= cellRows ||
        shape <= 0 || ds.mapId != curMap)
    {
        int ok = 0;
        for (int round = 0; round < 2 && !ok; ++round)
        {
            for (int t = 0; t < 200; ++t)
            {
                const int mgx = (cellCols > 16) ? 8 : 3;
                const int mgy = (cellRows > 16) ? 8 : 3;
                const int spanC = (cellCols > 2 * mgx) ? cellCols - 2 * mgx : 1;
                const int spanR = (cellRows > 2 * mgy) ? cellRows - 2 * mgy : 1;
                int cx = mgx + rand() % spanC;
                int cy = mgy + rand() % spanR;
                if (map->astar_has_point(cy * 1000 + cx)) continue;
                if (round == 0 && map->IsCellObscured(cx, cy)) continue;
                gx = cx; topY = cy; ok = 1; break;
            }
        }
        if (!ok) { Log("[DIGONG] 图 %d 找不到可走点，妖王先不生成\n", curMap); return; }
        luaY = cellRows - topY;
        const int pool[5] = { 2288, 2289, 2292, 2291, 2290 };   // lua 外形表
        shape = pool[rand() % 5];
        Digong::SavePlace(roleId, curMap, gx, luaY, shape);
        ds.mapId = curMap; ds.gx = gx; ds.gy = luaY; ds.shape = shape;
    }
    if (ds.mapId != curMap) return;      // 在别的图上，玩家走过去时再补

    NpcInfo npc;
    npc.id        = shape;
    npc.name      = std::string(ds.diff == 2 ? "万年妖王" : "千年妖王");
    npc.script    = "scripts/task/日常/日常_地宫挑战.lua";
    npc.type      = NpcType::Static;
    npc.avatarId  = shape;
    npc.questNpc  = qName;
    npc.worldX    = (float)gx;
    npc.worldY    = (float)topY;
    npc.homeX = npc.spawnX = npc.worldX * 20.0f;
    npc.homeY = npc.spawnY = npc.worldY * 20.0f;
    npcList.push_back(std::move(npc));
    simPlayer = nullptr;
    for (auto& n : npcList)
        if (n.type == NpcType::Player) { simPlayer = &n; break; }
    Log("[DIGONG] 妖王 %s 生成 图%d (%d,%d) 顶部格(%d,%d) 外形%d 副本等级%d 难度%d\n",
        npc.name.c_str(), curMap, gx, luaY, gx, topY, shape, ds.dungeonLevel, ds.diff);
}


// ---- 打图任务：逃犯 NPC（lua 外形 2044，30 分钟到期，地图池 {1208,1213,1193,1110}）----
void RefreshDatuNpc(NpcSpawnCtx& c)
{
    auto& renderer   = c.renderer;
    auto& font       = c.font;
    auto& map        = c.map;
    auto& roleId     = c.roleId;
    auto& npcList    = c.npcList;
    auto& simPlayer  = c.simPlayer;
    auto& questWindow    = c.questWindow;
    auto& questNpcReq    = c.questNpcReq;
    auto& currentMapFile = c.currentMapFile;
    if (roleId <= 0) return;
    const std::string qName = Datu::kQuestName;
    auto dropNpc = [&]() {
        bool changed = false;
        for (auto it = npcList.begin(); it != npcList.end(); )
        {
            if (it->questNpc == qName) { it = npcList.erase(it); changed = true; }
            else ++it;
        }
        if (changed)
        {
            simPlayer = nullptr;
            for (auto& n : npcList)
                if (n.type == NpcType::Player) { simPlayer = &n; break; }
        }
    };

    if (!QuestStore::HasQuest(roleId, qName)) { dropNpc(); return; }
    Datu::Spawn sp;
    if (!Datu::Load(roleId, &sp)) { dropNpc(); return; }
    if (sp.expireAt > 0 && (long long)time(nullptr) >= sp.expireAt)
    {
        Log("[DATU] 30 分钟到期，%s 逃之夭夭，任务取消\n", sp.name.c_str());
        Datu::Cancel(roleId);
        dropNpc();
        if (questWindow.IsOpen()) questWindow.LoadFromDb(roleId);
        return;
    }
    bool exists = false;
    for (auto& n : npcList)
        if (n.questNpc == qName) { exists = true; break; }
    if (exists) return;

    const int curMap = MapIdFromPath(currentMapFile);
    if (sp.mapId != curMap) return;      // lua 只在逃犯所在图生成，玩家走过去再补

    const int cellCols = map->width / 20;
    const int cellRows = map->height / 20;
    // Datu 存档里的 sp.gy 是 lua 底边坐标；先翻成顶部行再试任务定下的点
    int gx = sp.gx, luaY = sp.gy;
    int topY = cellRows - luaY;
    bool ok = false;
    for (int t = 0; t < 200 && !ok; ++t)
    {
        const int mgx = (cellCols > 16) ? 8 : 3;
        const int mgy = (cellRows > 16) ? 8 : 3;
        const int spanC = (cellCols > 2 * mgx) ? cellCols - 2 * mgx : 1;
        const int spanR = (cellRows > 2 * mgy) ? cellRows - 2 * mgy : 1;
        int cx = (t == 0) ? gx : mgx + rand() % spanC;
        int cy = (t == 0) ? topY : mgy + rand() % spanR;
        if (cx <= 0 || cy <= 0 || cx >= cellCols || cy >= cellRows) continue;
        if (map->astar_has_point(cy * 1000 + cx)) continue;
        if (t > 0 && map->IsCellObscured(cx, cy)) continue;
        gx = cx; topY = cy; ok = true;
    }
    if (!ok) { Log("[DATU] 图 %d 找不到可走点，逃犯先不生成\n", curMap); return; }
    luaY = cellRows - topY;
    {
        QuestStore::MonsterInfo mi;
        if (QuestStore::GetMonsterInfo(roleId, qName, &mi) && mi.valid)
        {
            mi.gx = gx; mi.gy = luaY;
            mi.loc = MapNameTable::NameOf(curMap) + "(" + std::to_string(gx) + "," + std::to_string(luaY) + ")";
            QuestStore::SetMonsterInfo(roleId, qName, mi);
            sp.loc = mi.loc;
        }
    }

    NpcInfo npc;
    npc.id        = Datu::kShape;
    npc.name      = sp.name;
    npc.script    = "scripts/task/日常/日常_打图任务.lua";
    npc.type      = NpcType::Static;
    npc.avatarId  = Datu::kShape;
    npc.questNpc  = qName;
    npc.worldX    = (float)gx;
    npc.worldY    = (float)topY;
    npc.homeX = npc.spawnX = npc.worldX * 20.0f;
    npc.homeY = npc.spawnY = npc.worldY * 20.0f;
    npcList.push_back(std::move(npc));
    simPlayer = nullptr;
    for (auto& n : npcList)
        if (n.type == NpcType::Player) { simPlayer = &n; break; }
    Log("[DATU] 逃犯 %s 生成 图%d (%d,%d) 顶部格(%d,%d) 外形%d\n",
        sp.name.c_str(), curMap, gx, luaY, gx, topY, Datu::kShape);
}


// ---- 海岛寻人（lua 东海渔村\渔村村长.lua 菜单1 → task\海岛寻人.lua）----
//   目标 NPC 只生成在任务记下的地图（1213 珊瑚海岛）的随机可走格；
//   点中它直接完成任务并对话（不进战斗），30 分钟到期任务作废。
void RefreshIslandNpc(NpcSpawnCtx& c)
{
    auto& map        = c.map;
    auto& roleId     = c.roleId;
    auto& npcList    = c.npcList;
    auto& simPlayer  = c.simPlayer;
    auto& questWindow    = c.questWindow;
    auto& currentMapFile = c.currentMapFile;
    if (!map || roleId <= 0) return;
    const std::string qName = IslandFind::kQuestName;

    auto relink = [&]() {
        simPlayer = nullptr;
        for (auto& n : npcList)
            if (n.type == NpcType::Player) { simPlayer = &n; break; }
    };
    auto dropNpc = [&]() {
        bool changed = false;
        for (auto it = npcList.begin(); it != npcList.end(); )
        {
            if (it->questNpc == qName) { it = npcList.erase(it); changed = true; }
            else ++it;
        }
        if (changed) relink();
    };

    if (!QuestStore::HasQuest(roleId, qName)) { dropNpc(); return; }

    IslandFind::Spawn sp;
    if (!IslandFind::Load(roleId, &sp))
    {
        // 旧存档里已经接了任务但缺 MonsterInfo：按 lua 生成怪物 补一份
        if (!IslandFind::EnsureSpawn(roleId, &sp))
        {
            dropNpc();
            return;
        }
        Log("[ISLAND] 海岛寻人 缺任务NPC信息，补生成 %s 外形%d 位置=%s\n",
            sp.name.c_str(), sp.shape, sp.loc.c_str());
    }

    const long long now = (long long)time(nullptr);
    if (sp.expireAt > 0 && now >= sp.expireAt)
    {
        Log("[ISLAND] 海岛寻人 30 分钟到期，按 lua 超时作废并撤 NPC\n");
        IslandFind::Cancel(roleId);
        dropNpc();
        if (questWindow.IsOpen()) questWindow.LoadFromDb(roleId);
        return;
    }

    bool exists = false;
    for (auto& n : npcList)
        if (n.questNpc == qName) { exists = true; break; }
    if (exists) return;

    const int curMap = MapIdFromPath(currentMapFile);
    if (sp.mapId != curMap) return;     // 只生成在任务记下的地图（1213），走到该图再补

    const int cellCols = map->width / 20;
    const int cellRows = map->height / 20;
    const int topY = cellRows - sp.gy;  // sp.gy 是 lua 底边坐标，worldY 用顶部原点
    if (sp.gx <= 0 || sp.gx >= cellCols || topY <= 0 || topY >= cellRows)
    {
        Log("[ISLAND] 任务坐标 (%d,%d) 越界，暂不生成 NPC\n", sp.gx, sp.gy);
        return;
    }

    NpcInfo npc;
    npc.id        = sp.shape;
    npc.name      = sp.name;
    npc.script    = IslandFind::kScript;
    npc.type      = NpcType::Static;
    npc.avatarId  = sp.shape;
    npc.questNpc  = qName;
    npc.worldX    = (float)sp.gx;
    npc.worldY    = (float)topY;
    npc.homeX = npc.spawnX = npc.worldX * 20.0f;
    npc.homeY = npc.spawnY = npc.worldY * 20.0f;
    npcList.push_back(std::move(npc));
    relink();
    Log("[ISLAND] 任务NPC %s 生成 图%d (%d,%d) 顶部格(%d,%d) 外形%d\n",
        sp.name.c_str(), curMap, sp.gx, sp.gy, sp.gx, topY, sp.shape);
}


// ---- 野外活动怪：年年有余_灶神（长安，外形 2168，4×10 只）/ 金玉满堂_扫晴娘（4 图，外形 2107/2113）----
//   lua 是常驻野怪（无任务状态），这里按每个 tick 缺多少补多少、每次最多补 3 只，避免一次性爆量卡顿
void RefreshFieldEventNpc(NpcSpawnCtx& c)
{
    auto& renderer   = c.renderer;
    auto& font       = c.font;
    auto& map        = c.map;
    auto& roleId     = c.roleId;
    auto& npcList    = c.npcList;
    auto& simPlayer  = c.simPlayer;
    auto& questWindow    = c.questWindow;
    auto& questNpcReq    = c.questNpcReq;
    auto& currentMapFile = c.currentMapFile;
    if (roleId <= 0) return;
    const int curMap = MapIdFromPath(currentMapFile);
    for (int kk = 0; kk < FieldEvent::kKindCount; ++kk)
    {
        const FieldEvent::Kind k = (FieldEvent::Kind)kk;
        bool inMap = false;
        for (int i = 0; i < FieldEvent::MapCount(k); ++i)
            if (FieldEvent::MapAt(k, i) == curMap) { inMap = true; break; }
        if (!inMap) continue;

        int have = 0;
        for (auto& n : npcList)
            if (n.visible && n.questNpc == FieldEvent::QuestTag(k)) ++have;
        const int want = FieldEvent::SpawnPerMap(k);
        if (have >= want) continue;

        const int cellCols = map->width / 20;
        const int cellRows = map->height / 20;
        int added = 0;
        // 一次补满本图活动怪：生成 NpcInfo 很便宜，贴图/动画交给主循环
        // 每帧只加载最近一只，避免 1.5 秒 tick 里同步 EnsureLoaded 造成卡顿。
        for (int t = 0; t < 240 && have + added < want; ++t)
        {
            const int mgx = (cellCols > 16) ? 8 : 3;
            const int mgy = (cellRows > 16) ? 8 : 3;
            const int spanC = (cellCols > 2 * mgx) ? cellCols - 2 * mgx : 1;
            const int spanR = (cellRows > 2 * mgy) ? cellRows - 2 * mgy : 1;
            const int cx = mgx + rand() % spanC;
            const int cy = mgy + rand() % spanR;
            if (map->astar_has_point(cy * 1000 + cx)) continue;
            if (map->IsCellObscured(cx, cy)) continue;

            const int sidx = rand() % FieldEvent::ShapeCount(k);
            const int shape = FieldEvent::ShapeForMap(k, curMap, sidx);
            NpcInfo npc;
            npc.id        = shape;
            npc.name      = FieldEvent::NpcNameFor(k, curMap, sidx);
            npc.script    = std::string("scripts/event/") + FieldEvent::DisplayName(k) + ".lua";
            npc.type      = NpcType::Static;
            npc.avatarId  = shape;
            npc.questNpc  = FieldEvent::QuestTag(k);
            npc.worldX    = (float)cx;
            npc.worldY    = (float)cy;
            npc.homeX = npc.spawnX = npc.worldX * 20.0f;
            npc.homeY = npc.spawnY = npc.worldY * 20.0f;
            Log("[EVENT] 图%d 生成 %s 外形%d 格(%d,%d)（%s %d/%d）\n",
                curMap, npc.name.c_str(), shape, cx, cy, FieldEvent::DisplayName(k),
                have + added, want);
            npcList.push_back(std::move(npc));
            ++added;
        }
        if (added > 0)
        {
            simPlayer = nullptr;
            for (auto& n : npcList)
                if (n.type == NpcType::Player) { simPlayer = &n; break; }
        }
    }
}


// ---- 师门弟子（lua event\师门弟子.lua）：8 图各刷 10 只，外形/种族/性别/门派照 lua 36 组合 ----
void RefreshShimenNpc(NpcSpawnCtx& c)
{
    auto& renderer   = c.renderer;
    auto& font       = c.font;
    auto& map        = c.map;
    auto& roleId     = c.roleId;
    auto& npcList    = c.npcList;
    auto& simPlayer  = c.simPlayer;
    auto& questWindow    = c.questWindow;
    auto& questNpcReq    = c.questNpcReq;
    auto& currentMapFile = c.currentMapFile;
    if (roleId <= 0) return;
    const int curMap = MapIdFromPath(currentMapFile);
    bool inMap = false;
    for (int i = 0; i < Shimen::MapCount(); ++i)
        if (Shimen::MapAt(i) == curMap) { inMap = true; break; }
    if (!inMap) return;

    int have = 0;
    for (auto& n : npcList)
        if (n.visible && n.questNpc == Shimen::kTag) ++have;
    const int want = Shimen::SpawnPerMap();
    if (have >= want) return;

    const int cellCols = map->width / 20;
    const int cellRows = map->height / 20;
    int added = 0;
    // 师门弟子同理：一次补满，不在这里同步加载贴图。
    for (int t = 0; t < 240 && have + added < want; ++t)
    {
        const int mgx = (cellCols > 16) ? 8 : 3;
        const int mgy = (cellRows > 16) ? 8 : 3;
        const int spanC = (cellCols > 2 * mgx) ? cellCols - 2 * mgx : 1;
        const int spanR = (cellRows > 2 * mgy) ? cellRows - 2 * mgy : 1;
        const int cx = mgx + rand() % spanC;
        const int cy = mgy + rand() % spanR;
        if (map->astar_has_point(cy * 1000 + cx)) continue;
        if (map->IsCellObscured(cx, cy)) continue;

        const Shimen::Variant v = Shimen::Random(nullptr);
        NpcInfo npc;
        npc.id        = v.shape;
        npc.name      = std::string(Shimen::SectName(v.sect)) + "弟子";
        npc.script    = "scripts/event/师门弟子.lua";
        npc.type      = NpcType::Static;
        npc.avatarId  = v.shape;
        npc.questNpc  = Shimen::kTag;
        npc.worldX    = (float)cx;
        npc.worldY    = (float)cy;
        npc.homeX = npc.spawnX = npc.worldX * 20.0f;
        npc.homeY = npc.spawnY = npc.worldY * 20.0f;
        npcList.push_back(std::move(npc));
        ++added;
    }
    if (added > 0)
    {
        simPlayer = nullptr;
        for (auto& n : npcList)
            if (n.type == NpcType::Player) { simPlayer = &n; break; }
        Log("[SHIMEN] 图%d 补充 %d 只弟子（%d/%d）\n", curMap, added, have + added, want);
    }
}


// ---- 地煞星（lua event\地煞星.lua）：10 档星宿，每档一组地图、每图 5 只（降到 2 只） ----
void RefreshDishaNpc(NpcSpawnCtx& c)
{
    auto& renderer   = c.renderer;
    auto& font       = c.font;
    auto& map        = c.map;
    auto& roleId     = c.roleId;
    auto& npcList    = c.npcList;
    auto& simPlayer  = c.simPlayer;
    auto& questWindow    = c.questWindow;
    auto& questNpcReq    = c.questNpcReq;
    auto& currentMapFile = c.currentMapFile;
    if (roleId <= 0) return;
    const int curMap = MapIdFromPath(currentMapFile);
    for (int st = 1; st <= Disha::Steps(); ++st)
    {
        bool inMap = false;
        for (int i = 0; i < Disha::MapCount(st); ++i)
            if (Disha::MapAt(st, i) == curMap) { inMap = true; break; }
        if (!inMap) continue;

        const std::string tag = Disha::TagOf(st);
        int have = 0;
        for (auto& n : npcList)
            if (n.visible && n.questNpc == tag) ++have;
        const int want = 2;
        if (have >= want) continue;

        const int cellCols = map->width / 20;
        const int cellRows = map->height / 20;
        int added = 0;
        for (int t = 0; t < 60 && have + added < want; ++t)
        {
            const int mgx = (cellCols > 16) ? 8 : 3;
            const int mgy = (cellRows > 16) ? 8 : 3;
            const int spanC = (cellCols > 2 * mgx) ? cellCols - 2 * mgx : 1;
            const int spanR = (cellRows > 2 * mgy) ? cellRows - 2 * mgy : 1;
            const int cx = mgx + rand() % spanC;
            const int cy = mgy + rand() % spanR;
            if (map->astar_has_point(cy * 1000 + cx)) continue;
            if (map->IsCellObscured(cx, cy)) continue;

            const int shape = Disha::RandomShape(st);
            NpcInfo npc;
            npc.id        = shape;
            npc.name      = Disha::NameOf(st);
            npc.script    = "scripts/event/地煞星.lua";
            npc.type      = NpcType::Static;
            npc.avatarId  = shape;
            npc.questNpc  = tag;
            npc.worldX    = (float)cx;
            npc.worldY    = (float)cy;
            npc.homeX = npc.spawnX = npc.worldX * 20.0f;
            npc.homeY = npc.spawnY = npc.worldY * 20.0f;
            Log("[DISHA] 图%d 生成 %s 档%d 外形%d（%d/%d）\n",
                curMap, npc.name.c_str(), st, shape, have + added + 1, want);
            npcList.push_back(std::move(npc));
            ++added;
        }
        if (added > 0)
        {
            simPlayer = nullptr;
            for (auto& n : npcList)
                if (n.type == NpcType::Player) { simPlayer = &n; break; }
        }
    }
}


// ---- 清掉已消失（visible=false）的静态 NPC 记录 ----
//   击杀活动怪 / 任务怪、TTL 到点，都只把 visible 置 false、记录留在 npcList 里；
//   而上面一族 Refresh* 的「本图已有数量」是按 tag 数的 —— 隐藏记录照样被数进去，
//   于是「怪已经没了，却再也不补刷」。这里统一把隐藏的静态 NPC 真删掉（模拟玩家/潜行外不碰），
//   删完重新定位 simPlayer（vector 搬家会让旧指针失效）。
void PurgeKilledNpcs(NpcSpawnCtx& c)
{
    auto& npcList = c.npcList;
    size_t w = 0;
    bool removed = false;
    for (size_t r = 0; r < npcList.size(); ++r)
    {
        const NpcInfo& n = npcList[r];
        if (!n.visible && n.type == NpcType::Static)
        {
            removed = true;
            continue;
        }
        if (w != r) npcList[w] = std::move(npcList[r]);
        ++w;
    }
    if (!removed) return;
    npcList.resize(w);
    c.simPlayer = nullptr;
    for (auto& n : npcList)
        if (n.type == NpcType::Player) { c.simPlayer = &n; break; }
    Log("[PURGE] 清掉已消失的静态NPC记录，余 %d 条\n", (int)npcList.size());
}

// ---- 称谓剧情怪：按 lua 坐标补 NPC（称谓1_教训飞贼/食婴鬼/食婴鬼手下）----
//   lua 这些怪是地图固定点，任务进度到攻击步才可见；进度推进后由这里撤掉。
void RefreshStoryNpc(NpcSpawnCtx& c)
{
    auto& map        = c.map;
    auto& roleId     = c.roleId;
    auto& npcList    = c.npcList;
    auto& simPlayer  = c.simPlayer;
    auto& currentMapFile = c.currentMapFile;
    if (!map || roleId <= 0) return;

    const int mapId = MapIdFromPath(currentMapFile);
    std::vector<StoryQuest::TargetNpc> need;
    StoryQuest::PendingTargets(roleId, mapId, &need);

    bool changed = false;
    for (auto it = npcList.begin(); it != npcList.end();)
    {
        if (StoryQuest::IsStoryScript(it->script))
        {
            bool keep = false;
            for (auto& t : need)
                if (it->name == t.name && it->script == t.script) { keep = true; break; }
            if (!keep) { it = npcList.erase(it); changed = true; continue; }
        }
        ++it;
    }

    const int cellRows = map->height / 20;
    for (auto& t : need)
    {
        bool exists = false;
        for (auto& n : npcList)
            if (n.name == t.name && n.script == t.script) { exists = true; break; }
        if (exists) continue;

        const int topY = cellRows - t.gy;
        if (t.gx <= 0 || topY <= 0 || topY >= cellRows) continue;

        NpcInfo npc;
        npc.id        = t.shape;
        npc.name      = t.name;
        npc.script    = t.script;
        npc.type      = NpcType::Static;
        npc.avatarId  = t.shape;
        npc.category  = "任务";
        npc.worldX    = (float)t.gx;
        npc.worldY    = (float)topY;
        npc.homeX = npc.spawnX = npc.worldX * 20.0f;
        npc.homeY = npc.spawnY = npc.worldY * 20.0f;
        npcList.push_back(std::move(npc));
        changed = true;
        Log("[STORYNPC] 图%d 刷出剧情怪 %s (%d,%d)\n", mapId, t.name.c_str(), t.gx, t.gy);
    }
    if (changed)
    {
        simPlayer = nullptr;
        for (auto& n : npcList)
            if (n.type == NpcType::Player) { simPlayer = &n; break; }
    }
}
