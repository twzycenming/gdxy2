// ============================================================================
//  MapMusicData.inc -- 地图音乐名（运行时装配）
//  原 .inc 静态表已加密为 data/tables/MapMusicData.dat（tools/inc加密 生成）
//  字段：{ 地图编号, "音乐名（music/<名字>.mp3）" }
// ============================================================================

static std::vector<MapMusicEntry> BuildMapMusicTable()
{
    std::vector<MapMusicEntry> v;
    GameData::Rows t("MapMusicData", "kMapMusicTable");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        const GameData::Node& r = t[i];
        MapMusicEntry d;
        d.mapId = r[0].I();
        d.name  = r[1].S();
        v.push_back(d);
    }
    return v;
}

static const std::vector<MapMusicEntry> kMapMusicTable = BuildMapMusicTable();
static const int kMapMusicRowCount = (int)kMapMusicTable.size();
