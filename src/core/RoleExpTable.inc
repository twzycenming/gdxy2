// ============================================================================
//  RoleExpTable.inc -- 人物经验库（转生 0~4 / 飞升）（运行时装配）
//  原 .inc 静态表已加密为 data/tables/RoleExpTable.dat（tools/inc加密 生成）
// ============================================================================

static std::vector<long long> BuildExpRow(const char* table)
{
    std::vector<long long> v;
    GameData::Rows t("RoleExpTable", table);
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
        v.push_back(t[i].I64());
    return v;
}

static const std::vector<long long> kExpRow1 = BuildExpRow("kExpRow1");
static const int                     kExpRow1N = (int)kExpRow1.size();
static const std::vector<long long> kExpRow2 = BuildExpRow("kExpRow2");
static const int                     kExpRow2N = (int)kExpRow2.size();
static const std::vector<long long> kExpRow3 = BuildExpRow("kExpRow3");
static const int                     kExpRow3N = (int)kExpRow3.size();
static const std::vector<long long> kExpRow4 = BuildExpRow("kExpRow4");
static const int                     kExpRow4N = (int)kExpRow4.size();
static const std::vector<long long> kExpRow5 = BuildExpRow("kExpRow5");
static const int                     kExpRow5N = (int)kExpRow5.size();
