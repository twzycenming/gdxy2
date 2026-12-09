#pragma once
// ============================================================================
//  NpcShop -- NPC 商店（lua 界面\窗口\npc\购买.lua + 2-服务端\scripts\shop\*.lua）
//
//  lua 口径：
//    NPC 脚本菜单里 玩家:购买窗口('scripts/shop/渔村药店.lua')
//      → 服务端打开购买窗口，把商店脚本 商店:取商品() 的 list 发给客户端
//      → 客户端 界面\窗口\npc\购买.lua 网格显示；点商品选中，再点同一件数量+1
//      → 购买按钮：return 商品下标, 数量
//      → 服务端 商店:购买(玩家, i, n)：银子够 → 生成物品 → 添加物品_无提示 → 扣除银子
//                                     银子不够 → '#Y你的银两不足，不能购买！'
//                                     背包满   → '#Y空间不足'
//
//  单机版：商品表由 tools/gen_npc_shop.py 静态化（NpcShopTable.inc），
//          购买逻辑在本模块按 lua 顺序重写（查银两 → 入库 → 扣银子）。
// ============================================================================

#include <string>
#include <vector>

struct NpcShopItemRecord
{
    const char* shop;        // scripts/shop/xxx.lua
    const char* category;    // 类别：药品 / 道具 …
    const char* name;        // 物品名称（与 物品 表 名称 列同口径，Inventory::AddNamed 直接用）
    int         price;       // 价格（银两/师贡/积分，见 currency）
    int         currency;    // 0 银子 / 1 师贡 / 2 积分 / 3 仙玉
    const char* currencyKey; // currency==2 时的积分名（除妖奖章 / 功绩 / 水陆积分）
    int         childEquip;  // 1 = 孩子装备（lua list 里的 孩子装备 = true）
    int         part;        // 孩子装备部位 1..4（lua list 的 部位 字段）
    const char* attr;        // lua list 的 属性 原文（可含 #Y/#r），悬停提示用；没有则 ""
};

namespace NpcShop
{
    // 某商店的商品条数；shop 不存在返回 0
    int  Count(const std::string& shop);
    // 第 index 件（0 基）；越界返回 nullptr
    const NpcShopItemRecord* At(const std::string& shop, int index);

    // 货架内丹（长安饰品店 17 颗「召唤兽内丹」）对应的技能名，非该类商品返回 nullptr。
    // lua scripts/shop/长安饰品店.lua list 第 8..24 条各写死一个 技能。
    const char* ShelfNeidanSkill(const std::string& shop, int index);
    // 当前角色银两（读「角色」表 银子 列）
    long long SilverOf(long long roleId);

    // 购买：lua 商店:购买(玩家, i, n) 的口径
    //   roleId 仓位同步走 Inventory（会写「物品」表）
    //   msg 回填聊天栏/提示文本（成功也回填 lua 那句「你购买了…」）
    //   返回 false 时 msg 是错误提示
    bool Buy(long long roleId, const std::string& shop, int index, int qty,
             std::string* msg, long long* silverLeft);
}
