#pragma once
// ============================================================================
//  Digong -- 日常_地宫挑战（lua task\日常\日常_地宫挑战.lua）
//
//  lua 口径摘要：
//    入口  幻境\幻灵鼠.lua 菜单 1/2（1=普通 千年妖王，2=卓越 万年妖王）
//          按队伍最高等级定副本等级：100~119→1，120~139→2，140~180→3
//          原版要求 3 人以上组队；本工程按用户要求做成单人可做，
//          组队成员仍走 PartyMembers 钩子（接 AI 假人时自动带上）
//    任务  时间 = os.time() + 3600；在当前地图 map:取随机坐标() 生成「妖王」NPC
//          名字 = 玩家名 + {千年妖王, 万年妖王}，外形 = 5 选 1（2288/2289/2292/2291/2290）
//    对话  「幻魔大法刚有小成…」menu：狂妄妖魔，速速受死！/ 我再整顿下队伍
//    战斗  敌方 = __怪物[副本等级][难度]（8 或 10 只，等级 3 档 × 难度 2 档）
//    完成  经验 = 50000 * (等级 * 0.15)，功绩 = 100 + 50*(副本等级-1) + (难度-1)*200
//          活动次数 +1，删 NPC，切回 1003(226,10)
// ============================================================================

#include <string>
#include <vector>

namespace Digong
{
    extern const char kQuestName[];         // "日常_地宫挑战"
    bool IsQuest(const std::string& name);

    struct MonRef { std::string name; int shape; };

    // 队伍最高等级 → 副本等级（1/2/3）；超出 180 仍按 3 档
    int DungeonLevelOf(long long playerLevel);

    // 接任务（lua 添加任务）：diff 1=普通 2=卓越；写副本等级/难度/时间(1 小时)
    bool Prepare(long long roleId, long long playerLevel, int diff, std::string* err = nullptr);

    struct State
    {
        int       dungeonLevel = 0;     // 1/2/3
        int       diff = 1;             // 1 普通 / 2 卓越
        int       mapId = 0;            // 妖王 NPC 所在图（生成时定）
        int       gx = 0, gy = 0;       // 随机坐标（生成时定）
        int       shape = 0;            // 妖王外形（5 选 1，生成时定）
        long long expireAt = 0;
        bool      valid = false;
    };
    bool Load(long long roleId, State* st);

    // 生成 NPC 时把定下来的地图/坐标/外形写回任务（详情要用）
    bool SavePlace(long long roleId, int mapId, int gx, int gy, int shape);

    std::vector<MonRef> Mobs(int dungeonLevel, int diff);

    bool Expired(long long roleId);
    bool Cancel(long long roleId);

    // 战斗胜利（lua 完成 → 掉落包）：经验 50000*(等级*0.15)；返回是否还在
    struct FinishInfo
    {
        int  exp = 0;           // 任务经验（由 main 落库）
        int  merit = 0;         // 功绩（lua 添加功绩，本工程无该数值，仅提示）
        bool finished = false;  // 任务已删
    };
    FinishInfo OnWin(long long roleId, long long playerLevel);

    std::string DetailText(long long roleId);
}
