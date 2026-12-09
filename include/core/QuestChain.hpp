#pragma once
// ============================================================================
//  QuestChain -- 日常_任务链（lua task\日常\日常_任务链.lua）
//
//  lua 口径摘要：
//    接取  任务:添加任务 → 时间 = 当日剩余时间，环数 = 1 → 任务:置任务：
//            分类 = random(1,3)      1 杀怪 / 2 寻人 / 3 送物品
//            MAP  = 地图ID表 random   28 张图里抽一张
//            NPC  = NPC表[MAP] random（固定坐标，不是随机可走格）
//            分类1 → 战斗NPC random（蟠桃凤凰/蟠桃神灵/蟠桃女娲，都在 1198 蟠桃园后）
//            分类3 → 物品 = 取任务链随机装备()，先塞进背包
//    推进  杀怪：任务攻击事件 → 打完 → 完成() → 置任务() → 最后对话
//          寻人/送物：任务NPC对话 / 任务NPC给予（要物品名对得上）
//    完成  银两 = floor(5000 + 5000*(等级/15) + 环数*100)，10% 概率翻 5 倍（天降福星）
//          里程碑 5/10/20/40/60/80/120/160 环 → 乌金/金刚石/寒铁/百炼精铁/
//                                          龙之鳞/千年寒铁/天外飞石/盘古精铁
//          200 环 → 补天神石（30% 两块）+ 任务:删除
//
//  组队：lua 原版这个任务虽然是单人接的，但奖励结算以后要接 AI 假人组队，
//        所以成员列表走 PartyMembers()（目前只有自己），结算时遍历。
// ============================================================================

#include <functional>
#include <string>
#include <vector>

namespace QuestChain
{
    extern const char kQuestName[];             // "日常_任务链"

    bool IsChainQuest(const std::string& name);

    // ---- 组队接口（后面接 AI 假人的位置）----
    //   默认实现只返回 { leaderRoleId }；接队伍系统时 SetPartyProvider 换掉
    typedef std::function<std::vector<long long>(long long leaderRoleId)> PartyProvider;
    void SetPartyProvider(PartyProvider p);
    std::vector<long long> PartyMembers(long long roleId);

    struct State
    {
        int         category = 0;       // 1 杀怪 2 寻人 3 送物
        int         mapId = 0;          // 目标地图（NPC 在这里）
        std::string npcName;            // 目标 NPC
        int         npcX = 0, npcY = 0; // 固定坐标
        std::string battleName;         // 分类1 的战斗 NPC 名
        int         battleMapId = 0;    // 分类1 战斗 NPC 所在地图（1198 蟠桃园后）
        int         battleShape = 0;    // 主怪外形
        int         battleMateShape = 0;// 随从外形（孤魂野鬼 2049）
        int         battleX = 0, battleY = 0;
        std::string item;               // 分类3 要送的装备
        int         round = 1;          // 环数
        long long   expireAt = 0;
        bool        valid = false;
    };

    bool Load(long long roleId, State* st);

    // 接任务（lua 添加任务 + 置任务）：随机分类/地图/NPC，返回给玩家的台词；
    //   chat 返回 NPC 说给玩家的那句（分类 3 会顺手把装备放进背包）
    bool Prepare(long long roleId, std::string* talk, std::string* err = nullptr);

    struct FinishInfo
    {
        int         silver = 0;         // 本环银两（已发）
        bool        surprise = false;   // 天降福星（5 倍）
        std::string item;               // 里程碑/收尾物品
        int         itemCount = 0;
        bool        finished = false;   // 200 环收尾（任务已删）
        int         round = 0;          // 本环环数
        int         members = 1;        // 结算到的队伍人数
    };

    // 完成一环（lua 任务:完成）：结算银两/里程碑 → 环数+1 → 重新置任务（下一环），
    //   nextTalk 返回下一环的 NPC 台词。返回 false 表示没有该任务
    bool FinishRound(long long roleId, long long level, FinishInfo* out,
                     std::string* nextTalk);

    bool Expired(long long roleId);                  // 时间 <= now
    bool Cancel(long long roleId);                   // lua 任务取消 + 删除

    // 任务详情（按分类套 lua __详情 的三个模板）
    std::string DetailText(long long roleId);
}
