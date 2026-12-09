#include <vector>
#include "core/GameData.hpp"   // 运行时数据表（.inc 已改为从 data/tables/*.dat 装配）

// ============================================================================
//  ShopLibrary.cpp -- 商城目录查询 + lua 银两颜色/货币格式化
// ============================================================================

#include "core/ShopLibrary.hpp"

#include "ShopTable.inc"

#include <cstdio>
#include <cstring>

int ShopCategoryCount()
{
    return kShopCategoryCount;
}

const ShopCategoryDef* ShopCategory(int i)
{
    if (i < 0 || i >= kShopCategoryCount) return nullptr;
    return &kShopCategories[i];
}

const char* ShopCategoryName(int i)
{
    const ShopCategoryDef* c = ShopCategory(i);
    return c ? c->name : "";
}

int ShopItemCount(int cat)
{
    const ShopCategoryDef* c = ShopCategory(cat);
    return c ? c->count : 0;
}

const ShopItemDef* ShopItemAt(int cat, int index)
{
    const ShopCategoryDef* c = ShopCategory(cat);
    if (!c || index < 0 || index >= c->count) return nullptr;
    return &c->items[index];
}

const ShopItemDef* ShopItemByName(const char* name)
{
    if (!name) return nullptr;
    for (int i = 0; i < kShopCategoryCount; ++i)
    {
        const ShopCategoryDef& c = kShopCategories[i];
        for (int k = 0; k < c.count; ++k)
            if (std::strcmp(c.items[k].name, name) == 0)
                return &c.items[k];
    }
    return nullptr;
}

const ShopItemDef* ShopItemByIndex(int cat, int index)
{
    const ShopCategoryDef* c = ShopCategory(cat);
    if (!c || index < 0 || index >= c->count) return nullptr;
    return &c->items[index];
}

bool ShopItemInfo(int cat, int index, ShopItemView& out)
{
    const ShopItemDef* d = ShopItemByIndex(cat, index);
    if (!d) return false;
    out.name  = d->name  ? d->name  : "";
    out.price = d->price;
    out.param = d->param;
    out.value = d->value;
    out.hot   = d->hot != 0;
    out.attr  = d->attr  ? d->attr  : "";
    return true;
}

SDL_Color ShopMoneyColor(long long v)
{
    // lua: v = tostring(v)，按 #v 判断
    char buf[32];
    snprintf(buf, sizeof(buf), "%lld", v);
    const int len = (int)strlen(buf);
    if (len < 5)  return SDL_Color{ 240, 230, 190, 255 };   // #W
    if (len < 6)  return SDL_Color{ 0x25, 0xda, 0x77, 255 };
    if (len < 7)  return SDL_Color{ 0xfc, 0x45, 0xdc, 255 };
    if (len < 8)  return SDL_Color{ 0xfb, 0xd8, 0x33, 255 };
    if (len < 9)  return SDL_Color{ 0x04, 0xfd, 0xf4, 255 };
    if (len < 10) return SDL_Color{ 0x0a, 0xfd, 0x04, 255 };
    return SDL_Color{ 0xad, 0x10, 0x10, 255 };
}

std::string ShopFormatMoney(long long v)
{
    char buf[32];
    snprintf(buf, sizeof(buf), "%lld", v);
    std::string s(buf);
    std::string out;
    const int n = (int)s.size();
    for (int i = 0; i < n; ++i)
    {
        if (i > 0 && (n - i) % 3 == 0) out += ',';
        out += s[i];
    }
    return out;
}
