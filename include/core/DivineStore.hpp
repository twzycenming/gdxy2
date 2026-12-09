#pragma once
// ============================================================================
//  DivineStore.hpp -- 何大雷（神兵）/ 崔无眠（仙器）8 个分支的数据层
//
//  lua 服务端：对象\角色\作坊.lua
//    仙器 1283-1569：灌输灵气 / 仙器升级 / 仙器炼化 / 仙器重铸
//    神兵 2052-2461：神兵升级 / 神兵强化 / 神兵炼化 / 神兵精炼
//
//  数据：src/core/DivineTable.inc（tools/gen_divine_tables.py 从 lua 数据库直出）
//    仙器库 / 仙器炼化属性库 / 神兵炼化属性库 / 装备生成.lua 索引 / 装备信息库
//    装备库 神兵/仙器 元数据
//  神兵词条：复用 ItemLibrary 的 EquipByName（EquipTable.dat 来自 神兵库.lua）。
// ============================================================================

#include <string>
#include <vector>

#include "LuaValue.hpp"

struct RoleInfo;

namespace DivineStore
{
    enum class Mode
    {
        DIVINE_UPGRADE = 0,   // 何大雷 1 升级神兵
        DIVINE_REFINE,        // 何大雷 2 精炼神兵（服务端 神兵强化）
        DIVINE_TEMPER,        // 何大雷 3 我要炼化神兵（服务端 神兵精炼）
        DIVINE_SMELT,         // 何大雷 4 打造神兵石（服务端 神兵炼化）
        IMMORTAL_QI,          // 崔无眠 1 灌输灵气
        IMMORTAL_UPGRADE,     // 崔无眠 2 升级仙器
        IMMORTAL_SMELT,       // 崔无眠 3 一阶仙器炼化
        IMMORTAL_RECAST       // 崔无眠 4 悔梦石重铸
    };

    struct AttrPair
    {
        std::string name;
        double      value = 0;
    };

    struct Preview
    {
        bool        ok = false;
        long long   silver = 0;
        std::string error;
    };

    struct Outcome
    {
        std::string error;                  // 非空 = 失败提示
        std::string text;                   // 成功提示（带 lua 颜色码）
        std::string resultName;             // 产物 原形/名称，给提示用
        long long   silver = 0;             // 扣除后的银子

        // 保留/替换属性比较（神兵精炼、仙器炼化 勾选保留且旧属性存在）
        bool        compare = false;
        std::string targetNid;
        std::string compareField;           // 炼化属性 / 精炼属性
        std::vector<AttrPair> oldAttrs;
        std::vector<AttrPair> newAttrs;
    };

    // 物品数据判定（生成装备里带 神兵/仙器；旧存档缺标记时按 装备库 名称兜底）
    bool IsDivine(const LuaValue& data);
    bool IsImmortal(const LuaValue& data);
    int  DivineLevel(const LuaValue& data);
    int  ImmortalStage(const LuaValue& data);
    std::string CategoryOf(const LuaValue& data);
    std::string OriginName(const LuaValue& data);

    // 提交材料校验（对应 lua 角色_提交xx材料，不扣任何东西）
    Preview Inspect(RoleInfo& role, Mode mode, const std::string& nid1,
                    const std::string& nid2, bool retain);

    // 执行（扣银、扣材料、随机、写回/产物入库）
    Outcome Execute(RoleInfo& role, Mode mode, const std::string& nid1,
                    const std::string& nid2, bool retain);

    // 比较窗口：替换新属性 / 保留旧属性
    bool ApplyPendingReplace(RoleInfo& role);
    void DiscardPending();
    bool HasPending();

    // 生成整件（神兵升级失败不需要；仙器升级/重铸用；礼盒/选装也可复用）
    //   seq <= 0 表示随机词条序号；返回数据里带 名称/原名/等级/阶数/基本属性…
    LuaValue GenerateDivine(const std::string& name, int level, int seq = 0);
    LuaValue GenerateImmortal(const std::string& name, int stage, int seq = 0);

    std::string AttrText(const std::vector<AttrPair>& attrs);
}
