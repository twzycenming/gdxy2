#pragma once
// 战斗道具静态表（由 数据库/物品库.lua + scripts/item 生成）
// kind: 0=无战斗效果 1=恢复气血 2=恢复魔法 3=复活(custom) 4=解状态(custom)
struct BattleItemDef
{
    int         id;
    const char* name;
    int         kind;          // 1 HP / 2 MP / 0 无
    int         value;         // 恢复量（正数）
    bool        battle;        // 条件 & 1  战斗是否可用
    bool        hero;          // 对象 & 1  人物是否可用
    bool        summon;        // 对象 & 2  召唤是否可用
    bool        dead;          // 条件 & 8  死亡是否可用
    bool        custom;        // 有专属脚本（效果不在本表）
    const char* desc;
};

int                   BattleItemCount();
const BattleItemDef*  BattleItemAt(int i);
const BattleItemDef*  BattleItemById(int id);
const BattleItemDef*  BattleItemByName(const char* name);
