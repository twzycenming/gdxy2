// ============================================================================
//  ItemTable.inc -- 物品库（运行时装配）
//  原 .inc 静态表已加密为 data/tables/ItemTable.dat（tools/inc加密 生成）
//  字段：id / 名称 / 描述 / 叠加上限
// ============================================================================

static std::vector<ItemDef> BuildItemTable()
{
    std::vector<ItemDef> v;
    GameData::Rows t("ItemTable", "kItemTable");
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        const GameData::Node& r = t[i];
        ItemDef d;
        d.id    = r[0].I();
        d.name  = r[1].S();
        d.desc  = r[2].S();
        d.stack = r[3].I();
        v.push_back(d);
    }
    return v;
}

static const std::vector<ItemDef> kItemTable = BuildItemTable();
static const int kItemTableCount = (int)kItemTable.size();
