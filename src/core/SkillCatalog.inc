// ============================================================================
//  SkillCatalog.inc -- 技能目录（运行时装配）
//  原 .inc 静态表已加密为 data/tables/SkillCatalog.dat（tools/inc加密 生成）
// ============================================================================

static std::vector<SkillCatalog::Rec> BuildSkillCatalog()
{
    std::vector<SkillCatalog::Rec> v;
    GameData::Rows t("SkillCatalog", "kSkillCatalog");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        const GameData::Node& r = t[i];
        SkillCatalog::Rec d;
        d.name   = r[0].S();
        d.school = r[1].S();
        d.master = r[2].S();
        d.family = r[3].S();
        d.area   = r[4].I();
        d.pos    = r[5].I();
        d.icon   = r[6].I();
        d.obj    = r[7].I();
        d.type   = r[8].I();
        d.desc   = r[9].S();
        v.push_back(d);
    }
    return v;
}

static const std::vector<SkillCatalog::Rec> kSkillCatalog = BuildSkillCatalog();
static const int kSkillCatalogCount = (int)kSkillCatalog.size();
