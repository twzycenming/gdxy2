// ============================================================================
//  ShopTable.inc -- 商城商品目录（运行时装配）
//  原 .inc 静态表已加密为 data/tables/ShopTable.dat（tools/inc加密 生成）
//  字段口径同服务端：类别/名称/价格/参数/属性/热卖/价值
//  注意：ShopCategoryDef::items 指向函数内 static 容器，容器只分配一次，地址稳定。
// ============================================================================

struct ShopItemDef
{
    const char* name;
    int  price;
    int  param;
    int  value;
    int  hot;
    const char* attr;
};

struct ShopCategoryDef
{
    const char* name;
    const ShopItemDef* items;
    int count;
};

static std::vector<ShopItemDef> BuildShopItems(const char* table)
{
    std::vector<ShopItemDef> v;
    GameData::Rows t("ShopTable", table);
    v.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        const GameData::Node& r = t[i];
        ShopItemDef d;
        d.name  = r[0].S();
        d.price = r[1].I();
        d.param = r[2].I();
        d.value = r[3].I();
        d.hot   = r[4].I();
        d.attr  = r[5].S();
        v.push_back(d);
    }
    return v;
}

static int ParseShopItemsIndex(const char* ref, int fallback)
{
    static const char kPrefix[] = "kShopItems_";
    if (!ref) return fallback;
    for (int p = 0; p < 11; ++p)
        if (ref[p] != kPrefix[p]) return fallback;
    int n = 0;
    for (int p = 11; ref[p]; ++p)
    {
        if (ref[p] < '0' || ref[p] > '9') break;
        n = n * 10 + (ref[p] - '0');
    }
    return n;
}

static std::vector<ShopCategoryDef> BuildShopCategories()
{
    static std::vector<std::vector<ShopItemDef> > store;   // 6 组商品，元素地址稳定
    store.clear();
    store.resize(6);
    for (int i = 0; i < 6; ++i)
    {
        const std::string tn = "kShopItems_" + std::to_string(i);
        store[i] = BuildShopItems(tn.c_str());
    }

    std::vector<ShopCategoryDef> cats;
    GameData::Rows t("ShopTable", "kShopCategories");
    cats.reserve(t.Size());
    for (int i = 0; i < t.Size(); ++i)
    {
        const GameData::Node& r = t[i];
        ShopCategoryDef c;
        c.name = r[0].S();
        int idx = ParseShopItemsIndex(r[1].S(""), i);
        if (idx < 0 || idx >= 6) idx = i;
        if (idx < 0 || idx >= 6) idx = 0;
        c.items = store[idx].data();
        c.count = r[2].I();
        if (c.count <= 0 || c.count > (int)store[idx].size())
            c.count = (int)store[idx].size();
        cats.push_back(c);
    }
    return cats;
}

static const std::vector<ShopCategoryDef> kShopCategories = BuildShopCategories();
static const int kShopCategoryCount = (int)kShopCategories.size();
