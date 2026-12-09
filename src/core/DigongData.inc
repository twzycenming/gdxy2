// ============================================================================
//  DigongData.inc -- 地宫挑战怪物（副本等级 3 档 × 难度 2 档）（运行时装配）
//  原 .inc 静态表已加密为 data/tables/DigongData.dat（tools/inc加密 生成）
//  kDigongRound 保持 [副本等级-1][难度-1] 的二维下标写法。
// ============================================================================

struct DigongMon { const char* name; int shape; };
struct DigongRound { int count; DigongMon mons[10]; };

// 包一层，使 kDigongRound[lv][diff] 仍然成立
struct DigongRoundRow
{
    DigongRound v[2];
    const DigongRound& operator[](int i) const { return v[i]; }
};

static void FillDigongRound(const GameData::Node& r, DigongMon* mons, int slotN, int* count)
{
    int c = r[0].I();
    if (c < 0) c = 0;
    if (c > slotN) c = slotN;
    const GameData::Node& ms = r[1];
    for (int i = 0; i < slotN; ++i)
    {
        if (i < c && i < ms.Size())
        {
            mons[i].name  = ms[i][0].S();
            mons[i].shape = ms[i][1].I();
        }
        else
        {
            mons[i].name  = "";
            mons[i].shape = 0;
        }
    }
    *count = c;
}

static std::vector<DigongRoundRow> BuildDigongRound()
{
    std::vector<DigongRoundRow> v;
    GameData::Rows t("DigongData", "kDigongRound");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        DigongRoundRow row;
        for (int d = 0; d < 2; ++d)
            FillDigongRound(t[i][d], row.v[d].mons, 10, &row.v[d].count);
        v.push_back(row);
    }
    return v;
}

static std::vector<int> BuildDigongBossShapes()
{
    std::vector<int> v;
    GameData::Rows t("DigongData", "kDigongBossShapes");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
        v.push_back(t[i].I());
    return v;
}

static std::vector<const char*> BuildDigongBossSuffix()
{
    std::vector<const char*> v;
    GameData::Rows t("DigongData", "kDigongBossSuffix");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
        v.push_back(t[i].S());
    return v;
}

static const std::vector<DigongRoundRow>  kDigongRound          = BuildDigongRound();
static const int                          kDigongLevelCount     = (int)kDigongRound.size();
static const std::vector<int>             kDigongBossShapes      = BuildDigongBossShapes();
static const int                          kDigongBossShapeCount  = (int)kDigongBossShapes.size();
static const std::vector<const char*>     kDigongBossSuffix      = BuildDigongBossSuffix();
