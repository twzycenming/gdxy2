// ============================================================================
//  SummonExpTable.inc -- 召唤兽经验库（下标 = 等级 0 基）（运行时装配）
//  原 .inc 静态表已加密为 data/tables/SummonExpTable.dat（tools/inc加密 生成）
// ============================================================================

static std::vector<long long> BuildSummonExpTable()
{
    std::vector<long long> v;
    GameData::Rows t("SummonExpTable", "kSummonExpTable");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
        v.push_back(t[i].I64());
    return v;
}

static const std::vector<long long> kSummonExpTable = BuildSummonExpTable();
static const int kSummonExpCount = (int)kSummonExpTable.size();
