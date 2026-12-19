#pragma once
// ============================================================================
//  IslandFind -- 海岛寻人（lua scripts\task\海岛寻人.lua / npc\东海渔村\渔村村长.lua）
//
//  渔村村长 菜单 1|帮忙找个人,100两银子 → 领取海岛寻人：
//    随机地图 {1213 珊瑚海岛} → 取随机可走格（lua 底边坐标）
//    随机一种人：大夫(3002) / 郎中(3001) / 书生(3022) / 大婶(3020) / 老板(3004)
//    怪名 = _随机名称(1)（姓） .. 类型名，30 分钟到期
//    详情 '#Y任务目的:#r#W去#Y%s#W找#G#u%s#W#u(剩余%d分钟)'
//    点中任务 NPC → 对话即完成（不进战斗），<=30 级且未转生发 100 两 + 等级*689 经验
// ============================================================================

#include <string>

namespace IslandFind
{
    extern const char* kQuestName;   // "海岛寻人"
    extern const char* kScript;      // "scripts/task/海岛寻人.lua"
    const int kMapId = 1213;         // 珊瑚海岛
    const int kTtlSeconds = 30 * 60; // 30 分钟

    struct Spawn
    {
        int         mapId = 0;
        int         gx = 0, gy = 0;      // lua 底边坐标
        int         shape = 0;           // NPC 外形
        std::string name;                // 怪名
        std::string loc;                 // "珊瑚海岛(x,y)"
        long long   expireAt = 0;
        bool        valid = false;
    };

    bool Active(long long roleId);
    bool Load(long long roleId, Spawn* out);

    // 领取任务：AddQuest + 生成怪物信息（写 QuestStore::MonsterInfo）
    bool Prepare(long long roleId, Spawn* out, std::string* err);

    // 任务已在身但缺 MonsterInfo（旧存档）时补生成
    bool EnsureSpawn(long long roleId, Spawn* out);

    // 任务详情（lua 任务取详情；到期/无 NPC 显示逃之夭夭）
    std::string DetailText(long long roleId);

    struct FinishInfo
    {
        long long exp = 0;
        int       silver = 0;
        bool      finished = false;
    };
    // 完成：lua 判断等级是否低于(30, 0) → 等级<=30 且 转生<=0 才发奖
    FinishInfo Finish(long long roleId, long long level, long long reincarnation);

    // 到期/取消：删任务
    bool Cancel(long long roleId);
}