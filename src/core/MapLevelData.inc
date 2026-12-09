// ============================================================================
//  MapLevelData.inc -- 地图等级 + 不可捕捉外形（运行时装配）
//  原 .inc 静态表已加密为 data/tables/MapLevelData.dat（tools/inc加密 生成）
//  字段：{ 地图编号, 地图名, 地图等级(min), 等级上限(max) }
// ============================================================================

struct MapLevelEntry { int mapId; const char* name; int minLv; int maxLv; };

static std::vector<MapLevelEntry> BuildMapLevels()
{
    std::vector<MapLevelEntry> v;
    GameData::Rows t("MapLevelData", "kMapLevels");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        const GameData::Node& r = t[i];
        MapLevelEntry d;
        d.mapId = r[0].I();
        d.name  = r[1].S();
        d.minLv = r[2].I();
        d.maxLv = r[3].I();
        v.push_back(d);
    }
    return v;
}

static std::vector<int> BuildNoCaptureShapes()
{
    std::vector<int> v;
    GameData::Rows t("MapLevelData", "kNoCaptureShapes");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
        v.push_back(t[i].I());
    return v;
}

static const std::vector<MapLevelEntry> kMapLevels           = BuildMapLevels();
static const int                        kMapLevelRowCount    = (int)kMapLevels.size();
static const std::vector<int>           kNoCaptureShapes     = BuildNoCaptureShapes();
static const int                        kNoCaptureShapeCount = (int)kNoCaptureShapes.size();
