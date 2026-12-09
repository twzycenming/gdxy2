#include <vector>
#include "core/GameData.hpp"   // 运行时数据表（.inc 已改为从 data/tables/*.dat 装配）

#include "core/NpcDialogData.h"

namespace
{
// 生成的静态表（tools/gen_npc_dialog.py -> src/core/NpcDialogData.inc）
#include "NpcDialogData.inc"
#include "NpcDialogVariant.inc"
}

namespace NpcDialogData
{

const NpcDialogRecord* All()
{
    return kNpcDialogRows.data();
}

int Count()
{
    return kNpcDialogRowCount;
}

const NpcDialogRecord* FindByScript(const std::string& script, const std::string& opt)
{
    for (int i = 0; i < kNpcDialogRowCount; ++i)
    {
        const NpcDialogRecord& r = kNpcDialogRows[i];
        if (script == r.script && opt == r.opt) return &r;
    }
    return nullptr;
}

const NpcDialogRecord* FindByName(const std::string& npcName, const std::string& opt)
{
    // 脚本命名规则：npc/<地图>/<名称>.lua（可能还有 npc/<地图>/<子目录>/<名称>.lua）
    const std::string tail = "/" + npcName + ".lua";
    const std::string head = "npc/" + npcName + ".lua";

    for (int i = 0; i < kNpcDialogRowCount; ++i)
    {
        const NpcDialogRecord& r = kNpcDialogRows[i];
        if (opt != r.opt) continue;
        const std::string s = r.script;
        if (s == head) return &r;
        if (s.size() > tail.size() && s.compare(s.size() - tail.size(), tail.size(), tail) == 0)
            return &r;
    }
    return nullptr;
}

const NpcDialogVariantRecord* FindVariant(const std::string& script,
                                          const std::string& quest,
                                          int progress)
{
    if (progress <= 0) return nullptr;
    for (int i = 0; i < kNpcDialogVariantRowCount; ++i)
    {
        const NpcDialogVariantRecord& r = kNpcDialogVariantRows[i];
        if (script == r.script && quest == r.quest && progress == r.progress)
            return &r;
    }
    return nullptr;
}

const char* DefaultTalk()
{
    // lua scripts-Server配置\npc\默认.lua : NPC:NPC对话 -> '你找我有什么事？'
    return "你找我有什么事？";
}

}   // namespace NpcDialogData
