// ============================================================================
//  NewbieSkillTable.inc -- 新手剧情第 3 步「学习师门技能」的 15 个技能（运行时装配）
//  原 .inc 静态表已加密为 data/tables/NewbieSkillTable.dat（tools/inc加密 生成）
//    key = 种族*1000 + 性别（1 人 / 2 魔 / 3 仙 / 4 鬼；性别 1 男 / 2 女）
// ============================================================================

static std::vector<int> BuildNewbieSkillKeys()
{
    std::vector<int> v;
    GameData::Rows t("NewbieSkillTable", "kNewbieSkillKeys");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
        v.push_back(t[i].I());
    return v;
}

static std::vector<std::vector<const char*> > BuildNewbieSkillSets()
{
    std::vector<std::vector<const char*> > v;
    GameData::Rows t("NewbieSkillTable", "kNewbieSkillSets");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        const GameData::Node& r = t[i];
        std::vector<const char*> row;
        row.reserve(r.Size());
        for (int k = 0; k < r.Size(); ++k)
            row.push_back(r[k].S());
        v.push_back(row);
    }
    return v;
}

static const std::vector<int>                  kNewbieSkillKeys = BuildNewbieSkillKeys();
static const std::vector<std::vector<const char*> > kNewbieSkillSets = BuildNewbieSkillSets();
static const int kNewbieSkillSetCount = (int)kNewbieSkillKeys.size();

static const char* const* NewbieSkillSetOf(int key)
{
    for (int i = 0; i < kNewbieSkillSetCount; ++i)
        if (kNewbieSkillKeys[i] == key) return kNewbieSkillSets[i].data();
    return 0;
}

// 带长度的版本：NewbieSkillSetOf 返回的数组没有 nullptr 终止符（表长固定 15），
//   需要按长度遍历的地方（例如按种族挑战斗技能）用这个。
static const std::vector<const char*>* NewbieSkillSetVecOf(int key)
{
    for (int i = 0; i < kNewbieSkillSetCount; ++i)
        if (kNewbieSkillKeys[i] == key) return &kNewbieSkillSets[i];
    return 0;
}
