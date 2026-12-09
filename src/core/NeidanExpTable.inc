// ============================================================================
//  NeidanExpTable.inc -- 内丹经验库（下标 0 = 1 级）（运行时装配）
//  原 .inc 静态表已加密为 data/tables/NeidanExpTable.dat（tools/inc加密 生成）
// ============================================================================

static std::vector<long long> BuildNeidanExpTable()
{
    std::vector<long long> v;
    GameData::Rows t("NeidanExpTable", "kNeidanExpTable");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
        v.push_back(t[i].I64());
    return v;
}

static const std::vector<long long> kNeidanExpTable = BuildNeidanExpTable();
static const int kNeidanExpCount = (int)kNeidanExpTable.size();
