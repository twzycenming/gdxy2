#include <vector>
#include "core/GameData.hpp"   // 运行时数据表（.inc 已改为从 data/tables/*.dat 装配）

#include "AnimFactory.h"
#include "WdfManager.hpp"
#include "utils.hpp"
#include "res/ResLoad.h"
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <map>
#include <string>
#include <vector>
#include "utils.hpp"

// ==================== 判断 "0x..." 形式的 WDF 哈希 ====================
static bool LooksLikeHexId(const char* s, uint32_t* outId)
{
    if (!s || !(s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))) return false;
    const char* p = s + 2;
    if (*p == '\0') return false;
    for (const char* q = p; *q; ++q) {
        char c = *q;
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) return false;
    }
    if (strlen(p) > 8) return false;
    *outId = (uint32_t)strtoul(p, nullptr, 16);
    return true;
}

namespace Anim {

// ==================== ① 散装单段动画 ====================
std::unique_ptr<Was> Create(SDL_Renderer* renderer, const char* source)
{
    if (!renderer || !source || !*source) return nullptr;

    std::unique_ptr<Was>   was = std::make_unique<Was>();
    std::vector<uint8_t>   buf;
    uint32_t               id = 0;

    // 1) "0x..." 形式：走 WDF 资源哈希
    if (LooksLikeHexId(source, &id)) {
        if (!WdfManager::Instance().GetResource(id, buf)) return nullptr;
        if (!was->LoadFromMemory(renderer, buf.data(), (int)buf.size())) return nullptr;
        return was;
    }

    // 2) 本地文件（.was / 导出的 .tcp）
    if (was->Load(renderer, source)) return was;

    // 2.5) [asset policy] 解包 data 目录优先（与 lua 同源），WDF 兜底
    if (ResLoadLooseFirst(source, buf, nullptr) &&
        was->LoadFromMemory(renderer, buf.data(), (int)buf.size()))
        return was;

    // 3) WDF 内部路径，如 "char\0019\defend.tcp"
    buf.clear();
    if (WdfManager::Instance().GetResourceByName(source, buf) &&
        was->LoadFromMemory(renderer, buf.data(), (int)buf.size()))
        return was;

    return nullptr;
}

// ==================== ② 角色动画包 ====================
std::unique_ptr<HeroAnim> CreateCharacter(SDL_Renderer* renderer, int charId, bool standOnly, int direction, uint32_t dye)
{
    if (!renderer) return nullptr;
    std::unique_ptr<HeroAnim> anim = std::make_unique<HeroAnim>();
    anim->direction = direction;
    if (!anim->LoadFromMemory(renderer, charId, standOnly, dye)) return nullptr;
    return anim;
}

// ==================== ③ 地图 NPC 名单 ====================
// 全量 NPC 数据（754 条 / 228 张图）由 tools/gen_npc_map.py 从 2-服务端\data\npc.lua 生成，
// 字段：{ 地图编号, 外形, "名称", 格x, 格y, 方向, "脚本" }。
// 本工程的 tile 已和 lua 对齐成 20×20 一格，所以表里的格坐标可以直接用，不做换算。
//   id   = lua 的 外形 —— 同时决定 站立动画 shape/char/%04d/stand.tcp
//          和 对话头像 photo/npc/%04d.tga（npc.lua 没有 头像 字段 → 客户端回落到 外形）
struct NpcMapEntry { int mapId; int shape; const char* name; int x; int y; int dir; const char* script; const char* category; };
#include "../core/NpcMapData.inc"

// ==================== ③-1 地图 NPC 坐标覆盖（assets/data/npc_pos.ini） ====================
// 原 NpcMapData.dat 加密+签名，运行时不可改；这里把游戏内 GM 调好的坐标写到可写覆盖表，
// 下次建图（以及小地图 / 导出）时优先使用覆盖坐标。
// 文件行格式：表行索引|地图编号|x|y(底边起算格)|NPC名称
namespace {

struct NpcPosOverride
{
    int         mapId = 0;
    int         x = 0;
    int         y = 0;
    std::string name;
};

std::string NpcPosOverridePath()
{
#if defined(_WIN32)
    return ResDataPathGbk("npc_pos.ini");
#else
    return ResDataPath("npc_pos.ini");
#endif
}

std::string TrimNpcOv(std::string s)
{
    while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ' || s.back() == '\t'))
        s.pop_back();
    size_t p = 0;
    while (p < s.size() && (s[p] == ' ' || s[p] == '\t')) ++p;
    return s.substr(p);
}

std::map<int, NpcPosOverride> LoadNpcPosOverrides()
{
    std::map<int, NpcPosOverride> out;
    FILE* f = std::fopen(NpcPosOverridePath().c_str(), "rb");
    if (!f) return out;
    char line[1024];
    while (std::fgets(line, sizeof(line), f))
    {
        std::string s = TrimNpcOv(line);
        if (s.empty() || s[0] == '#' || s[0] == ';') continue;
        int idx = -1, mid = 0, x = 0, y = 0;
        if (std::sscanf(s.c_str(), "%d|%d|%d|%d", &idx, &mid, &x, &y) != 4) continue;
        if (idx < 0 || mid <= 0) continue;
        NpcPosOverride o;
        o.mapId = mid;
        o.x = x;
        o.y = y;
        // 第 4 个 '|' 后面是备注名（只用于人工查看；解析失败不影响坐标）
        size_t p = 0;
        for (int k = 0; k < 4; ++k)
        {
            p = s.find('|', p);
            if (p == std::string::npos) break;
            ++p;
        }
        if (p != std::string::npos && p <= s.size()) o.name = s.substr(p);
        out[idx] = o;
    }
    std::fclose(f);
    return out;
}

bool NpcOverrideFor(int tableIndex, int mapId,
                    const std::map<int, NpcPosOverride>& ov,
                    int* x, int* y)
{
    auto it = ov.find(tableIndex);
    if (it == ov.end() || it->second.mapId != mapId) return false;
    *x = it->second.x;
    *y = it->second.y;
    return true;
}

}  // namespace

// 本工程自己那批「会走的 NPC」：按用户要求不改成站桩。
//   · 神秘仙人（Stealth：平时隐身、定时显形走动）也放到长安(1001)
//   · 模拟玩家（Player：自己寻路乱逛、点他就跟着走）分成两拨：
//       5 个留在出生图 1208、5 个改投长安(1001)，进图后由 ScatterPlayers 用
//       （已播种的）rand() 在本图可走点里随机撒开 —— 所以这里的 tileX/tileY 只是占位，
//       不再是固定落点（旧版每次都落在同一处，重进游戏也一样）。
static const NpcConfig kExtraNpcsBirth[] = {
    // Player(3)：模拟玩家（出生图这一拨）
    {12, "也门豪侠",    30.0f, 110.0f, 1, 3, 600.0f},
    {13, "床天",        60.0f, 100.0f, 1, 3, 600.0f},
    {14, "叶家老二",   150.0f, 100.0f, 1, 3, 600.0f},
    {15, "京城苏家",   120.0f,  30.0f, 1, 3, 600.0f},
    {16, "江城王家",    55.0f,  60.0f, 1, 3, 600.0f},
    {22, "测绘队",     140.0f,  15.0f, 1, 3, 600.0f},
};

// 长安(1001) 这一拨：5 个模拟玩家 + 神秘仙人（隐身/定时显形）
// ★ 坐标口径（与角色信息栏 / 小地图 / lua 的「角色显示坐标」一致）：
//   x / y / 目标 y 都是「格，y 从地图底边往上数」，显示坐标 (x, y) = (tileX, tileY)。
//   进图建 NPC 时会统一按 mapTileH 翻成工程世界坐标（顶部起算：worldY = mapTileH - y），
//   与固定 NPC 表（npc.lua 也是底边起算）同一套，不用再自己翻。
static const NpcConfig kExtraNpcsChangan[] = {
    // Stealth(2)：平时隐身，定时显形走动一段
    //   显示坐标 (173,106)（长安 252 格高 → 工程世界顶部起算 y = 252 - 106 = 146）
    {11,   "神秘仙人",   173.0f,  106.0f, 1, 2, 0.0f, 214.0f, 183.0f},
    {17, "李寻欢",     145.0f,  60.0f, 1, 3, 600.0f},
    {18, "蘑菇",        95.0f, 125.0f, 1, 3, 600.0f},
    {19, "小鬼",        20.0f,  45.0f, 1, 3, 600.0f},
    {20, "哈哈又",     165.0f, 120.0f, 1, 3, 600.0f},
    {21, "孤独成",      95.0f,  45.0f, 1, 3, 600.0f},
};

// 按地图编号建 NPC（lua 的做法：__沙盒 按 mid 从 data/npc.lua 过滤后 地图:加载NPC(list)）
std::vector<NpcInfo> CreateNpcsForMap(int mapId, int mapTileH)
{
    std::vector<NpcInfo> npcs;
    const std::map<int, NpcPosOverride> posOv = LoadNpcPosOverrides();
    for (int i = 0; i < kNpcMapTableCount; ++i) {
        const NpcMapEntry& e = kNpcMapTable[i];
        if (e.mapId != mapId) continue;
        int ex = e.x, ey = e.y;
        NpcOverrideFor(i, e.mapId, posOv, &ex, &ey);
        NpcConfig cfg{};
        cfg.id        = (e.shape > 0) ? e.shape : 37;   // 外形缺失时按 lua getshapeid 回落 37
        cfg.name      = e.name;
        cfg.tileX     = (float)ex;
        // lua 地图\NPC.lua:29  self.y = math.floor((map.高度 - t.Y) * 20)：
        // npc.lua 的 Y 是「从地图底边算的格」，本工程世界坐标是顶部原点，这里翻一次
        cfg.tileY     = (float)((mapTileH > 0) ? (mapTileH - ey) : ey);
        cfg.direction = e.dir;
        cfg.type      = (int)NpcType::Static;
        cfg.script    = e.script;
        cfg.category  = e.category;
        NpcInfo n;
        n.Init(cfg);
        n.mapNpcIndex = i;
        n.mapNpcMapId = mapId;
        npcs.push_back(std::move(n));
    }
    if (mapTileH <= 0) mapTileH = 1;
    // 附加 NPC 表的 x/y/目标 y 与角色显示坐标同口径（y 从底边起算），
    // 进 Init 前统一翻成世界坐标（顶部起算），和上面固定 NPC 表的 mapTileH - ey 完全一致。
    auto initExtra = [&](const NpcConfig& src) {
        NpcConfig cfg = src;
        cfg.tileY = (float)mapTileH - cfg.tileY;
        if (cfg.destTileY > 0.0f) cfg.destTileY = (float)mapTileH - cfg.destTileY;
        NpcInfo n;
        n.Init(cfg);
        // 非组队假人（地图上随机游走的模拟玩家，如 1208 的测绘队）统一按 0 转角色名字颜色上色；
        // 组队跟随体不经过这里（SpawnFreeTeam / 伙伴跟随体会自己按转生或主角色设置），不受影响。
        if (cfg.type == (int)NpcType::Player)
        {
            n.reincarn  = 0;
            n.nameColor = RoleNameColorOfReincarn(0);
        }
        n.wanderTimer = 1.0f + (rand() % 40) / 10.0f;
        npcs.push_back(std::move(n));
        Log("[EXTRA] 图%d 附加会走的NPC %s（type=%d）显示坐标(%.0f,%.0f) → 世界格(%.0f,%.0f)\n",
            mapId, cfg.name, cfg.type, src.tileX, src.tileY, n.worldX, n.worldY);
    };
    if (mapId == 1208) {   // 出生图额外挂上本工程那批会走的 NPC
        for (const auto& cfg : kExtraNpcsBirth)
            initExtra(cfg);
    }
    else if (mapId == 1001) {   // 长安：5 个模拟玩家 + 神秘仙人（落点交给 ScatterPlayers 随机）
        for (const auto& cfg : kExtraNpcsChangan)
            initExtra(cfg);
    }
    return npcs;
}

std::vector<NpcInfo> CreateNpcs()
{
    return CreateNpcsForMap(1208, 165);   // 1208 高 3300px = 165 格
}

std::vector<NpcTableRow> AllNpcEntries()
{
    std::vector<NpcTableRow> v;
    v.reserve(kNpcMapTableCount);
    const std::map<int, NpcPosOverride> posOv = LoadNpcPosOverrides();
    for (int i = 0; i < kNpcMapTableCount; ++i)
    {
        const NpcMapEntry& e = kNpcMapTable[i];
        int ex = e.x, ey = e.y;
        NpcOverrideFor(i, e.mapId, posOv, &ex, &ey);
        NpcTableRow r;
        r.mapId = e.mapId;
        r.name  = e.name ? e.name : "";
        r.x     = ex;
        r.y     = ey;
        r.script = e.script ? e.script : "";
        v.push_back(r);
    }
    return v;
}

// lua 角色_小地图(id)：遍历固定NPC，返回 名称/分类/x(格)/y(格，底部起算)
std::vector<MiniMapNpcMark> GetMiniMapNpcs(int mapId, int mapTileH)
{
    std::vector<MiniMapNpcMark> list;
    const std::map<int, NpcPosOverride> posOv = LoadNpcPosOverrides();
    for (int i = 0; i < kNpcMapTableCount; ++i)
    {
        const NpcMapEntry& e = kNpcMapTable[i];
        if (e.mapId != mapId) continue;
        int ex = e.x, ey = e.y;
        NpcOverrideFor(i, e.mapId, posOv, &ex, &ey);
        MiniMapNpcMark m;
        m.name = e.name ? e.name : "";
        m.category = (e.category && *e.category) ? e.category : "普通";
        m.tileX = (float)ex;
        // npc.lua 的 y 从地图底边算；小地图缩略图和主角点都是顶部起算
        m.tileY = (float)((mapTileH > 0) ? (mapTileH - ey) : ey);
        list.push_back(std::move(m));
    }
    return list;
}

bool SaveNpcPositionOverride(int mapId, int tableIndex, const std::string& name,
                             int x, int bottomY, std::string* err)
{
    if (mapId <= 0 || tableIndex < 0)
    {
        if (err) *err = "不是地图配置表中的 NPC，无法保存";
        return false;
    }
    if (x < 0 || bottomY < 0)
    {
        if (err) *err = "坐标不能为负数";
        return false;
    }

    std::map<int, NpcPosOverride> ov = LoadNpcPosOverrides();
    auto old = ov.find(tableIndex);
    if (old != ov.end() && old->second.mapId != mapId)
    {
        if (err) *err = "覆盖表行索引与地图编号冲突";
        return false;
    }

    NpcPosOverride o;
    o.mapId = mapId;
    o.x = x;
    o.y = bottomY;
    o.name = name;
    for (size_t i = 0; i < o.name.size(); ++i)
        if (o.name[i] == '|' || o.name[i] == '\r' || o.name[i] == '\n') o.name[i] = ' ';
    ov[tableIndex] = o;

    const std::string path = NpcPosOverridePath();
    const std::string tmp = path + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f)
    {
        if (err) *err = "无法写入覆盖文件";
        return false;
    }
    std::fprintf(f, "# NPC 坐标覆盖配置（游戏内 GM 动画边框编辑，Alt+S 自动保存）\n");
    std::fprintf(f, "# 格式: 表行索引|地图编号|x|y(地图底边起算，20px 格)|NPC名称\n");
    for (auto& kv : ov)
        std::fprintf(f, "%d|%d|%d|%d|%s\n", kv.first, kv.second.mapId,
                     kv.second.x, kv.second.y, kv.second.name.c_str());
    bool writeOk = (std::fflush(f) == 0) && !std::ferror(f);
    std::fclose(f);
    if (!writeOk)
    {
        std::remove(tmp.c_str());
        if (err) *err = "写入覆盖文件失败";
        return false;
    }
    std::remove(path.c_str());
    if (std::rename(tmp.c_str(), path.c_str()) != 0)
    {
        std::remove(tmp.c_str());
        if (err) *err = "替换覆盖文件失败";
        return false;
    }
    return true;
}

