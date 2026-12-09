// ============================================================================
//  EquipCatalog.inc -- 装备库（名称/类别/部位/级别/性别/耐久）（运行时装配）
//  原 .inc 静态表已加密为 data/tables/EquipCatalog.dat（tools/inc加密 生成）
// ============================================================================

static std::vector<EquipInfo> BuildEquipInfos()
{
    std::vector<EquipInfo> v;
    GameData::Rows t("EquipCatalog", "kEquipInfos");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        const GameData::Node& r = t[i];
        EquipInfo d;
        d.name       = r[0].S();
        d.category   = r[1].S();
        d.part       = r[2].I();
        d.level      = r[3].I();
        d.sex        = r[4].I();
        d.durability = r[5].I();
        v.push_back(d);
    }
    return v;
}

static const std::vector<EquipInfo> kEquipInfos = BuildEquipInfos();
static const int kEquipInfoCount = (int)kEquipInfos.size();
