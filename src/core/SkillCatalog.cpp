#include <vector>
#include "core/GameData.hpp"   // 运行时数据表（.inc 已改为从 data/tables/*.dat 装配）

// SkillCatalog.cpp
//   只为 lua 技能窗口提供静态目录 + 描述格式化；不参与战斗数值。
#include "core/SkillCatalog.hpp"

#include "war/SkillData.h"

#include <cstdio>
#include <cstring>

#include "SkillCatalog.inc"

namespace
{

void ReplaceAll(std::string& s, const char* from, const std::string& to)
{
    if (!from || !*from) return;
    size_t pos = 0;
    const size_t n = std::strlen(from);
    while ((pos = s.find(from, pos)) != std::string::npos)
    {
        s.replace(pos, n, to);
        pos += to.size();
    }
}

std::string Num(long long v)
{
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%lld", v);
    return buf;
}

} // namespace

int SkillCatalog::Count()
{
    return kSkillCatalogCount;
}

const SkillCatalog::Rec* SkillCatalog::At(int i)
{
    if (i < 0 || i >= kSkillCatalogCount) return nullptr;
    return &kSkillCatalog[i];
}

const SkillCatalog::Rec* SkillCatalog::Find(const std::string& name)
{
    for (int i = 0; i < kSkillCatalogCount; ++i)
        if (name == kSkillCatalog[i].name)
            return &kSkillCatalog[i];
    return nullptr;
}

int SkillCatalog::SortKey(const Rec* r)
{
    if (!r) return 0x7fffffff;
    return r->area * 100 + r->pos;
}

std::string SkillCatalog::Describe(const Rec* r, long long prof)
{
    if (!r || !r->desc) return std::string();
    std::string out = r->desc;

    if (const SkillDef* sd = FindSkillByName(r->name))
    {
        ReplaceAll(out, "{T}", Num(SkillTargetCount(sd, (double)prof)));
        ReplaceAll(out, "{R}", Num(SkillRounds(sd, (double)prof)));
    }
    else
    {
        ReplaceAll(out, "{T}", "?");
        ReplaceAll(out, "{R}", "?");
    }
    ReplaceAll(out, "{P}", Num(prof));
    return out;
}
