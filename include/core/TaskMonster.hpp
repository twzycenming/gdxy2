#pragma once
// ============================================================================
//  TaskMonster.h  --  lua 任务刷怪的移植
//
//  数据来自 lua\scripts-Server配置 的任务/事件脚本（tools/gen_task_monsters.py）：
//    ① 刷怪规则  task:生成怪物  → map:添加NPC{ 外形=_模型[..], 时间=os.time()+N, X, Y }
//                 对应 地图/地图.lua:201 动态 NPC + 地图:更新 的 时间 倒计时删除
//    ② 怪模板    _怪物 表       → 生成战斗怪物（直接终值）/ 生成怪物属性（初值+等级公式）
//    ③ 战斗编队  战斗初始化 的 for i = 1, N
//
//  属性口径：
//    direct=1 → 任务脚本直接给 气血/魔法/攻击/速度（如 打海盗 465/1/59/1），不走公式
//    direct=0 → 血初值/法初值/攻初值/敏初值 + 等级，按 初始化.lua:275 生成怪物属性
//               的公式（本工程 src/war/MonsterStat.cpp BuildMonsterUnit 就是它）
// ============================================================================

#include "BattleTypes.h"

struct TaskSpawnRule
{
    const char* script;      // lua 脚本路径：scripts/task/打海盗.lua
    int         mapId;
    int         ttlSec;      // 存活秒（lua 时间 = os.time() + ttl）
    int         shapes[4];   // 外形池（0 = 结束）
};

struct TaskUnitTpl
{
    const char* script;
    const char* name;        // 怪名（lua 里部分脚本用 _随机名称，这里用模板名/任务怪）
    int         shape;       // 外形
    int         level;       // 0 = 用玩家等级（lua 等级=玩家.等级）
    int         direct;      // 1 = 下面四个是终值；0 = 初值
    double      hp0, mp0, atk0, spd0;
    // ---- 战斗技能（照 lua 生成战斗怪物 的两个来源）----
    const char* diff;        // 生成怪物属性 的第 2 个参数："" 普通 / 中等 / 困难 / 地狱 / 炼狱
    const char* skills;      // 内联技能："名:熟练度|名:熟练度"（lua 技能 = {{名称=..,熟练度=..}}）
    int         cast;        // 施法几率（-1 = 表里没写 → 50/50；0 = 永远物理；>0 = 掷 100 面骰）
    const char* spell;       // 随机法术池：低级法术/中级法术/高级法术/特级法术（"" 无）
    int         spellProf;   // 池的熟练度（lua 初始化.lua:441 固定 5000/10000/15000/20000）
};

struct TaskBattleGrp
{
    const char* script;
    int         count;       // 敌方数量（战斗初始化的 for i = 1, N）
};

// 战斗胜利掉落（lua 任务脚本 _掉落 表；掉落包是「命中一个就 break」，最多 1 件）
struct TaskDropItem
{
    const char* script;
    const char* name;
    int         qty;
    int         rate;        // 百分比（lua: math.random(100) <= 几率）
};

// 战斗胜利银两/经验（lua 玩家:添加银子 / 玩家:添加任务经验）
struct TaskRewardCoin
{
    const char* script;
    int         silver;
    int         expFlat;      // 固定经验
    int         expPerLv;     // 每级经验（0 = 不用这条）
};

namespace TaskMonster {

// ---- 刷怪规则 ----
int  SpawnRuleCount();
const TaskSpawnRule* SpawnRuleAt(int i);
// 本图第一条刷怪规则（没有返回 nullptr）
const TaskSpawnRule* RuleForMap(int mapId);

// ---- 怪模板 ----
int  UnitCount();
const TaskUnitTpl* UnitAt(int i);
// 该任务脚本的怪模板；outN 返回数量（没有返回 nullptr）
const TaskUnitTpl* UnitsForScript(const char* script, int* outN);
// 该任务脚本的敌方数量（没有返回 1）
int  BattleCountForScript(const char* script);

// ---- 战斗胜利奖励 ----
// 该任务脚本的掉落表；outN 返回数量（没有返回 nullptr）
const TaskDropItem* DropsForScript(const char* script, int* outN);
// 该任务脚本的银两/经验；返回 false = 脚本没有奖励定义
bool CoinForScript(const char* script, int* silver, int* expFlat, int* expPerLevel);

// 按模板填一个战斗单位
void BuildUnit(const TaskUnitTpl* t, int playerLevel, Rng& rng, Unit& out);

} // namespace TaskMonster
