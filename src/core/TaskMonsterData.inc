// ============================================================================
//  TaskMonsterData.inc -- 任务/活动怪数据（运行时装配）
//  原 .inc 静态表已加密为 data/tables/TaskMonsterData.dat（tools/inc加密 生成）
//  5 张表：刷怪规则 / 怪属性模板 / 战斗数量 / 掉落 / 奖励
// ============================================================================

static std::vector<TaskSpawnRule> BuildTaskSpawnRules()
{
    std::vector<TaskSpawnRule> v;
    GameData::Rows t("TaskMonsterData", "kTaskSpawnRules");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        const GameData::Node& r = t[i];
        TaskSpawnRule d;
        d.script = r[0].S();
        d.mapId  = r[1].I();
        d.ttlSec = r[2].I();
        const GameData::Node& sh = r[3];
        for (int k = 0; k < 4; ++k)
            d.shapes[k] = (k < sh.Size()) ? sh[k].I() : 0;
        v.push_back(d);
    }
    return v;
}

static std::vector<TaskUnitTpl> BuildTaskUnits()
{
    std::vector<TaskUnitTpl> v;
    GameData::Rows t("TaskMonsterData", "kTaskUnits");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        const GameData::Node& r = t[i];
        TaskUnitTpl d;
        d.script    = r[0].S();
        d.name      = r[1].S();
        d.shape     = r[2].I();
        d.level     = r[3].I();
        d.direct    = r[4].I();
        d.hp0       = r[5].D();
        d.mp0       = r[6].D();
        d.atk0      = r[7].D();
        d.spd0      = r[8].D();
        d.diff      = r[9].S();
        d.skills    = r[10].S();
        d.cast      = r[11].I();
        d.spell     = r[12].S();
        d.spellProf = r[13].I();
        v.push_back(d);
    }
    return v;
}

static std::vector<TaskBattleGrp> BuildTaskBattles()
{
    std::vector<TaskBattleGrp> v;
    GameData::Rows t("TaskMonsterData", "kTaskBattles");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        const GameData::Node& r = t[i];
        TaskBattleGrp d;
        d.script = r[0].S();
        d.count  = r[1].I();
        v.push_back(d);
    }
    return v;
}

static std::vector<TaskDropItem> BuildTaskDrops()
{
    std::vector<TaskDropItem> v;
    GameData::Rows t("TaskMonsterData", "kTaskDrops");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        const GameData::Node& r = t[i];
        TaskDropItem d;
        d.script = r[0].S();
        d.name   = r[1].S();
        d.qty    = r[2].I();
        d.rate   = r[3].I();
        v.push_back(d);
    }
    return v;
}

static std::vector<TaskRewardCoin> BuildTaskCoins()
{
    std::vector<TaskRewardCoin> v;
    GameData::Rows t("TaskMonsterData", "kTaskCoins");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        const GameData::Node& r = t[i];
        TaskRewardCoin d;
        d.script  = r[0].S();
        d.silver  = r[1].I();
        d.expFlat = r[2].I();
        d.expPerLv = r[3].I();
        v.push_back(d);
    }
    return v;
}

static const std::vector<TaskSpawnRule>  kTaskSpawnRules = BuildTaskSpawnRules();
static const int                         kTaskSpawnRuleCount = (int)kTaskSpawnRules.size();
static const std::vector<TaskUnitTpl>    kTaskUnits = BuildTaskUnits();
static const int                         kTaskUnitCount = (int)kTaskUnits.size();
static const std::vector<TaskBattleGrp>  kTaskBattles = BuildTaskBattles();
static const int                         kTaskBattleCount = (int)kTaskBattles.size();
static const std::vector<TaskDropItem>   kTaskDrops = BuildTaskDrops();
static const int                         kTaskDropCount = (int)kTaskDrops.size();
static const std::vector<TaskRewardCoin> kTaskCoins = BuildTaskCoins();
static const int                         kTaskCoinCount = (int)kTaskCoins.size();
