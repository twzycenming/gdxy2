#pragma once
// ============================================================================
//  TaskReward.h  --  任务怪战斗胜利后的结算（lua 任务:完成 / 任务:掉落包）
//
//  lua 打海盗.lua:83  任务:完成(玩家)     —— 删除任务 + 掉落包 + 地图:删除NPC
//  lua 打海盗.lua:124 任务:掉落包(玩家)   —— 银子 120 / 经验 玩家.等级*723 /
//                                           _掉落 里 70% 金针 / 70% 八角莲叶（命中一个就 break）
//
//  本工程落地面：
//    物品 → Inventory::AddNamed（真实入库，同 lua 生成物品 + 添加物品）
//    银子 → 角色表「银子」列 += N（同 lua 添加银子；背包窗口读的就是这一列）
//    经验 → 本工程英雄是 4 套模拟属性、还没有等级/经验系统，只回报数值供聊天栏提示
//    任务 → QuestStore::DeleteQuest（同 lua 任务:删除()），任务名 = 脚本去掉目录与 .lua
// ============================================================================

#include <string>
#include <vector>

struct RoleInfo;

namespace TaskReward
{
struct Result
{
    int         silver = 0;             // 发放的银子
    int         expGain = 0;            // 计算出的经验（未落库）
    std::vector<std::string> items;     // "金针×1"
    std::string questName;              // 完成的任务名（空 = 玩家本来没这任务）
    bool        questDone = false;
    int         huoli = 0;              // 日常活动的活力（本工程暂无活力系统，仅提示）
    std::string note;                   // 附加提示（等级区间外等）
    bool        noRoleExp = false;      // 等级区间外：expGain 只发给参战召唤兽，人物不发
};

// 结算一次任务怪战斗胜利。scriptPath = "scripts/task/打海盗.lua"
//   role / isCaptain 给六个日常打怪活动用（读本轮次数、算队长符）；
//   传 nullptr 就退回原来的「脚本静态银两/经验」口径。
bool Settle(long long roleId, const std::string& scriptPath, int playerLevel, Result* out,
            const RoleInfo* role = nullptr, bool isCaptain = false);

// lua 玩家:添加银子(N)：角色表「银子」列 += N（背包窗口读的就是这一列）
//   多环链任务（五环）分段发奖也要用，所以公开出来
bool AddSilver(long long roleId, int silver);
}
