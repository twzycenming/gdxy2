// ============================================================================
//  MapJumpData.inc -- 地图跳转点（运行时装配）
//  原 .inc 静态表已加密为 data/tables/MapJumpData.dat（tools/inc加密 生成）
//  字段：{ 源图, 源格x, 源格y, 目标图, 目标格x, 目标格y, 是否NPC传送, "说明" }
// ============================================================================

static std::vector<MapJumpEntry> BuildMapJumpTable()
{
    std::vector<MapJumpEntry> v;
    GameData::Rows t("MapJumpData", "kMapJumpTable");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        const GameData::Node& r = t[i];
        MapJumpEntry d;
        d.mid   = r[0].I();
        d.gx    = r[1].I();
        d.gy    = r[2].I();
        d.tid   = r[3].I();
        d.tx    = r[4].I();
        d.ty    = r[5].I();
        d.isNpc = r[6].I();
        d.desc  = r[7].S();
        // lua 的 jump.lua 用长号（101295 四圣庄 / 101299 万寿山 / 101300 白骨山 /
        // 101301 白骨洞），本工程地图文件是短号（newscene\1299.map），MapIdFromPath
        // 只取得到短号。这里统一折成短号，否则这几张图的踩点门和 NPC 传送全查不到（[JUMP] 0 个）。
        if (d.mid >= 100000 && d.mid < 110000) d.mid -= 100000;
        if (d.tid >= 100000 && d.tid < 110000) d.tid -= 100000;
        v.push_back(d);
    }
    return v;
}

// 注意：可写（GM 传送点坐标编辑保存后同步更新内存，避免本局回图又跳回旧坐标）
static std::vector<MapJumpEntry> kMapJumpTable = BuildMapJumpTable();
static const int kMapJumpRowCount = (int)kMapJumpTable.size();
