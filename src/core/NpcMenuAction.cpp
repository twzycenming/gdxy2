#include <vector>
#include "core/GameData.hpp"   // 运行时数据表（.inc 已改为从 data/tables/*.dat 装配）

#include "core/NpcMenuAction.h"

#include "core/NpcMenuAction.inc"

namespace NpcMenuAction
{

const NpcMenuActionRecord* Find(const std::string& script, const std::string& flag)
{
    for (int i = 0; i < kNpcMenuActionRowCount; ++i)
    {
        const NpcMenuActionRecord& r = kNpcMenuActionRows[i];
        if (script != r.script) continue;
        if (flag != r.flag) continue;
        return &r;
    }
    return nullptr;
}

int Count() { return kNpcMenuActionRowCount; }

}   // namespace NpcMenuAction
