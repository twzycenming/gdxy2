#pragma once
// ============================================================================
//  FieldEvent.hpp -- 野外刷怪型活动（lua scripts\event\*.lua）
//
//  覆盖两个同模板活动（lua 里几乎是复制粘贴的两份）：
//    · 年年有余_灶神   (event\年年有余_灶神.lua)   长安 1001，4 名灶神 ×10，外形 2168
//    · 金玉满堂_扫晴娘 (event\金玉满堂_扫晴娘.lua) 地图 {1194,1174,1092,1070}，外形 2107/2113
//
//  lua 原版两处缺陷（本模块按"可玩闭环"补齐，已向用户报备）：
//    1) NPC菜单 里 `玩家:进入战斗(...)` 被注释成 `local r = true`，所以点菜单直接发奖、没有战斗。
//       这里补成真战斗：主怪 + 帮凶×2（帮凶沿用打图任务的 2045）。
//    2) 掉落依赖 `是否奖励(2005/2012, 等级, 转生)`（奖励池.lua 未移植），这里只给经验。
//    经验公式照 lua：30000 * (等级 * 0.15)；等级门槛那段 lua 写的是
//    `判断等级是否高于(142) and 判断等级是否低于(90)`——两个条件互相排斥、永假，
//    所以照 lua 实际行为：一律走正常奖励分支。
// ============================================================================

#include <string>
#include <vector>

namespace FieldEvent
{
    enum Kind { Zaoshen = 0, Saoqingniang = 1, Dubiao = 2, Sanjie = 3,
                ChengdongZhan = 4, ChengdongBoss = 5, Wanxian = 6, Liyuan = 7,
                Dengling = 8, Tianguan = 9 };
    extern const int kKindCount;      // 10

    extern const int kMateShape;      // 2045 帮凶

    const char* QuestTag(Kind k);     // NPC 上用 questNpc 字段打的标记（"event:灶神" / "event:扫晴娘"）
    const char* DisplayName(Kind k);
    const char* DialogText(Kind k);   // lua 对话（含 menu 行，由 main 拼到 body）

    int  MapCount(Kind k);
    int  MapAt(Kind k, int i);
    int  SpawnPerMap(Kind k);
    int  ShapeCount(Kind k);
    int  ShapeAt(Kind k, int i);      // 主怪外形

    // 万仙方阵这张图的外形/名字是**按地图分组**的（lua `_主怪信息[k]`），普通活动两者都一样
    int         ShapeForMap(Kind k, int mapId, int idx);
    const char* NpcNameFor(Kind k, int mapId, int idx);

    // lua 战斗初始化：主怪外形 + 帮凶×2
    std::vector<int> Mobs(Kind k, int mainShape);

    // lua 掉落包：经验 30000*(等级*0.15)，银子 0
    struct FinishInfo
    {
        long long exp = 0;
        long long silver = 0;
        bool      levelGated = false;   // lua 里那段等级判断（当前 lua 永假，恒 false）
    };
    FinishInfo Finish(long long roleId, Kind k, long long level);
}
