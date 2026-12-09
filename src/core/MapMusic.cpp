#include <vector>
#include "core/GameData.hpp"   // 运行时数据表（.inc 已改为从 data/tables/*.dat 装配）

#include "core/MapMusic.hpp"

struct MapMusicEntry
{
    int         mapId;
    const char* name;   // 音乐名，对应 music\<name>.mp3
};

// 生成的静态表（tools/gen_map_music.py → src/core/MapMusicData.inc）
#include "core/MapMusicData.inc"

namespace MapMusic
{

const char* NameFor(int mapId)
{
    // 表是生成顺序（地图库原文顺序），只有 300 多条，直接顺序查（进图才调一次）
    for (int i = 0; i < kMapMusicRowCount; ++i)
        if (kMapMusicTable[i].mapId == mapId) return kMapMusicTable[i].name;
    // 同 MapNameTable：lua 长号（101300 白骨山）→ 客户端短号 1300，短号查不到再补 100000 查一次。
    if (mapId > 0 && mapId < 100000)
        for (int i = 0; i < kMapMusicRowCount; ++i)
            if (kMapMusicTable[i].mapId == mapId + 100000) return kMapMusicTable[i].name;
    return "";
}

int Count()
{
    return kMapMusicRowCount;
}

} // namespace MapMusic
