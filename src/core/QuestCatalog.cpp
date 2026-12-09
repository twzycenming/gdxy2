#include <vector>
#include "core/GameData.hpp"   // 运行时数据表（.inc 已改为从 data/tables/*.dat 装配）

#include "core/QuestCatalog.h"

#include "QuestCatalog.inc"    // 生成的静态表 kQuestDefs / kQuestDefCount

namespace QuestCatalog
{

const QuestDef* All()
{
    return kQuestDefs.data();
}

int Count()
{
    return kQuestDefCount;
}

const QuestDef* FindByName(const std::string& name)
{
    for (int i = 0; i < kQuestDefCount; ++i)
    {
        // 名称完全一致优先
        if (name == kQuestDefs[i].name) return &kQuestDefs[i];
    }
    // 再试别名（lua 里 名称/别名 都可能被用作生成任务的入参）
    for (int i = 0; i < kQuestDefCount; ++i)
    {
        if (kQuestDefs[i].alias && *kQuestDefs[i].alias &&
            name == kQuestDefs[i].alias)
            return &kQuestDefs[i];
    }
    return nullptr;
}

const QuestDef* FindByNid(int nid)
{
    for (int i = 0; i < kQuestDefCount; ++i)
        if (kQuestDefs[i].nid == nid) return &kQuestDefs[i];
    return nullptr;
}

bool Visible(const QuestDef& d)
{
    // lua 角色_打开任务窗口：过滤 是否BUFF / 是否隐藏
    return !d.isBuff && !d.isHidden;
}

std::string DetailOf(const std::string& name)
{
    const QuestDef* d = FindByName(name);
    if (d && d->detail && *d->detail) return d->detail;
    return "无详情";
}

std::string DisplayNameOf(const std::string& name)
{
    const QuestDef* d = FindByName(name);
    if (d && d->alias && *d->alias) return d->alias;
    return name;
}

std::string TypeOf(const std::string& name)
{
    const QuestDef* d = FindByName(name);
    if (d && d->type && *d->type) return d->type;
    return "其它任务";
}

}   // namespace QuestCatalog
