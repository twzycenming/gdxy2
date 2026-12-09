#include <vector>
#include "core/GameData.hpp"   // 运行时数据表（.inc 已改为从 data/tables/*.dat 装配）

#include "core/TaskMonster.hpp"
#include "MonsterData.h"
#include "SkillData.h"
#include "core/NpcBattleTpl.hpp"

#include <cstring>
#include <cstdlib>
#include <string>

#include "core/TaskMonsterData.inc"

namespace TaskMonster {

int SpawnRuleCount() { return kTaskSpawnRuleCount; }

const TaskSpawnRule* SpawnRuleAt(int i)
{
    if (i < 0 || i >= kTaskSpawnRuleCount) return nullptr;
    return &kTaskSpawnRules[i];
}

const TaskSpawnRule* RuleForMap(int mapId)
{
    for (int i = 0; i < kTaskSpawnRuleCount; ++i)
        if (kTaskSpawnRules[i].mapId == mapId)
            return &kTaskSpawnRules[i];
    return nullptr;
}

int UnitCount() { return kTaskUnitCount; }

const TaskUnitTpl* UnitAt(int i)
{
    if (i < 0 || i >= kTaskUnitCount) return nullptr;
    return &kTaskUnits[i];
}

const TaskUnitTpl* UnitsForScript(const char* script, int* outN)
{
    if (outN) *outN = 0;
    if (!script || !script[0]) return nullptr;
    for (int i = 0; i < kTaskUnitCount; ++i) {
        if (std::strcmp(kTaskUnits[i].script, script) == 0) {
            int n = 1;
            while (i + n < kTaskUnitCount && std::strcmp(kTaskUnits[i + n].script, script) == 0)
                ++n;
            if (outN) *outN = n;
            return &kTaskUnits[i];
        }
    }
    return nullptr;
}

int BattleCountForScript(const char* script)
{
    if (!script || !script[0]) return 1;
    for (int i = 0; i < kTaskBattleCount; ++i)
        if (std::strcmp(kTaskBattles[i].script, script) == 0)
            return kTaskBattles[i].count;
    return 1;
}

const TaskDropItem* DropsForScript(const char* script, int* outN)
{
    if (outN) *outN = 0;
    if (!script || !script[0]) return nullptr;
    for (int i = 0; i < kTaskDropCount; ++i) {
        if (std::strcmp(kTaskDrops[i].script, script) == 0) {
            int n = 1;
            while (i + n < kTaskDropCount && std::strcmp(kTaskDrops[i + n].script, script) == 0)
                ++n;
            if (outN) *outN = n;
            return &kTaskDrops[i];
        }
    }
    return nullptr;
}

bool CoinForScript(const char* script, int* silver, int* expFlat, int* expPerLevel)
{
    if (silver) *silver = 0;
    if (expFlat) *expFlat = 0;
    if (expPerLevel) *expPerLevel = 0;
    if (!script || !script[0]) return false;
    for (int i = 0; i < kTaskCoinCount; ++i) {
        if (std::strcmp(kTaskCoins[i].script, script) == 0) {
            if (silver) *silver = kTaskCoins[i].silver;
            if (expFlat) *expFlat = kTaskCoins[i].expFlat;
            if (expPerLevel) *expPerLevel = kTaskCoins[i].expPerLv;
            return true;
        }
    }
    return false;
}

// lua 战斗初始化 的两条技能来源：内联 技能={{名称,熟练度}} / 随机法术 池
static void ApplyLuaSkills(const TaskUnitTpl* t, Rng& rng, Unit& out)
{
    if (t->skills && t->skills[0])
    {
        std::string all = t->skills;
        size_t p0 = 0;
        int bestProf = 0;
        while (p0 <= all.size())
        {
            size_t p1 = all.find('|', p0);
            std::string item = all.substr(p0, (p1 == std::string::npos) ? std::string::npos : p1 - p0);
            int prof = 0;
            size_t colon = item.rfind(':');
            if (colon != std::string::npos)
            {
                prof = std::atoi(item.c_str() + colon + 1);
                item = item.substr(0, colon);
            }
            const SkillDef* sd = FindSkillByName(item.c_str());
            if (sd) out.skills.push_back(sd->id);
            if (prof > bestProf) bestProf = prof;
            if (p1 == std::string::npos) break;
            p0 = p1 + 1;
        }
        out.prof = (double)bestProf;
    }
    else if (t->spell && t->spell[0])
    {
        NpcBattleTpl::RollSpellPool(t->spell, t->spellProf, rng, out);
    }
}

void BuildUnit(const TaskUnitTpl* t, int playerLevel, Rng& rng, Unit& out){
    if (!t) return;

    if (t->direct) {
        // 任务脚本直接给的终值（打海盗 气血 465 / 魔法 1 / 攻击 59 / 速度 1）
        out.name  = t->name;
        out.level = 1;
        out.maxHp = t->hp0;
        out.maxMp = t->mp0;
        out.atk   = t->atk0;
        out.speed = (t->spd0 < 1.0) ? 1.0 : t->spd0;
        out.hp    = out.maxHp;
        out.mp    = out.maxMp;
        out.resist.defense = 20;
        out.castChance = t->cast;
        ApplyLuaSkills(t, rng, out);
        // 脚本直接终值里的 魔法 往往写 1（打海盗/五环），但法术消耗是千级；
        // 只有这只怪确实带技能时才补蓝，不带技能的（打海盗）保持原值不动
        if (!out.skills.empty() && out.maxMp < 10000) out.maxMp = out.mp = 200000;
        return;
    }

    // 初值 + 等级：走 生成怪物属性 的公式（与野怪同一套）
    const int L = (t->level > 0) ? t->level : (playerLevel > 0 ? playerLevel : 1);
    MonsterTpl mt{};
    mt.mapId  = 0;
    mt.name   = t->name;
    mt.shape  = t->shape;
    mt.hp0    = (float)t->hp0;
    mt.mp0    = (float)t->mp0;
    mt.atk0   = (float)t->atk0;
    mt.spd0   = (float)t->spd0;
    mt.grow   = 1.275f;
    mt.level  = L;
    // 五行沿用同外形野怪（lua 生成怪物属性 里也是 取默认五行(外形)）
    const MonsterTpl* ref = MonsterByShape(t->shape);
    mt.wuxing = (ref && ref->wuxing) ? ref->wuxing : "";
    // 技能不再借用野怪表：lua 任务脚本 战斗初始化 里自己给了 技能/随机法术
    mt.skills = "";

    BuildMonsterUnit(&mt, (t->diff && t->diff[0]) ? t->diff : "", rng, out);
    out.resist.defense = 20;
    out.skills.clear();
    out.maxMp = out.mp = 200000;      // 对象.lua:295 怪物 魔法 = 200000（不限蓝）
    out.castChance = t->cast;
    ApplyLuaSkills(t, rng, out);
}

} // namespace TaskMonster
