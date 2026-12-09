#pragma once
// ============================================================================
//  NpcBattleTpl.hpp -- 活动怪 / 任务怪 的「战斗初始化」数据表（逐格照 lua 抄）
//
//  为什么要这张表：
//    上一版活动怪进战斗后走的是「任务怪兜底」分支：事件脚本是动态构造的
//    （名称=NPC.名称 / for / math.random），TaskMonsterData.inc 解析不出模板，
//    于是敌方属性退化成 10/180/60 的死值，而且那一支从头到尾没有 skills.push_back，
//    所以怪只会物理攻击。lua 那边属性来自脚本 战斗初始化 的表 + 生成怪物属性
//    （初始化.lua:275-443），技能来自 随机法术 参数（初始化.lua:446-476）或
//    表里内联的 技能={{名称,熟练度}}。这里把这两者逐格落地。
//
//  与 lua 的对应：
//    Mon 的 hp0/mp0/atk0/spd0 就是脚本里的 血初值/法初值/攻初值/敏初值，
//    血/法/攻/速 的最终值仍走 MonsterStat.cpp 的 BuildMonsterUnit（= 生成怪物属性，
//    含 difficulty 抗性与 成长 公式），不重复实现一遍。
//    cast = 施法几率（-1 = 表里没写 → lua 对象.lua:285 的 random(2) 50/50；
//                          0  = 写死 0 → 永远物理；
//                          >0 = 掷 100 面骰比大小）
//    skills = 内联技能 "名称|名称"，为空则用 Tpl.spell 的随机法术池
//    prof   = 熟练度（内联技能逐条给，随机法术池给 5000/10000/15000/20000）
// ============================================================================

#include <string>

struct Unit;
struct Rng;

namespace NpcBattleTpl
{
    enum Kind
    {
        KMon = 0,     // 固定表（mons 指向数据）
        KDisha,       // 地煞星：按档位 + 种族随机技能
        KShimen,      // 师门弟子：本体 + 2 手下，技能 = 该门派技能
        KXunfang,     // 寻芳：脚本直接给 气血=1/魔法=100000/攻击=59/速度=1，无技能
        KDigong       // 地宫挑战：__怪物[副本等级][难度]
    };

    struct Mon
    {
        const char* name;      // "" → 用点中的那只 NPC 的名字
        int shape;             // 0  → 用点中的那只 NPC 的外形
        int hp0, hp0Max;       // hp0Max>0 → random(hp0, hp0Max)
        int mp0, atk0, spd0, spd0Max;
        float grow;            // 0 → 1.275
        int cast;              // 施法几率（-1 未写）
        int prof;              // 熟练度（0 → 用 Tpl.spellProf）
        const char* skills;    // "a|b|c"，空 → 随机法术池
        const char* diff;      // "" → 用 Tpl.diff

        // ---- 战争脚本补丁（scripts/war/战斗_*.lua）----
        int         level;     // >0 写死等级（转鬼=100）；0 用 playerLevel+levelPlus
        bool        raw;       // true：hp0/mp0/atk0/spd0 直接是终值（转鬼 气血/攻击/速度）
        const char* skillSpec; // "名称:熟练度|名称:熟练度"，逐条带熟练度
        const char* resistSpec;// "kangWuli=50|kangHunLuan=70|..."，对应 lua 表里的 抗性
    };

    struct Tpl
    {
        const char* script;    // 脚本名（不含 #N）
        int count;             // 敌方数量（= 战斗初始化的 for i = 1, N）
        const char* diff;      // 难度：简单/中等/困难/地狱/炼狱/""(普通)
        const char* spell;     // 随机法术池：低级法术/中级法术/高级法术/特级法术/""
        int spellProf;
        int levelPlus;         // 等级 = 玩家(队伍平均)等级 + levelPlus
        int fixedLevel;        // >0 → 写死该等级（夺镖任务 lua 把 _怪物[i].等级 = 80），忽略 levelPlus
        int kind;
        const Mon* mons;       // count 个
        int levelMin;          // >0 → 等级至少为该值（war 战斗 max(玩家+20,100)）
    };

    // 按脚本名查表（可带 "#N"，地煞档位从 #N 取）
    const Tpl* For(const std::string& script);

    // 调试用：按 kNpcWarTpls 下标取脚本名（自检入口避开环境变量中文编码问题）
    const char* WarScriptAt(int index);

    // 地宫：__怪物[副本等级][难度]（lua 只定义了 1..3 档 × 难度 1/2）
    const Mon* DigongSlots(int dungeonLevel, int diff, int* count);

