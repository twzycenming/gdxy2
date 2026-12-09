// ============================================================================
//  NpcShopTable.inc -- NPC 商店商品表（运行时装配）
//  原 .inc 静态表已加密为 data/tables/NpcShopTable.dat（tools/inc加密 生成）
//  字段： { shop 脚本路径, 类别, 名称, 价格, 货币, 积分名, 孩子装备, 部位, 属性 }
// ============================================================================

static std::vector<NpcShopItemRecord> BuildNpcShopItemRows()
{
    std::vector<NpcShopItemRecord> v;
    GameData::Rows t("NpcShopTable", "kNpcShopItemRows");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        const GameData::Node& r = t[i];
        NpcShopItemRecord d;
        d.shop        = r[0].S();
        d.category    = r[1].S();
        d.name        = r[2].S();
        d.price       = r[3].I();
        d.currency    = r[4].I();
        d.currencyKey = r[5].S();
        d.childEquip  = r[6].I();
        d.part        = r[7].I();
        d.attr        = r[8].S();
        v.push_back(d);
    }
    return v;
}

static const std::vector<NpcShopItemRecord> kNpcShopItemRows = BuildNpcShopItemRows();
static const int kNpcShopItemRowCount = (int)kNpcShopItemRows.size();
