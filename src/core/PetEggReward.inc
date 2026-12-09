// ============================================================================
//  PetEggReward.inc -- 运行时装配 data/tables/PetEggReward.dat
//  字段： { 道具名, 是否模型(1=生成召唤/0=生成物品), 几率, 限制数量(0=无限), 等级限制(0=无) }
// ============================================================================

struct PetEggRow
{
    std::string name;
    bool        model = false;
    double      rate  = 0.0;
    int         limit = 0;
    int         levelLimit = 0;
};

static std::vector<PetEggRow> BuildPetEggRewardRows()
{
    std::vector<PetEggRow> v;
    GameData::Rows t("PetEggReward", "kPetEggReward");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        const GameData::Node& r = t[i];
        PetEggRow d;
        d.name       = r[0].S();
        d.model      = r[1].I() != 0;
        d.rate       = r[2].D();
        d.limit      = r[3].I();
        d.levelLimit = r[4].I();
        v.push_back(d);
    }
    return v;
}

static const std::vector<PetEggRow> kPetEggRewardRows = BuildPetEggRewardRows();
static const int                    kPetEggRewardCount = (int)kPetEggRewardRows.size();
