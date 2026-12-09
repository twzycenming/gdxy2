#pragma once
// ============================================================================
//  RoleResist.hpp -- 人物抗性（照 lua 服务端 对象\角色\算法.lua 的刷新属性链路）
//
//  lua 的 抗性 是**每次刷新属性时从空表重算**的（刷新属性() 第一行
//      self.抗性 = MYF.容错表 {}
//  然后 装备抗性计算 → 帮派抗性计算 → 天生抗性计算 → … → 抗性上限计算）。
//  所以本工程也不把抗性写进存档 blob，而是"按 种族 + 等级 现算"：
//      · 天生抗性（升级的主要来源，162 级封顶）
//      · 抗性上限（人 140/140/140/140/100，鬼 120/120/120/140/110，魔仙 110）
//  打开抗性窗口时重算一次，等级变了再开就是新数值。
// ============================================================================

#include <map>
#include <string>
#include <vector>

#include "DatabaseInit.hpp"

struct ResistRow
{
    std::string name;    // 抗性名（lua 数据\抗性库.lua 的键）
    std::string value;   // 显示文本（整数项 floor，其余 "%.2f"）
};

// 种族 1/2/3/4 = 人/魔/仙/鬼，等级越界（>162）按 162 算；结果写进 out（键为 UTF-8 抗性名）
void RoleComputeResist(int raceId, long long level, std::map<std::string, double>& out);

// 便捷入口：直接从 RoleInfo 取 种族/等级
void RoleComputeResist(const RoleInfo& role, std::map<std::string, double>& out);

// 按 lua 抗性库的分组（法术抗性/物理属性/五行属性/法术增强/其他）拆成窗口行，
// 只保留非 0 项，每行最多放两组"名称/数值"（与 lua 添加抗性 的两列布局一致）。
std::vector<std::vector<ResistRow>> RoleResistGroupRows(const std::map<std::string, double>& vals);

// 调试日志：把非 0 的抗性按组打一行，方便和 lua 端逐项核对
void RoleLogResist(const char* tag, int raceId, long long level,
                   const std::map<std::string, double>& vals);
