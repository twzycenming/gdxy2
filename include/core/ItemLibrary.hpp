#pragma once
// ============================================================================
//  ItemLibrary.hpp -- lua 数据表移植（物品库 / 神兵库）
//
//  · 数据由 gen_itemlib.py 从 lua 原表直出：
//      D:\GGELUA2\projects\dahua\xy2\lua\数据\物品库.lua -> src\core\ItemTable.inc
//      D:\GGELUA2\projects\dahua\xy2\lua\数据\神兵库.lua -> src\core\EquipTable.inc
//  · 图标与 lua 同源：item/item120/<物品编号>.tga（120x120，TGA 32 位）
// ============================================================================

#include <string>

struct ItemDef
{
    int         id;
    const char* name;
    const char* desc;       // lua 的描述，含 #r/#Y 等颜色控制符，原样保留
    int         stack;      // 叠加上限（lua 的 叠加 字段，缺省 1）
};

struct EquipAttr
{
    const char* type;       // 如 "狂暴几率"/"基础攻击"
    int         value;
};

struct EquipVariant
{
    const char* race;       // 种族："人"/"魔"/"仙"/"鬼"
    const char* roles;      // 适用角色，lua 里用 '|' 分隔
    const char* reqKey;     // 属性要求键（力量/体质/敏捷/灵性）
    int         reqValue;   // 属性要求值
    int         attrCount;  // 实际词条数（<= 6）
    EquipAttr   attrs[6];
};

struct EquipDef
{
    const char*        name;       // 神兵名，如 "缚龙索"
    const EquipVariant* variants;
    int                variantCount;
};

// ---- 物品库 ----
int             ItemCount();
const ItemDef*  ItemById(int id);
const ItemDef*  ItemByName(const char* name);

// 图标相对 data 目录的路径，lua 口径：item/item120/<id>.tga
std::string     ItemIconRelPath(int id);

// ---- 神兵库（装备）----
int             EquipCount();
const EquipDef* EquipByName(const char* name);
