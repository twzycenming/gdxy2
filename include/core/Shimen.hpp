#pragma once
// ============================================================================
//  Shimen.hpp -- 师门弟子（lua scripts\event\师门弟子.lua）
//
//  事件型野外怪：8 张地图刷师门弟子 NPC，玩家点它 → 若种族相同，可花「师贡」
//  （= 师门贡献，角色数据 blob 的 师贡 字段）请它教该门派的一个法术 → 打一场 → 得经验。
//
//  36 组合照 lua 的 _模型/_种族/_性别/_门派 三张表逐项对齐（外形 1..18、60..65、40..45、50..55）。
//  降级点（已报备）：
//    · lua `取技能是否满熟练 / 取技能是否存在`（熟练度系统）→ 不校验，该门派 5 个技能全列；
//    · lua 每图 50 只 × 8 图 = 400 只 → 每图 10 只（共 80），帧率原因；
//    · `添加参战召唤兽经验`（召唤兽未实现）→ 只给角色经验。
// ============================================================================

#include <string>
#include <vector>

namespace Shimen
{
    extern const char* kTag;          // questNpc 标记 "event:师门弟子"
    extern const char* kName;         // NPC 显示名（lua 是 取随机名称()，这里用称谓式固定名）

    extern const int kPrices[5];      // lua _qjxh = { 150000, 200000, 340000, 600000, 900000 }

    struct Variant
    {
        int shape;      // 外形
        int race;       // 种族 1..4
        int sex;        // 性别 1/2
        int sect;       // 门派下标（0..15）
    };
    const Variant* Variants(int* count);          // 36 种
    const char* SectName(int sect);               // 16 门派名
    const char* SkillAt(int sect, int i);         // 该门派第 i 个技能（0..4）

    int  MapCount();
    int  MapAt(int i);
    int  SpawnPerMap();

    // 随机一只弟子的属性
    Variant Random(bool* ok);

    // 对话 + 菜单正文（lua 事件:NPC对话 / 技能选项）
    //   own = 玩家种族与弟子相同 → 列技能菜单；否则返回「在下才疏学浅,指导不了你呢」
    std::string DialogBody(const Variant& v, int playerRace);

    // lua 战斗初始化：弟子本体 + 2 个「手下」（同性别同种族里随机取外形）
    std::vector<int> Mobs(const Variant& v);

    // lua 掉落包：经验 30000*(等级*0.15)；0.1% 悔梦石 / 0.1% 亲密丹(1000)
    struct FinishInfo
    {
        long long   exp = 0;
        std::string itemName;
        int         itemCount = 0;
    };
    FinishInfo Finish(long long level);
}
