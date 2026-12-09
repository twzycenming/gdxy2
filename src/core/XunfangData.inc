// ============================================================================
//  XunfangData.inc -- 寻芳任务 12 环怪物（运行时装配）
//  原 .inc 静态表已加密为 data/tables/XunfangData.dat（tools/inc加密 生成）
// ============================================================================

struct XunfangMon { const char* name; int shape; };
struct XunfangRing { int count; XunfangMon mons[12]; };

static std::vector<XunfangRing> BuildXunfangRing()
{
    std::vector<XunfangRing> v;
    GameData::Rows t("XunfangData", "kXunfangRing");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        const GameData::Node& r = t[i];
        XunfangRing g;
        int c = r[0].I();
        if (c < 0) c = 0;
        if (c > 12) c = 12;
        const GameData::Node& ms = r[1];
        for (int k = 0; k < 12; ++k)
        {
            if (k < c && k < ms.Size())
            {
                g.mons[k].name  = ms[k][0].S();
                g.mons[k].shape = ms[k][1].I();
            }
            else
            {
                g.mons[k].name  = "";
                g.mons[k].shape = 0;
            }
        }
        g.count = c;
        v.push_back(g);
    }
    return v;
}

static const std::vector<XunfangRing> kXunfangRing = BuildXunfangRing();
static const int kXunfangRingCount = (int)kXunfangRing.size();

static const int kXunfangMapId    = 1291;      // 寻芳幻境
static const int kXunfangNpcX     = 65;
static const int kXunfangNpcY     = 65;
static const int kXunfangNpcShape = 3061;      // 封印的花神
