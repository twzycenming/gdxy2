// ============================================================================
//  NpcMapData.inc -- 地图 NPC 表（运行时装配）
//  原 .inc 静态表已加密为 data/tables/NpcMapData.dat（tools/inc加密 生成）
//  字段：{ 地图编号, 外形, "名称", 格x, 格y, 方向, "脚本", "分类" }
//  分类：普通/任务/商业/传送，供小地图 NPC 标记过滤与着色
// ============================================================================

static std::vector<NpcMapEntry> BuildNpcMapTable()
{
    std::vector<NpcMapEntry> v;
    GameData::Rows t("NpcMapData", "kNpcMapTable");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        const GameData::Node& r = t[i];
        NpcMapEntry d;
        // lua 的 mid 有两套写法：主城/大图用短号（1208/1174），子场景用 101xxx（101349 灵兽村）。
        // 本工程地图文件是短号（newscene\1349.map），MapIdFromPath 取到 1349，
        // 所以这里把 >=10000 的 mid 归一到短号（101349→1349），否则子场景的 NPC 永远匹配不上。
        d.mapId  = r[0].I();
        // 只对 10 前缀的长号（101300→1300）去前缀；110001 这种不是场景短号，不能 %10000。
        if (d.mapId >= 100000 && d.mapId < 110000) d.mapId -= 100000;
        d.shape  = r[1].I();
        d.name   = r[2].S();
        d.x      = r[3].I();
        d.y      = r[4].I();
        d.dir    = r[5].I();
        d.script = r[6].S();
        d.category = r[7].S();
        v.push_back(d);
    }
    return v;
}

static const std::vector<NpcMapEntry> kNpcMapTable = BuildNpcMapTable();
static const int kNpcMapTableCount = (int)kNpcMapTable.size();
