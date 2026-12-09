// ============================================================================
//  SummonYuanqiTable.inc -- 召唤兽元气提升（运行时装配）
//  原 .inc 静态表已加密为 data/tables/SummonYuanqiTable.dat（tools/inc加密 生成）
// ============================================================================

static std::vector<SummonYuanqiRow> BuildSummonYuanqiTable()
{
    std::vector<SummonYuanqiRow> v;
    GameData::Rows t("SummonYuanqiTable", "kSummonYuanqiTable");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        const GameData::Node& r = t[i];
        SummonYuanqiRow d;
        d.name = r[0].S();
        d.gain = (float)r[1].D();
        v.push_back(d);
    }
    return v;
}

static const std::vector<SummonYuanqiRow> kSummonYuanqiTable = BuildSummonYuanqiTable();
static const int kSummonYuanqiCount = (int)kSummonYuanqiTable.size();
