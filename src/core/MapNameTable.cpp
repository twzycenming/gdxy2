#include <vector>
#include "core/GameData.hpp"   // 运行时数据表（.inc 已改为从 data/tables/*.dat 装配）

#include "core/MapNameTable.hpp"

namespace
{
struct MapNameEntry { int id; const char* name; };

// 生成的静态表（tools/gen_map_names.py -> src/core/MapNameData.inc）
#include "MapNameData.inc"
}

namespace MapNameTable
{

int Count()
{
    return kMapNameRowCount;
}

int FindId(const std::string& name, const std::function<bool(int)>& exists)
{
    if (name.empty()) return 0;
    for (int i = 0; i < kMapNameRowCount; ++i)
    {
        const MapNameEntry& r = kMapNameTable[i];
        if (r.name == nullptr || name != r.name) continue;
        if (!exists || exists(r.id))
            return (r.id >= 100000 && r.id < 110000) ? (r.id - 100000) : r.id;
    }
    return 0;
}

std::vector<int> IdsOf(const std::string& name)
{
    std::vector<int> out;
    if (name.empty()) return out;
    for (int i = 0; i < kMapNameRowCount; ++i)
    {
        const MapNameEntry& r = kMapNameTable[i];
        if (r.name == nullptr || name != r.name) continue;
        const int id = (r.id >= 100000 && r.id < 110000) ? (r.id - 100000) : r.id;
        bool dup = false;
        for (size_t k = 0; k < out.size(); ++k)
            if (out[k] == id) { dup = true; break; }
        if (!dup) out.push_back(id);
    }
    return out;
}

std::string NameOf(int id)
{
    for (int i = 0; i < kMapNameRowCount; ++i)
        if (kMapNameTable[i].id == id) return kMapNameTable[i].name;
    // lua 子场景用长号（101300 白骨山），本工程地图文件是短号（newscene\1300.map），
    // MapIdFromPath 只取得到 1300；短号查不到名字时按「去 10 前缀」再查一次长号，
    // 否则这三张图的左上角地图名会空白。
    if (id > 0 && id < 100000)
    {
        const int alt = id + 100000;
        for (int i = 0; i < kMapNameRowCount; ++i)
            if (kMapNameTable[i].id == alt) return kMapNameTable[i].name;
    }
    return std::string();
}

} // namespace MapNameTable
