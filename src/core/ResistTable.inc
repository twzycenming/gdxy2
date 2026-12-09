// ============================================================================
//  ResistTable.inc -- 抗性库（组顺序 / 组内顺序 / 是否整数显示）（运行时装配）
//  原 .inc 静态表已加密为 data/tables/ResistTable.dat（tools/inc加密 生成）
// ============================================================================
#pragma once

struct ResistLibItem { const char* name; bool integer; };

static std::vector<ResistLibItem> BuildResistLib(const char* table)
{
    std::vector<ResistLibItem> v;
    GameData::Rows t("ResistTable", table);
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        const GameData::Node& r = t[i];
        ResistLibItem it;
        it.name    = r[0].S();
        it.integer = r[1].B();
        v.push_back(it);
    }
    return v;
}

static std::vector<std::vector<ResistLibItem> > BuildResistLibs()
{
    std::vector<std::vector<ResistLibItem> > v;
    for (int g = 0; g < 5; ++g)
    {
        const std::string tn = "kResistLib" + std::to_string(g);
        v.push_back(BuildResistLib(tn.c_str()));
    }
    return v;
}

static std::vector<const char*> BuildResistGroupNames()
{
    std::vector<const char*> v;
    GameData::Rows t("ResistTable", "kResistGroupNames");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
        v.push_back(t[i].S());
    return v;
}

static const std::vector<std::vector<ResistLibItem> > kResistLibs = BuildResistLibs();

static std::vector<int> BuildResistLibCounts()
{
    std::vector<int> v;
    for (size_t g = 0; g < kResistLibs.size(); ++g)
        v.push_back((int)kResistLibs[g].size());
    return v;
}

static const std::vector<int>           kResistLibCounts   = BuildResistLibCounts();
static const std::vector<const char*>   kResistGroupNames   = BuildResistGroupNames();
static const int                        kResistGroupCount   = (int)kResistGroupNames.size();
