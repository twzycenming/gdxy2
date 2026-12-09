#pragma once
// ============================================================================
//  ForgeStore.hpp -- 冯铁匠「普通装备打造」（lua 对象\角色\作坊.lua:1574-1668
//                    + npc\长安\冯记铁铺\冯铁匠.lua 菜单1）
//
//  lua 规则（逐字照抄）：
//    _普通打造材料 = { 乌金, 金刚石, 寒铁, 百炼精铁, 龙之鳞, 千年寒铁,
//                      天外飞石, 盘古精铁, 补天神石 }      —— 下标 = 装备级别 1..9
//    提交：两件物品 = 装备(非配饰、级别<=9、未炼化) + 对应级别矿石
//          费用 = 5000 * 级别
//    打造：扣银子 → 扣装备和矿石各 1 → 生成高一级装备（同名类别/性别；
//          武器按 武器名称表[装备类型][级别+1] 保留同类武器）
//          返回 { 剩余银子, '#Y你获得了#R<名称>' }
//
//  与「作坊」的高级装备打造（WorkshopStore，10~15 级 + 血玲珑）是两套配方，
//  这里只做冯铁匠这套 1~9 级普通装备。
// ============================================================================

#include <string>

class RoleInfo;

namespace ForgeStore
{
    struct Preview
    {
        bool        ok = false;
        long long   silver = 0;      // 所需金额（5000 * 级别）
        int         level = 0;       // 原装备级别
        std::string material;        // 该级别应放的矿石名
        std::string resultName;      // 产物名（下一级）
        std::string error;           // 不合格原因（UTF-8，含 #Y 颜色），空串=合格
    };

    // lua 角色_提交装备打造材料：只看这两件，不扣任何东西
    Preview Inspect(long long roleId, const std::string& equipNid, const std::string& matNid);

    // lua 角色_装备打造：校验 → 扣银子 → 扣装备/矿石 → 生成下一级装备
    //   返回空串=成功（*outName 为产物名，*outSilver 为剩余银子），否则为失败提示
    std::string Execute(RoleInfo& role, long long roleId, const std::string& equipNid,
                        const std::string& matNid, std::string* outName = nullptr,
                        long long* outSilver = nullptr);

    // 读当前银子（直读「角色」表，与作坊同口径）
    long long Silver(const RoleInfo& role);
}
