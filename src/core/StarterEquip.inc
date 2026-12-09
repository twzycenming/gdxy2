// ============================================================================
//  StarterEquip.inc -- 新手剧情装备（运行时装配）
//  原 .inc 静态表已加密为 data/tables/StarterEquip.dat（tools/inc加密 生成）
//  字段：原形 / 名称 / 部位 / 是否有属性要求 / 要求键 / 要求值 / 词条数 / 词条[8]
// ============================================================================

static std::vector<StarterPiece> BuildStarterEquips()
{
    std::vector<StarterPiece> v;
    GameData::Rows t("StarterEquip", "kStarterEquips");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        const GameData::Node& r = t[i];
        StarterPiece d;
        d.shape     = r[0].I();
        d.name      = r[1].S();
        d.part      = r[2].I();
        d.needAttr  = r[3].I();
        d.reqKey    = r[4].S();
        d.reqValue  = r[5].I();
        d.attrCount = r[6].I();
        const GameData::Node& a = r[7];
        for (int k = 0; k < 8; ++k)
        {
            if (k < a.Size())
            {
                d.attrs[k].key   = a[k][0].S();
                d.attrs[k].value = a[k][1].I();
            }
            else
            {
                d.attrs[k].key   = "";
                d.attrs[k].value = 0;
            }
        }
        v.push_back(d);
    }
    return v;
}

static const std::vector<StarterPiece> kStarterEquips = BuildStarterEquips();
static const int kStarterEquipCount = (int)kStarterEquips.size();
