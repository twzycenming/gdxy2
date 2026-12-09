#include <vector>
#include "core/GameData.hpp"   // 运行时数据表（.inc 已改为从 data/tables/*.dat 装配）

#include "core/MapBg.hpp"

struct MapBgEntry
{
    int mapId;
    int bgId;      // 战斗背景地图号（lua 地图库的 bg 字段）
};

// 生成的静态表（tools/gen_map_bg.py → src/core/MapBgData.inc）
#include "core/MapBgData.inc"

namespace MapBg
{

int IdFor(int mapId)
{
    // 与 MapMusic 同一套做法：进战斗才查一次，直接顺序查
    for (int i = 0; i < kMapBgRowCount; ++i)
        if (kMapBgTable[i].mapId == mapId) return kMapBgTable[i].bgId;
    // 同 MapNameTable：lua 长号（101300 白骨山）→ 客户端短号 1300，短号查不到再补 100000 查一次。
    if (mapId > 0 && mapId < 100000)
        for (int i = 0; i < kMapBgRowCount; ++i)
            if (kMapBgTable[i].mapId == mapId + 100000) return kMapBgTable[i].bgId;
    // lua 地图.lua:25  self.背景 = t and t.bg or 104000
    return 104000;
}

int Count()
{
    return kMapBgRowCount;
}

} // namespace MapBg
