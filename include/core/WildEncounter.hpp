#pragma once
// ============================================================================
//  WildEncounter.h  --  暗雷遇野怪（完全照 lua）
//
//  lua 触发  对象\角色\地图.lua:77   角色:暗雷()
//            当前地图.地图等级 存在 && 移动 → 遇敌时间 += math.random(1,3)
//            遇敌时间 > 10 → 归零 → 进入战斗('scripts/war/野怪.lua', 当前地图.id)
//
//  lua 编队  scripts-Server配置\war\野怪.lua:293  战斗:战斗初始化
//            _野怪[id] 存在 → 非组队 n = math.random(2,3)（上限 10）
//            每只随机取该图一条模板，类型参数 = math.random(100)：
//              < 10  → 名称+"头领"，等级 + 10
//              < 20  → 名称+"宝宝"，等级归 0（仅 not 不可捕捉）
//             not 不可捕捉 and not 头领 → 可以捕捉 = true
//
//  lua 战后  war\野怪.lua:376  战斗:战斗结束
//            银子 = math.floor(地图等级 * 13)
//            经验 = math.floor(地图等级 * 29)
// ============================================================================

#include "war/BattleTypes.h"

#include <string>
#include <vector>

struct MonsterTpl;

namespace WildEncounter
{
// 地图等级（lua 地图:初始化 self.地图等级 = data.min）；-1 = 地图库没有这张图
int  MapLevel(int mapId);

// 能不能遇怪：该图在 war\野怪.lua 里有 _野怪 表（= MonsterData 里有该图模板），且地图库有该图
bool CanEncounter(int mapId);

// lua 战斗初始化（非组队）：n = math.random(2,3)
int  TeamSize(Rng& rng);

// 单只野怪（模板 + 头领/宝宝装饰）
struct WildPick
{
    const MonsterTpl* tpl = nullptr;
    int         level = 0;          // 头领 +10 / 宝宝 0 / 否则模板等级
    std::string name;               // 原名 / 原名+头领 / 原名+宝宝
    bool        leader = false;
    bool        baby = false;
    bool        capturable = false; // lua 可以捕捉
};
WildPick PickOne(int mapId, Rng& rng);

// lua 战斗结束的奖励数值
int  SilverReward(int mapId);       // math.floor(地图等级 * 13)
int  ExpReward(int mapId);          // math.floor(地图等级 * 29)

// 结算落库：银子进「角色.银子」列；经验走 RoleGrowth::RoleAddExp + RoleSaveData（含连升）
// 成功返回 true；silver/exp 回填数值，leveled = 本次升了几级
// hatchNote（可空）：元气蛋这次有没有孵化 / 血气涨到几，回填一句给人看的话
// outLines（可空）：按 lua 发奖顺序逐条回填「提示窗口」文案
//   银子 → 人物经验 → 召唤兽经验 → 每颗内丹经验 → 帮派采集掉落
//   原文见 角色\接口.lua:1119/1383/1468、召唤\接口.lua:183/228
bool SettleWin(long long roleId, int mapId, int* silver, int* exp, int* leveled,
               std::string* hatchNote = nullptr,
               std::vector<std::string>* outLines = nullptr);
}
