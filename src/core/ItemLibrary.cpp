#include <vector>
#include "core/GameData.hpp"   // 运行时数据表（.inc 已改为从 data/tables/*.dat 装配）

// ============================================================================
//  ItemLibrary.cpp -- 物品库 / 神兵库 查询（数据表来自 lua，见 ItemLibrary.hpp）
// ============================================================================

#include "core/ItemLibrary.hpp"

#include <cstdio>
#include <cstring>
#include <unordered_map>

#include "ItemTable.inc"
#include "EquipTable.inc"

namespace
{
std::unordered_map<int, const ItemDef*>         g_byId;
std::unordered_map<std::string, const ItemDef*> g_byName;

// 坐骑五「才智双全」：lua 服务端直接 生成物品{名称='金铭神珠'...}，物品库里没有这 5 条定义，
//   补成剧情物品（id 用 9xxxx 段，不与正式物品冲突），否则背包读档会被当作未知物品跳过。
static const ItemDef kM5PearlItems[5] = {
    { 90001, "金铭神珠", "#Y五行神珠之一（坐骑五：才智双全）", 1 },
    { 90002, "巨木神珠", "#Y五行神珠之一（坐骑五：才智双全）", 1 },
    { 90003, "沧海神珠", "#Y五行神珠之一（坐骑五：才智双全）", 1 },
    { 90004, "烈焰神珠", "#Y五行神珠之一（坐骑五：才智双全）", 1 },
    { 90005, "混沌神珠", "#Y五行神珠之一（坐骑五：才智双全）", 1 },
};

const std::unordered_map<int, const ItemDef*>& ById()
{
    if (g_byId.empty())
    {
        for (int i = 0; i < kItemTableCount; ++i)
        {
            const ItemDef& d = kItemTable[i];
            // 同 id 多名字（例：id 1 同时是「默认」占位物品和「香草」）：
            // 以真实名字优先，占位名「默认」不覆盖已有条目
            auto it = g_byId.find(d.id);
            if (it == g_byId.end())
                g_byId.emplace(d.id, &d);
            else if (it->second->name && strcmp(it->second->name, "默认") == 0 &&
                     d.name && strcmp(d.name, "默认") != 0)
                it->second = &d;

            if (d.name && *d.name)
                g_byName.emplace(std::string(d.name), &d);
        }
        // 剧情物品追加（仅补缺失的名字，不覆盖正式物品表）
        for (int i = 0; i < 5; ++i)
        {
            if (g_byName.find(kM5PearlItems[i].name) == g_byName.end())
            {
                g_byId.emplace(kM5PearlItems[i].id, &kM5PearlItems[i]);
                g_byName.emplace(std::string(kM5PearlItems[i].name), &kM5PearlItems[i]);
            }
        }
    }
    return g_byId;
}

const std::unordered_map<std::string, const ItemDef*>& ByName()
{
    ById();
    return g_byName;
}
} // namespace

int ItemCount()
{
    return kItemTableCount;
}

const ItemDef* ItemById(int id)
{
    const auto& m = ById();
    auto it = m.find(id);
    return it == m.end() ? nullptr : it->second;
}

const ItemDef* ItemByName(const char* name)
{
    if (!name) return nullptr;
    const auto& m = ByName();
    auto it = m.find(std::string(name));
    return it == m.end() ? nullptr : it->second;
}

std::string ItemIconRelPath(int id)
{
    // 与 lua 资源文件名规则一致：不足 4 位补零（0001.tga），5/6 位原样（25594.tga / 130023.tga）
    char buf[64];
    snprintf(buf, sizeof(buf), "item/item120/%04d.tga", id);
    return std::string(buf);
}

int EquipCount()
{
    return kEquipTableCount;
}

const EquipDef* EquipByName(const char* name)
{
    if (!name) return nullptr;
    for (int i = 0; i < kEquipTableCount; ++i)
    {
        if (std::strcmp(kEquipTable[i]->name, name) == 0)
            return kEquipTable[i];
    }
    return nullptr;
}
