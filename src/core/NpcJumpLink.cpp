#include <vector>
#include "core/GameData.hpp"   // 运行时数据表（.inc 已改为从 data/tables/*.dat 装配）

#include "core/NpcJumpLink.hpp"

#include "core/NpcJumpLink.inc"   // 生成物：kNpcJumpLinks / kNpcJumpLinkCount

namespace NpcJumpLink
{

int Count()
{
    return kNpcJumpLinkCount;
}

const NpcJumpLinkEntry* Find(int mid, int gx, int gy, int tid)
{
    const NpcJumpLinkEntry* best = nullptr;
    int bestD = 0;
    for (int i = 0; i < kNpcJumpLinkCount; ++i)
    {
        const NpcJumpLinkEntry& e = kNpcJumpLinks[i];
        if (e.mid != mid || e.tid != tid) continue;
        const int d = (e.npcX > gx ? e.npcX - gx : gx - e.npcX)
                    + (e.npcY > gy ? e.npcY - gy : gy - e.npcY);
        if (!best || d < bestD) { bestD = d; best = &e; }
    }
    return best;
}

} // namespace NpcJumpLink
