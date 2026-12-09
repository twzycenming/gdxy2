#include <vector>
#include "core/GameData.hpp"   // 运行时数据表（.inc 已改为从 data/tables/*.dat 装配）

#include "AnimFactory.h"
#include "WdfManager.hpp"
#include "utils.hpp"
#include "res/ResLoad.h"
#include <cstdlib>
#include <cstring>
#include <vector>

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
static const NpcConfig kExtraNpcsChangan[] = {
    // Stealth(2)：平时隐身，定时显形走动一段
    {11,   "神秘仙人",   150.0f,  75.0f, 1, 2, 0.0f, 160.0f, 40.0f},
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
    for (int i = 0; i < kNpcMapTableCount; ++i) {
        const NpcMapEntry& e = kNpcMapTable[i];
        if (e.mapId != mapId) continue;
        NpcConfig cfg{};
        cfg.id        = (e.shape > 0) ? e.shape : 37;   // 外形缺失时按 lua getshapeid 回落 37
        cfg.name      = e.name;
        cfg.tileX     = (float)e.x;
        // lua 地图\NPC.lua:29  self.y = math.floor((map.高度 - t.Y) * 20)：
        // npc.lua 的 Y 是「从地图底边算的格」，本工程世界坐标是顶部原点，这里翻一次
        cfg.tileY     = (float)((mapTileH > 0) ? (mapTileH - e.y) : e.y);
        cfg.direction = e.dir;
        cfg.type      = (int)NpcType::Static;
        cfg.script    = e.script;
        cfg.category  = e.category;
        NpcInfo n;
        n.Init(cfg);
        npcs.push_back(std::move(n));
    }
    if (mapId == 1208) {   // 出生图额外挂上本工程那批会走的 NPC
        for (const auto& cfg : kExtraNpcsBirth) {
            NpcInfo n;
            n.Init(cfg);
            n.wanderTimer = 1.0f + (rand() % 40) / 10.0f;
            npcs.push_back(std::move(n));
            Log("[EXTRA] 图%d 附加会走的NPC %s（type=%d）\n", mapId, cfg.name, cfg.type);
        }
    }
    else if (mapId == 1001) {   // 长安：5 个模拟玩家 + 神秘仙人（落点交给 ScatterPlayers 随机）
        for (const auto& cfg : kExtraNpcsChangan) {
            NpcInfo n;
            n.Init(cfg);
            n.wanderTimer = 1.0f + (rand() % 40) / 10.0f;
            npcs.push_back(std::move(n));
            Log("[EXTRA] 图%d 附加会走的NPC %s（type=%d）\n", mapId, cfg.name, cfg.type);
        }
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
    for (int i = 0; i < kNpcMapTableCount; ++i)
    {
        const NpcMapEntry& e = kNpcMapTable[i];
        NpcTableRow r;
        r.mapId = e.mapId;
        r.name  = e.name ? e.name : "";
        r.x     = e.x;
        r.y     = e.y;
        r.script = e.script ? e.script : "";
        v.push_back(r);
    }
    return v;
}

// lua 角色_小地图(id)：遍历固定NPC，返回 名称/分类/x(格)/y(格，底部起算)
std::vector<MiniMapNpcMark> GetMiniMapNpcs(int mapId, int mapTileH)
{
    std::vector<MiniMapNpcMark> list;
    for (int i = 0; i < kNpcMapTableCount; ++i)
    {
        const NpcMapEntry& e = kNpcMapTable[i];
        if (e.mapId != mapId) continue;
        MiniMapNpcMark m;
        m.name = e.name ? e.name : "";
        m.category = (e.category && *e.category) ? e.category : "普通";
        m.tileX = (float)e.x;
        // npc.lua 的 y 从地图底边算；小地图缩略图和主角点都是顶部起算
        m.tileY = (float)((mapTileH > 0) ? (mapTileH - e.y) : e.y);
        list.push_back(std::move(m));
    }
    return list;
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
