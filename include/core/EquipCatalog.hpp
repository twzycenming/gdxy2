#pragma once
// ============================================================================
//  EquipCatalog.hpp -- 装备库（lua 2-服务端\lua\数据库\装备库.lua）+ 新手整套装备
//
//  lua:
//    装备库[名称] = { 名称, 级别, 是否装备, 类别=2, 装备类别, 性别, 部位, 角色, 最大耐久 }
//    新手剧情.lua 的 _新手装备[原形] = 5 件（部位 5/2/6/10/4 各一件）
//      发放时 生成装备{名称} 后覆盖：等级需求={0,30}、属性要求={"力量",10}（若原表有）、
//      基本属性 = 该件的 属性 表
//
//  本文件的数据由 tools/gen_equip_catalog.py 从 lua 源生成（src/core/*.inc）。
// ============================================================================

#include <string>

#include "LuaValue.hpp"

struct EquipInfo
{
    const char* name;        // UTF-8
    const char* category;    // 帽子/衣服/鞋子/武器/项链…
    int         part;        // 1 披风 2 帽子 3 面具 4 项链 5 武器 6 衣服 7/8 戒指 9 挂件 10 鞋子 11 腰带 12 护身符
    int         level;       // 装备库 级别
    int         sex;         // 0 不限 1 男 2 女
    int         durability;  // 最大耐久
};

struct StarterAttr
{
    const char* key;
    int         value;
};

struct StarterPiece
{
    int         shape;       // 原形
    const char* name;        // UTF-8
    int         part;        // 真实部位（取 装备库，不是 _新手装备 里那个 lua 笔误值）
    int         needAttr;    // 1 = lua 有 属性要求={"力量",10}
    const char* reqKey;
    int         reqValue;
    int         attrCount;
    StarterAttr attrs[8];
};

namespace EquipCatalog
{
    // 名称 → 装备库条目；不是装备返回 nullptr
    const EquipInfo* ByName(const char* name);
    inline const EquipInfo* ByName(const std::string& n) { return ByName(n.c_str()); }

    // 按 装备类别/级别/性别 查一件装备（作坊打造用；lua 用名称表按 级别+1 取）
    const EquipInfo* Find(const char* category, int level, int sex);

    // 某个原形的新手 5 件套；shape 无表返回 nullptr / count=0
    const StarterPiece* StarterSet(int shape, int* count);

    // 把一件新手装备做成 lua 口径的 物品:取数据() 表（写进「物品」表 数据 列）
    //   名称/类别/是否装备/装备类别/部位/级别/性别/最大耐久/耐久/
    //   等级需求={0,30}/属性要求={"力量",10}/基本属性={{键,值}...}/是否有效=true
    LuaValue BuildStarterData(const StarterPiece& p);

    // 通用装备数据（给以后商店/战斗掉落用）：只填 名称 + 装备库字段，耐久满
    LuaValue BuildData(const EquipInfo& info);
}
