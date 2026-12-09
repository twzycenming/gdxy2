#pragma once
// ============================================================================
//  EquipAction.hpp -- 装备「穿上 / 脱下」+ 建号送整套（lua 口径）
//
//  lua 客户端：界面\窗口\道具\道具.lua
//      装备网格:右键弹起(x,y,i) → __rpc:角色_脱下装备(i)（失败提示 '#R没有多余的空位。'）
//      道具网格:右键弹起        → __rpc:角色_物品使用(i)，返回 3 表示"到装备"（穿上）
//  lua 服务端：lua\对象\角色\物品.lua
//      角色:角色_物品使用(i)  → item.是否装备 → item:检查要求(self) → item:穿上(self)
//                                 换下的旧装备回到 物品[i] → 刷新装备属性/刷新属性
//      角色:角色_脱下装备(i)  → self.物品[空位] = self.装备[i] → 脱下 → 清空部位
//  lua 装备对象：lua\对象\物品\装备.lua 检查要求/穿上/脱下
//      · 等级需求 {等级, 转生}；属性要求 {键, 值}；性别；角色
//      · 穿上 把 基本属性 逐条累加（本工程把可显示的几项直接加到角色属性上）
// ============================================================================

#include <string>

struct RoleInfo;
struct DbItem;

// lua 角色_物品使用 的返回码：3 = 到装备（穿上成功）
struct EquipResult
{
    int         code = 0;      // 3=穿上成功；0=失败（msg 为提示文本）
    int         part = 0;      // 成功时的部位
    std::string msg;           // 失败提示（已去掉 #R 色码）
    int         attrChanged = 0;// 实际影响到的角色属性条数（便于日志核对）
};

namespace EquipAction
{
    // 右键背包格子里的装备：检查要求 → 穿上（原部位装备换回这一格）
    //   返回 3 成功；失败时 msg 是 lua 的提示文本
    EquipResult EquipFromBag(RoleInfo& role, const DbItem& bagItem);

    // 右键装备位：脱下到第一个空背包格；没有空位返回 false + "没有多余的空位。"
    bool UnequipToBag(RoleInfo& role, int part, std::string* err = nullptr);

    // 建号送 lua「新手剧情」的整套装备：按原形把 5 件写进「物品」表（部位|256 直接穿着）
    //   返回成功件数；err 为失败原因（空=全成功）
    int GrantStarterSet(RoleInfo& role, int shape, std::string* err = nullptr);

    // 建号送战斗用药（气血药 / 魔法药）：
    //   走的是"商城购买道具"同一条入库路径 —— ItemStore::AddNamed，
    //   也就是 lua 服务端 角色_商城购买 / 物品_添加 的叠加入库口径：
    //     同类可叠的先并进已有的那一行（到叠加上限），剩下的按 6x4 背包找空位开新行。
    //   返回实际发放成功的种类数；err 为第一条失败原因（空=全成功）
    int GrantStarterItems(RoleInfo& role, std::string* err = nullptr);

    // 把某件装备的 基本属性 加到角色属性上（sign=+1 穿上 / -1 脱下）
    int ApplyAttrDelta(RoleInfo& role, const DbItem& equip, int sign);

    // lua 角色:刷新装备属性 —— 清空后按「当前身上所有装备」重建 数据 blob 的两张表：
    //   装备属性（_非抗性：四维/附加攻击/基础攻击/附加气血/附加魔法/附加速度/速度/增加率）
    //   装备抗性（其余键：抗混乱/物理吸收/命中率/防御…）
    // 抗性窗、后续 刷新属性 都从这两张表取数，避免逐件加减漂移。
    void RebuildEquipBonus(RoleInfo& role);
}
