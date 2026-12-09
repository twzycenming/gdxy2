#pragma once
// ============================================================================
//  PawnStore.hpp -- 当铺/仓库（lua 对象\角色\仓库.lua + 接口.lua 增加当铺）
//
//  位置编码沿用工程口径：仓库 = 全局格号 | 512，全局格号 1..72（3 页 + 初始页）。
//  当铺栏 = 角色 数据.blob 的「当铺栏」，0..3；页数 = 当铺栏 + 1。
// ============================================================================

#include <string>
#include <vector>

#include "core/ItemStore.hpp"

struct RoleInfo;

namespace PawnStore
{
    int Bar(const RoleInfo& role);                       // 当铺栏 0..3
    int Pages(const RoleInfo& role);                     // 页数 = 当铺栏 + 1
    int PageCount(const RoleInfo& role);                 // 同上（PawnWindow 用）
    bool LoadPage(long long rid, int page, std::vector<DbItem>& out);
    bool Deposit(long long rid, const std::string& nid, int page);   // 背包 → 当铺当前页
    bool Withdraw(long long rid, const std::string& nid);            // 当铺 → 背包第一个空位
    bool SortPage(long long rid, int page);                          // 按物品 id 升序重排
    // 增加当铺栏：银子 100W，最多 3 页；返回空串=成功，否则提示文案
    std::string Increase(RoleInfo& role, std::string* toast = nullptr);
}

