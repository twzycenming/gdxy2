// ============================================================================
//  RewardPoolData.inc -- tools/gen_reward_pool.py 从 奖励池.lua 生成，勿手改
//  字段：{ 编号, 道具名, 几率, 数量, 参数, 等级限制, 是否广播 }
//  共 25 个池 / 316 条物品
// ============================================================================

struct RewardPoolRowDef
{
    int         pool = 0;
    std::string name;
    double      rate = 0.0;
    int         qty = 1;
    int         param = 0;
    int         levelLimit = 0;
    bool        broadcast = false;
};

static std::vector<RewardPoolRowDef> BuildRewardPoolDefs()
{
    GameData::Rows t("RewardPool", "kRewardPool");
    std::vector<RewardPoolRowDef> v;
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        const GameData::Node& r = t[i];
        RewardPoolRowDef d;
        d.pool       = r[0].I();
        d.name       = r[1].S();
        d.rate       = r[2].D();
        d.qty        = r[3].I();
        d.param      = r[4].I();
        d.levelLimit = r[5].I();
        d.broadcast  = r[6].I() != 0;
        v.push_back(d);
    }
    return v;
}

static const std::vector<RewardPoolRowDef> kRewardPoolDefs = BuildRewardPoolDefs();
