#pragma once
// ============================================================================
//  Datu.hpp -- 日常_打图任务（lua scripts\task\日常\日常_打图任务.lua，162 行）
//
//  lua 原版没有 NPC 入口，`任务:生成怪物(玩家)` 是给外部（道具/活动）调的公开方法。
//  本项目按用户口径接入口：背包右键使用「藏宝图」(id 5084) 时随机分流
//      random(1..100) > 50  -> 挖宝（本工程尚未实现，只提示）
//      否则                 -> 开打图任务（本模块）
//
//  流程（照 lua）：
//      地图池 {1208,1213,1193,1110} 随机一张 → 取随机可走格 → 怪名随机
//      外形 2044，30 分钟到期；详情 = '#Y任务目的:#r#W前往#Y%s#W场景，捉拿#u#G#m({...})%s#m#u#W#r(剩余#R%d#W分钟)'
//      点怪 → 对话「没想到我躲在这里，也会被你们发现，休想抓我回去。」+ 菜单 1|交出你的财宝 2|我路过的
//      菜单 1 → 进战斗（怪 2044 + 帮凶×2 2045）
//      胜利 → 经验 50000 + 银子 random(800,1600) + 50% 藏宝图 + 删任务撤 NPC
// ============================================================================

#include <string>
#include <vector>

namespace Datu
{
    extern const char* kQuestName;   // "日常_打图任务"
    extern const char* kItemName;    // "藏宝图"
    extern const int   kItemId;      // 5084
    extern const int   kShape;       // 2044
    extern const int   kMateShape;   // 2045 帮凶
    extern const int   kTtlSeconds;  // 1800

    struct Spawn
    {
        int         mapId = 0;
        int         gx = 0, gy = 0;
        std::string name;   // 怪名
        std::string loc;    // "长安城(120,88)"
        long long   expireAt = 0;
        bool        valid = false;
    };

    // 是否有在身的打图任务
    bool Active(long long roleId);

    // 开一次打图任务：随机地图 + 取随机可走格 + 怪名，写进 QuestStore（lua 任务:生成怪物）
    //   坐标 X/Y 为 lua 底边口径；地图读不到时才回退到正值兜底
    bool Prepare(long long roleId, Spawn* out, std::string* err);

    // 读取任务数据（NPC 生成用）
    bool Load(long long roleId, Spawn* out);

    // 任务详情（lua 任务:任务取详情，含剩余分钟；过期后是「已经逃之夭夭」）
    std::string DetailText(long long roleId);

    // 完成：算出经验/银子/是否掉藏宝图，并删任务（NPC 由 main 撤）
    struct FinishInfo
    {
        long long   exp = 0;
        long long   silver = 0;
        std::string itemName;   // 掉到的东西（藏宝图 / 空）
        int         itemCount = 0;
        bool        finished = false;
    };
    FinishInfo Finish(long long roleId);

    // lua 任务:任务取消 / 任务更新 到期 —— 删任务
    bool Cancel(long long roleId);
}
