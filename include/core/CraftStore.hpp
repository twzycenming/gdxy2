#pragma once
// ============================================================================
//  CraftStore.hpp -- 铁匠铺/宝石/炼妖 系列合成（lua 对象\角色\作坊.lua）
//
//  覆盖三个两格配方：
//    · 宝石合成  角色_提交宝石合成材料 / 角色_宝石合成（1799-1887）
//    · 炼妖合成  角色_提交炼妖合成材料 / 角色_炼妖合成（1887-2052）
//    · 宝石镶嵌  角色_提交宝石镶嵌材料 / 角色_宝石镶嵌（1668-1788）
//
//  与 ForgeStore 共用 Preview 结构，界面复用 ForgeWindow。
// ============================================================================

#include <string>

#include "core/ForgeStore.hpp"

struct RoleInfo;

namespace CraftStore
{

enum class Kind
{
    GEM_SYNTH = 0,     // 石点金：我要合成宝石
    DEMON_SYNTH,       // 石冶金：我要合成炼妖石
    GEM_INLAY          // 冯铁匠：我要镶嵌装备
};

// 与 lua 提交材料接口一致：两件都合法才返回 ok + 费用
ForgeStore::Preview Inspect(Kind kind, long long roleId,
                            const std::string& nidA, const std::string& nidB);

// 执行；成功返回空串，outName 给「我帮你炼出了…」/「你获得了…」用
//   outSilver = 扣费后的银子（界面直接重读）
std::string Execute(Kind kind, RoleInfo& role, long long roleId,
                    const std::string& nidA, const std::string& nidB,
                    std::string* outName, long long* outSilver);

long long Silver(const RoleInfo& role);

} // namespace CraftStore
