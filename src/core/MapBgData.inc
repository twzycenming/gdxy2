// ============================================================================
//  MapBgData.inc -- 地图战斗背景号（运行时装配）
//  原 .inc 静态表已加密为 data/tables/MapBgData.dat（tools/inc加密 生成）
//  字段：{ 地图编号, 战斗背景地图号 }
// ============================================================================

static std::vector<MapBgEntry> BuildMapBgTable()
{
    std::vector<MapBgEntry> v;
    GameData::Rows t("MapBgData", "kMapBgTable");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        const GameData::Node& r = t[i];
        MapBgEntry d;
        d.mapId = r[0].I();
        d.bgId  = r[1].I();
        v.push_back(d);
    }
    return v;
}

static const std::vector<MapBgEntry> kMapBgTable = BuildMapBgTable();
static const int kMapBgRowCount = (int)kMapBgTable.size();
