#include <vector>
#include "core/GameData.hpp"   // 运行时数据表（.inc 已改为从 data/tables/*.dat 装配）

#include "core/MapJumpTable.hpp"

#include <deque>
#include <map>

namespace
{
// 生成的静态表（tools/gen_map_jumps.py -> src/core/MapJumpData.inc）
#include "MapJumpData.inc"
}

namespace MapJumpTable
{

int Count()
{
    return kMapJumpRowCount;
}

const MapJumpEntry* All()
{
    return kMapJumpTable.data();
}

std::vector<const MapJumpEntry*> ExitsFrom(int mapId)
{
    std::vector<const MapJumpEntry*> out;
    for (int i = 0; i < kMapJumpRowCount; ++i)
        if (kMapJumpTable[i].mid == mapId) out.push_back(&kMapJumpTable[i]);
    return out;
}

// lua 我的函数.lua:13 findPaths —— 同样以目标图为 key 做 BFS，
// 先到先得即为最短（lua 原版是逐层展开再挑最短，层序遍历等价）
std::vector<const MapJumpEntry*> FindPath(int fromMap, int toMap)
{
    std::vector<const MapJumpEntry*> out;
    if (fromMap == toMap) return out;

    std::map<int, const MapJumpEntry*> parent;   // 目标图 → 走到它的那条跳转
    std::map<int, bool> seen;
    seen[fromMap] = true;

    std::deque<int> q;
    q.push_back(fromMap);

    while (!q.empty())
    {
        const int cur = q.front();
        q.pop_front();
        // 同一跳优先「踩点」：地上有看得见的门就先走到门口踩上去，
        // 本图没有踩点出口时才退而用 NPC 传送（jump.lua 的 isNpc 标记）
        for (int pass = 0; pass < 2; ++pass)
        {
            for (int i = 0; i < kMapJumpRowCount; ++i)
            {
                const MapJumpEntry& e = kMapJumpTable[i];
                if (e.mid != cur) continue;
                if ((e.isNpc != 0) != (pass != 0)) continue;
                if (seen.find(e.tid) != seen.end()) continue;
                seen[e.tid] = true;
                parent[e.tid] = &e;
                if (e.tid == toMap)
                {
                    // 回溯成链
                    std::vector<const MapJumpEntry*> chain;
                    int k = toMap;
                    while (k != fromMap)
                    {
                        auto it = parent.find(k);
                        if (it == parent.end()) return std::vector<const MapJumpEntry*>();
                        chain.push_back(it->second);
                        k = it->second->mid;
                    }
                    for (int n = (int)chain.size() - 1; n >= 0; --n) out.push_back(chain[n]);
                    return out;
                }
                q.push_back(e.tid);
            }
        }
    }
    return out;
}

} // namespace MapJumpTable
