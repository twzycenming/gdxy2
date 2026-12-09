#pragma once
// ============================================================================
//  Xunfang -- 日常_寻芳任务（lua task\日常\日常_寻芳任务.lua）
//
//  lua 口径摘要：
//    入口  长安\东君.lua 菜单 1：删掉旧任务 → 生成任务{名称='日常_寻芳任务'}
//          生成地图(1291 寻芳幻境)，在 (73,71) 放东君、(85,65) 超级巫医、
//          (65,65) 封印的花神（外形 3061）→ 添加任务 → 切换地图2(幻境)
//    任务  进度 = 1，积分 = 0，时间 = os.time() + 7200（2 小时）
//          添加任务时把队伍成员一起拉进来（本工程走 PartyMembers 钩子）
//    推进  点「封印的花神」菜单 '是的没错' → 进入战斗（12 组怪物按进度取）
//          胜利：积分 += 50 + 进度*10；进度 += 1
//          进度 >= 13 → 完成：寻芳积分入账、提示「本日已无法再次挑战」、
//                          切回长安(1001, 227, 210)
//    详情  '#Y任务目的：#r解救被封印的花神#r#G目前已破除 X/12#G道封印。
//          #r#G目前获得积分 Y。'
// ============================================================================

#include <string>
#include <vector>

namespace Xunfang
{
    extern const char kQuestName[];         // "日常_寻芳任务"
    bool IsQuest(const std::string& name);

    // 寻芳幻境的「封印的花神」
    int  MapId();                           // 1291
    int  NpcX();                            // 65
    int  NpcY();                            // 65
    int  NpcShape();                        // 3061
    const char* NpcMenuFlag();              // "是的没错"

    struct MonRef { std::string name; int shape; };

    bool Prepare(long long roleId);          // 进度=1 / 积分=0 / 时间=now+2h
    int  Progress(long long roleId);         // 1..12
    int  Score(long long roleId);
    bool Expired(long long roleId);

    // 当前进度对应的那组怪物（lua 战斗初始化 的任务.进度 == N 分支）
    std::vector<MonRef> MobsForProgress(int progress);

    // 战斗胜利（lua 任务NPC菜单 里 进入战斗 返回 true 之后那段）
    struct WinInfo
    {
        bool ok = false;
        int  gain = 0;          // 本次加的临时积分
        int  score = 0;         // 累计临时积分
        int  progress = 0;      // 胜利后的进度（13 表示打完第 12 环）
        bool finished = false;  // 12 道封印全破，任务已删
    };
    WinInfo OnBattleWin(long long roleId);

    // 详情文本（任务窗/追踪面板）
    std::string DetailText(long long roleId);

    // 结算寻芳积分（离开场景找东君换积分，lua 菜单 3）
    bool SettleScore(long long roleId, int* settled);

    bool Cancel(long long roleId);
}
