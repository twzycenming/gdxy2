// ============================================================================
//  MapNameData.inc -- 地图编号 → 地图名（运行时装配）
//  原 .inc 静态表已加密为 data/tables/MapNameData.dat（tools/inc加密 生成）
//  字段：{ 地图编号, "地图名" }
// ============================================================================

static std::vector<MapNameEntry> BuildMapNameTable()
{
    std::vector<MapNameEntry> v;
    GameData::Rows t("MapNameData", "kMapNameTable");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        const GameData::Node& r = t[i];
        MapNameEntry d;
        d.id   = r[0].I();
        d.name = r[1].S();
        v.push_back(d);
    }
    return v;
}

static const std::vector<MapNameEntry> kMapNameTable = BuildMapNameTable();
static const int kMapNameRowCount = (int)kMapNameTable.size();
