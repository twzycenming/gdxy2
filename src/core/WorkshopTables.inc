// ============================================================================
//  WorkshopTables.inc -- 作坊炼化 / 炼器属性库（运行时装配）
//  原 .inc 静态表已加密为 data/tables/WorkshopTables.dat（tools/inc加密 生成）
// ============================================================================

static std::vector<WAttrDef> BuildWAttrDefs(const char* table)
{
    std::vector<WAttrDef> v;
    GameData::Rows t("WorkshopTables", table);
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        const GameData::Node& r = t[i];
        WAttrDef d;
        d.name = r[0].S();
        d.lo   = r[1].D();
        d.hi   = r[2].D();
        v.push_back(d);
    }
    return v;
}

static const std::vector<WAttrDef> kRefineWeapon   = BuildWAttrDefs("kRefineWeapon");
static const std::vector<WAttrDef> kRefineNecklace = BuildWAttrDefs("kRefineNecklace");
static const std::vector<WAttrDef> kRefineHat      = BuildWAttrDefs("kRefineHat");
static const std::vector<WAttrDef> kRefineCloth    = BuildWAttrDefs("kRefineCloth");
static const std::vector<WAttrDef> kRefineShoes    = BuildWAttrDefs("kRefineShoes");
static const std::vector<WAttrDef> kEnchantAttrs   = BuildWAttrDefs("kEnchantAttrs");