// ==================== ④ 战斗敌人名单 ====================
std::vector<BattleEnemy> CreateBattleEnemies(int count, int firstCharId)
{
    if (count < 0) count = 0;
    std::vector<BattleEnemy> enemies;
    enemies.reserve(count);
    for (int i = 0; i < count; ++i) {
        enemies.emplace_back();
        enemies.back().charId = firstCharId + i;
    }
    return enemies;
}

// ==================== ⑤ 战斗出场顺序表 ====================
std::vector<BattleActor> CreateBattleActors(HeroAnim* hero,
                                            const std::vector<BattleEnemy>& enemies)
{
    std::vector<BattleActor> actors;
    actors.reserve(enemies.size() + 1);
    if (hero)
        actors.push_back(BattleActor{ hero, "hero", 0, true });
    for (const auto& be : enemies) {
        if (!be.loaded || !be.sprite) continue;
        actors.push_back(BattleActor{ be.sprite.get(),
                                      "enemy_" + std::to_string(be.charId), 0, true });
    }
    return actors;
}

// ==================== ⑥ 逐帧预载敌人动画 ====================
// 每帧只推进一个敌人：先建动画包，再逐个加载战斗动作。
// 返回 true 表示全部敌人就绪。
bool LoadBattleEnemiesStep(SDL_Renderer* renderer,
                           std::vector<BattleEnemy>& enemies,
                           int& cursor)
{
    while (cursor < (int)enemies.size()) {
        BattleEnemy& be = enemies[cursor];

        if (be.failed) { ++cursor; continue; }

        // 第一步：创建角色动画包
        if (!be.loaded) {
            // 战斗懒加载：只装 guard/attack/rush/hit/die，run/walk/stand 不装
            //   （地图上行走才用得到；magic/defend 等真用到时由 Play/PlayOnce 补载）
            be.sprite = std::make_unique<HeroAnim>();
            if (!be.sprite->InitBattleLite(renderer, be.charId, be.dyeColor)) {
                be.sprite.reset();
                be.failed = true;
                Log("[BATTLE] 敌人动画加载失败 id=%d\n", be.charId);
                ++cursor;
                continue;
            }
            be.loaded = true;
            be.sprite->SetDirection(0);
            be.sprite->Play(HeroAnim::Action::Guard);
            return false;      // 一帧只处理一个
        }

        // 第二步：懒加载模式没有"预载全部战斗动作"这一步，直接算就绪
        if (be.sprite->IsBattleLite()) {
            ++cursor;
            return false;
        }
        ++cursor;
        return false;
    }
    return true;
}

} // namespace Anim
