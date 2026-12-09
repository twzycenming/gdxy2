// SkillStore.hpp
//  英雄技能存档：对齐 lua 服务端 对象\角色\技能.lua + 数据库\存档属性_技能.lua
//   - 角色:添加技能(name, 熟练度) → 「技能」表 insert 一行（nid 主键，rid=角色id）
//   - 表列： nid / rid / 名称 / 熟练度 / 数据（数据 = cmsgpack 包）
//   - 战斗技能按「名称」映射到 SkillData 的 143 个技能表（FindSkillByName）
#pragma once

#include <string>
#include <vector>

namespace SkillStore
{
struct Skill
{
    std::string nid;
    long long   rid = 0;
    std::string name;
    long long   prof = 1;      // 熟练度（lua 存档属性_技能 默认 1）
};

// lua 角色:添加技能：同名已存在 → 返回 false（不重复插入）
//   added：true=本次插入了新行；false=已有同名技能
bool Add(long long roleId, const std::string& name, long long prof,
         std::string* err = nullptr, bool* added = nullptr);

bool Has(long long roleId, const std::string& name);
bool LoadAll(long long roleId, std::vector<Skill>& out);
int  Count(long long roleId);

// 给战斗用：把已学技能名映射成 SkillData 的 id（只保留已移植的伤害/状态技能）
//   profs 与 ids 一一对应，保留 lua 每个技能独立熟练度；prof 仅留作旧调试接口的平均值。
int LoadBattle(long long roleId, std::vector<int>& ids, double* prof,
               std::vector<double>* profs);

// lua 对象\法术\技能.lua:73 _熟练度上限 = {10000,15000,20000,25000}，索引 转生+1
long long ProfCap(int turn);

// lua 战斗技能:法术施放 → self:添加熟练度(1)；超过上限夹到上限。
//   按 rid + 名称 找行，更新「熟练度」列。返回更新后的熟练度；失败返回 -1。
long long AddProficiency(long long roleId, const std::string& name,
                         long long delta, long long cap);

// lua 对象\法术\技能.lua:59 技能:转换(name) —— 转生换门派时把旧门派技能改名成新门派同名阶位技能
//   （只改 名称 列；数据 blob 是空表，与 lua 一致）
bool Rename(long long roleId, const std::string& oldName, const std::string& newName,
            std::string* err = nullptr);
} // namespace SkillStore
