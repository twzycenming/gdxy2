// ============================================================================
//  QuestChainData.inc -- 任务链（NPC 表 / 战斗NPC / 地图ID / 装备）（运行时装配）
//  原 .inc 静态表已加密为 data/tables/QuestChainData.dat（tools/inc加密 生成）
// ============================================================================

struct ChainNpcRow { int mapId; const char* name; int x, y; };
struct ChainBattleRow { const char* name; int shape; int mateShape; int x, y; };

static std::vector<ChainNpcRow> BuildChainNpcTable()
{
    std::vector<ChainNpcRow> v;
    GameData::Rows t("QuestChainData", "kNpcTable");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        const GameData::Node& r = t[i];
        ChainNpcRow d;
        d.mapId = r[0].I();
        d.name  = r[1].S();
        d.x     = r[2].I();
        d.y     = r[3].I();
        v.push_back(d);
    }
    return v;
}

static std::vector<ChainBattleRow> BuildChainBattleTable()
{
    std::vector<ChainBattleRow> v;
    GameData::Rows t("QuestChainData", "kBattleTable");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        const GameData::Node& r = t[i];
        ChainBattleRow d;
        d.name      = r[0].S();
        d.shape     = r[1].I();
        d.mateShape = r[2].I();
        d.x         = r[3].I();
        d.y         = r[4].I();
        v.push_back(d);
    }
    return v;
}

static std::vector<int> BuildChainMapIds()
{
    std::vector<int> v;
    GameData::Rows t("QuestChainData", "kChainMapIds");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
        v.push_back(t[i].I());
    return v;
}

static std::vector<const char*> BuildChainEquip()
{
    std::vector<const char*> v;
    GameData::Rows t("QuestChainData", "kChainEquip");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
        v.push_back(t[i].S());
    return v;
}

static const std::vector<ChainNpcRow>    kNpcTable        = BuildChainNpcTable();
static const int                         kNpcTableCount   = (int)kNpcTable.size();
static const std::vector<ChainBattleRow> kBattleTable     = BuildChainBattleTable();
static const int                         kBattleTableCount = (int)kBattleTable.size();
static const int                         kBattleMapId      = 1217;   // 蟠桃园后（1198 是蟠桃园）
static const std::vector<int>            kChainMapIds      = BuildChainMapIds();
static const int                         kChainMapCount    = (int)kChainMapIds.size();
static const std::vector<const char*>    kChainEquip       = BuildChainEquip();
static const int                         kChainEquipCount  = (int)kChainEquip.size();
