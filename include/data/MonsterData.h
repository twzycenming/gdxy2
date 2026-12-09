#pragma once
// ============================================================================
//  MonsterData.h  --  野怪真实属性（口径 scripts-Server配置\初始化.lua:275 生成怪物属性）
//
//  模板来自 war\野怪.lua：{名称, 外形, 血初值, 法初值, 攻初值, 敏初值, 成长, 等级}
//  五行来自 数据库\召唤库.lua 里同 外形 的 金/木/水/火/土（取默认五行(外形)）
//
//  生成公式（一个字都没改）：
//      四维：等级>=10 → 等级 + random(10, 等级)；等级<10 → 等级 + random(1, 10)
//      气血 = floor(血初值 + (血初值*等级*0.7 + 根骨*等级)*成长)
//      魔法 = floor(法初值 + (法初值*等级*0.7 + 灵性*等级)*成长)
//      攻击 = floor(攻初值 + (攻初值*0.7 + 力量)*成长*等级/5)
//      速度 = floor((敏初值 + 敏捷)*成长)
//      抗性 = 默认五行 + 难度档位（简单/中等/困难/地狱/炼狱）
// ============================================================================

#include "BattleTypes.h"

struct MonsterTpl
{
    int         mapId;
    const char* name;
    int         shape;       // 外形 = charId（char\%04d\*.tcp）
    float       hp0, mp0, atk0, spd0;
    float       grow;        // 成长（缺省 1.275）
    int         level;
    const char* wuxing;      // "金/木/水/火/土"，没有就空串
    const char* skills;      // 技能名，"a|b|c"
};

int MonsterCount();
const MonsterTpl* MonsterAt(int i);
const MonsterTpl* MonsterByShape(int shape);
int MonsterMaps(const int** ids);
int MonsterGroup(int mapId, const MonsterTpl** out, int maxN);

// 难度档位（服务端 生成怪物属性 的 5 个分支；空字符串 = 普通刷怪，只吃五行）
void BuildMonsterUnit(const MonsterTpl* t, const char* difficulty, Rng& rng, Unit& out);
