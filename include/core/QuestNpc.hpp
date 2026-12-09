#pragma once
// ============================================================================
//  QuestNpc -- 「任务 NPC」运行期（lua 任务脚本 map:添加NPC 生成的那只）
//
//  第一批：日常_情花任务（lua task\日常\日常_情花任务.lua）
//    · 接任务 → 随机地图(1208 东海渔村 / 1001 长安) 生成 情花（外形 3109）
//    · 点击 → 按 self.来源.进度 返回 对话[进度] + menu(1 施肥 / 2 捉虫 / 3 浇水 / 99 再见)
//    · 菜单 → 操作次数++；>4 且 进度1 → 进度2(外形 3110)；>6 且 进度2 → 进度3(3111)
//            → 完成(发经验 5000 + 掉落) → 情花再留 20 秒后消失
//    · 30 分钟到期 → 任务删除、情花消失
//
//  任务「数据」blob 键：MAP / X / Y / 位置 / 怪名 / 时间 / 进度 / 操作次数
// ============================================================================

#include <string>

namespace QuestNpc
{
    // 该任务是不是「地图上要生成一只任务 NPC」的类型
    bool IsNpcQuest(const std::string& questName);

    // 对话由任务数据接管的任务（情花 + 大理寺答题）
    bool IsDialogQuest(const std::string& questName);

    // 固定 NPC 对应哪条任务（"大理寺官员" → "日常_大理寺答题"），空 = 无
    std::string QuestOfNpc(const std::string& npcName);

    // 接任务后初始化任务数据（位置/时间/进度/操作次数）；返回任务名对应外形
    struct SpawnInfo {
        bool        valid = false;
        int         mapId = 0;       // 目标地图（lua 取随机地图）
        int         shape = 0;       // NPC 外形（lua 外形 = 3109）
        std::string name;            // NPC 名字（lua self.怪名 = '情花'）
    };
    bool Prepare(long long roleId, const std::string& questName, SpawnInfo* out);

    // 点击任务 NPC：返回正文（含 menu 行）；false = 玩家没有这条任务
    bool Dialog(long long roleId, const std::string& questName, std::string* body, int* progress);

    // 菜单选项处理（lua 任务:NPC菜单）
    struct MenuResult {
        std::string text;          // 台词（对话框换成它）
        std::string nextText;      // 下一屏正文（大理寺答题换下一题）
        std::string hint;          // 常规提示（聊天框绿字，如「回答正确！」）
        long long   exp = 0;       // 立即给的经验（大理寺答题每答对 150000）
        int         newShape = 0;  // >0 时把 NPC 外形换掉
        bool        complete = false;   // 完成：发奖 + 删任务
        int         keepSeconds = 0;    // >0 时 NPC 再留这么多秒然后消失
        bool        removeNpc = false;  // 立即移除
        bool        noOptions = false;  // 花已长成，菜单收起
        // ---- 多段链（五环）----
        bool        startBattle = false;  // 该选项要进战斗
        bool        rewardStep = false;   // 该选项推进了一段，要按 lua 计算奖励
        std::string giveItem;             // 该选项要交的物品（空=不用交）
    };
    MenuResult Menu(long long roleId, const std::string& questName, const std::string& flag);

    // 到期判断（lua 任务:任务更新/上线：时间到 → 删除任务、地图:删除NPC）
    bool Expired(long long roleId, const std::string& questName);

    // 任务进度（详情/调试用）
    int Progress(long long roleId, const std::string& questName);

    // ---- 多段链（五环任务 9 段）----
    //   当前进度对应哪只 NPC、在哪张图、什么外形（段 7 是固定坐标 长安城东(170,212)）
    struct StepInfo
    {
        bool        valid = false;
        std::string name;
        int         mapId = 0;
        int         shape = 0;
        int         fixedGx = 0;
        int         fixedGy = 0;    // 两者非 0 = 固定坐标（lua 写死的点）
    };
    bool CurrentStep(long long roleId, const std::string& questName, StepInfo* out);

    // 交物品推进一段（五环第 1 段：交了 self.装备）
    bool AdvanceNow(long long roleId, const std::string& questName);

    // 战斗段（五环 3/5/7/9）胜利后：进度 +1、次数 +1；走完 9 段就完成
    struct AfterBattleInfo
    {
        int         progress = 0;
        bool        finished = false;
        std::string item;          // 完成奖励物品名（30 个随机双加药之一）
        int         itemCount = 0;
    };
    AfterBattleInfo AfterBattle(long long roleId, const std::string& questName);
}
