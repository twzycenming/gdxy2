#pragma once
// ============================================================================
//  ShopLibrary.hpp -- 商城商品目录查询（数据直出 2-服务端/scripts/shop/商城.lua）
//
//  服务端 rpc 口径：
//    角色_打开商城       → 返回 (各分类 名字, 仙玉)
//    角色_商城商品列表(i)→ 返回该分类的物品数组（每项 名称/价格/参数/属性/热卖/价值）
// ============================================================================

#include <SDL2/SDL.h>
#include <string>

struct ShopItemDef;      // 见 src/core/ShopTable.inc
struct ShopCategoryDef;

// 对外只暴露这个扁平视图，避免把 .inc 的结构定义散到各编译单元（会重复符号）
struct ShopItemView
{
    const char* name = "";
    int         price = 0;
    int         param = 0;      // lua 的 参数（如银票=10000000）
    int         value = 0;      // lua 的 价值（如落魂砂=125）
    bool        hot   = false;
    const char* attr  = "";     // lua 的 属性（#Y...）
};

bool                     ShopItemInfo(int cat, int index, ShopItemView& out);
const ShopItemDef*       ShopItemByIndex(int cat, int index);   // 内部用（字段直接读 .inc 结构）

int                      ShopCategoryCount();
const ShopCategoryDef*   ShopCategory(int i);
const char*              ShopCategoryName(int i);
int                      ShopItemCount(int cat);
const ShopItemDef*       ShopItemAt(int cat, int index);
const ShopItemDef*       ShopItemByName(const char* name);

// lua 界面\资源.lua:70 银两颜色(v)：按数字位数给颜色（4 位以下白、逐级变亮色）
SDL_Color                ShopMoneyColor(long long v);

// lua GGE.函数.格式化货币：1234 → 1,234
std::string              ShopFormatMoney(long long v);