    const Mon* Slot(const Tpl* t, int i);

    // 生成一只怪：BuildMonsterUnit 算血法攻速 + 抗性，再补 技能/熟练/施法几率
    void Build(const Mon& m, const Tpl& t, int playerLevel,
               const std::string& npcName, int npcShape, Rng& rng, Unit& out);

    // 寻芳：脚本直接给终值（无技能）
    void BuildXunfang(const std::string& name, int shape, Unit& out);

    // 师门弟子：lua 3 只（本体 s.技能 + 2 手下），简单难度
    void BuildShimen(int sect, int slot, const std::string& name, int shape,
                     int playerLevel, Rng& rng, Unit& out);

    // 地煞星：等级 20+档*10，血/法/攻/敏 = 种族基础初值 + 档*系数，
    //         技能 = 低级(档<=8)/高级 种族技能，熟练 = 档*1000
    void BuildDisha(int step, int slot, const std::string& name, int shape,
                    Rng& rng, Unit& out);
    int  DishaCount(int step);                     // 该档敌方数量（3..10）
    const char* DishaName(int step, int slot);     // 该档第 slot 只的名字

    // 初始化.lua:446-476 的四个随机法术池（每级再随机挑 人族/魔族/仙族，3 条）
    void RollSpellPool(const char* spellLevel, int prof, Rng& rng, Unit& out);

    // 兜底：TaskMonsterData.inc 里还没有「技能」列的任务脚本（打海盗/修罗/五环/大雁塔…），
    // 先用高级法术池补 3 条 + 施法几率 50，保证不会出现「只会物理」的怪。
    // 这些脚本要 100% 照 lua，得给 tools/gen_task_monsters.py 加 技能/施法几率 两列后重生成。
    void EnsureSkills(Unit& out, Rng& rng);

    // ---------------- 抓鬼 / 鬼王 / 修罗：运行时拼 _怪物 的三支 ----------------
    //  lua task\日常\日常_抓鬼任务.lua: 5 只，1 号 = NPC，2-5 号 名称=时辰+时刻+小怪、外形=_大怪 随机
    //  lua task\日常\日常_鬼王任务.lua: 7 只（7+次数*0.2），1 号 = NPC，其余 外形=_外形 随机
    //  lua task\日常\日常_修罗任务.lua: 数量=_数量表[修罗次数]（默认 5），1 号 = NPC（10 种修罗各有技能）
    //  taskCount = 角色数据 其它.<xx>次数（鬼王 7+次数/5、修罗 _数量表[次数] 都读它；0 = 没有存档值）
    int  TaskBattleCount(const std::string& script, int taskCount = 0);              // 0 = 不归这三支管
    int  TaskSlotShape(const std::string& script, int slot, int npcShape, Rng& rng);
    // 新手剧情：击杀索命鬼（lua task\新手剧情.lua:836-858 战斗初始化，运行时拼 5 只）
    //   1 号 = NPC 本身（外形/名称 = 点中的那只，气血 9862 / 攻击 59 / 速度 38）
    //   2-5 号 = _小怪 表（2001 兔妖 / 2004 小妖 / 2017 骷颅怪 / 2027 死灵，
    //            气血 2314 / 攻击 3 / 速度 12）
    //   两边都是 生成战斗怪物 的直接终值：不走成长公式，脚本也没给 技能/随机法术
    void BuildNewbieSuoMingGui(int slot, const std::string& npcName, int shape,
                               int playerLevel, Rng& rng, Unit& out);

    void BuildZhuaGui(int slot, const std::string& npcName, int shape, int playerLevel, Rng& rng, Unit& out);
    void BuildGuiWang(int slot, const std::string& npcName, int shape, int playerLevel, Rng& rng, Unit& out);
    void BuildXiuLuo(int slot, const std::string& npcName, int shape, int playerLevel, Rng& rng, Unit& out);

    // 转生任务3：白骨山罗刹女（lua task\转生任务3.lua:199-220 战斗初始化）
    //   1 号 = 罗刹女（外形/名称 = 点中的那只）：等级 140、地狱、血 1600 / 攻 600 / 敏 800~1100 / 法 200，
    //           技能固定 阎罗追命+含情脉脉+乾坤借速+万毒攻心（熟练 18000）
    //   2-10 号 = 罗刹宝宝：等级 140、困难、血 500 / 攻 600~900 / 敏 500~800 / 法 200，
    //           技能从 12 个法术里随机抽 9 个不重复、每只一条（熟练 15000）
    void BuildReincarn3(int slot, const std::string& npcName, int shape, Rng& rng, Unit& out);
}
