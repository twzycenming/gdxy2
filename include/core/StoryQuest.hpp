#pragma once
// ============================================================================
//  StoryQuest -- 称谓/坐骑剧情的通用驱动（第一批：称谓一称）
//
//  只移植「状态机 + NPC 对话/菜单 + 攻击进战斗 + 完成奖励 + 称谓领取」，
//  所有台词/奖励/怪物数据逐条照 lua task\称谓剧情\称谓1_*.lua。
//
//  状态存放：
//    每条子任务在 QuestStore 里存 进度 / 对话进度；
//    「引导_升级检测」的 数据 里存 一称_飞贼 / 一称_食婴鬼 / 一称_手下 / 一称_小孩
//    四个完成标记（lua 的 一称完成检测 就是读这四个键）。
// ============================================================================

#include <string>
#include <vector>

struct RoleInfo;

namespace StoryQuest
{
    struct TransferReq
    {
        int  mapId = 0;
        int  gx = 0;
        int  gy = 0;
        bool pending = false;
    };

    // 动态任务怪（按 lua 坐标补到地图上）
    struct TargetNpc
    {
        std::string name;
        int         shape = 0;
        int         mapId = 0;
        int         gx = 0, gy = 0;      // lua 底边坐标
        std::string script;
    };

    // 登录/升级/每次交互后调用：按等级派发称谓批次（10 级一称四任务）
    void EnsureByLevel(RoleInfo& role, std::string* chat, std::string* popup);

    // NPC 对话：返回 true 表示本模块接管了这只 NPC 的台词
    //   body 直接替换整段台词（含 menu 段）；chat/popup 是顺带提示
    bool OnNpcDialog(RoleInfo& role, const std::string& npcName,
                     std::string* body, std::string* chat, std::string* popup,
                     TransferReq* xfer);

    // NPC 菜单：flag 是菜单编号字符串
    bool OnNpcMenu(RoleInfo& role, const std::string& npcName,
                   const std::string& flag, std::string* chat, std::string* popup,
                   TransferReq* xfer);

    // ALT+G 给 NPC 物品（lua task:任务NPC给予 / 角色_给予 + 界面_给予.lua）
    //   返回 true = 剧情已经把这件物品收走（调用方不要再扣一次，只需刷新背包）
    //   false = 该 NPC 不收这件（调用方走普通给予流程）
    bool OnNpcGive(RoleInfo& role, const std::string& npcName, const std::string& itemName,
                   int qty, long long silver, std::string* chat, std::string* popup);

    // 点击任务怪：当前进度允许则返回战斗脚本
    bool BattleTarget(RoleInfo& role, const std::string& npcName, std::string* script);

    // 战斗胜利：scriptPath = "scripts/task/称谓剧情/称谓1_教训飞贼.lua"
    bool OnBattleWin(RoleInfo& role, const std::string& scriptPath,
                     std::string* chat, std::string* popup);

    // 当前地图上应该存在的剧情怪（NpcSpawner 用）
    void PendingTargets(long long roleId, int mapId, std::vector<TargetNpc>* out);

    // 任务详情：对齐 lua 任务:任务取详情 → _详情[self.进度 + 1]
    //   questName = 任务存档名（如 "称谓1_失踪的小孩"）；没有这份脚本 / 任务不存在返回空串，
    //   调用方（QuestWindow）据此回落到 QuestCatalog 的静态模板。
    //   文案里的 lua 链接已在生成阶段（tools\inc加密\lua数据转inc\gen_story_quest_detail.py）
    //   转成 C++ 的 #u#m({图号,格x,格y})名字#m#u。
    std::string DetailText(long long roleId, const std::string& questName);

    // 灵兽降世：北俱芦洲野怪战斗胜利后调用（进度 +10，满 50 或按几率孵化）
    void OnWildBattleWin(RoleInfo& role, int mapId, std::string* chat, std::string* popup);
    // 坐骑五：进入白骨山(1300)时按 30% 触发「烈焰神珠」暗雷结算（lua 任务触发暗雷）
    void OnEnterMap(RoleInfo& role, int mapId, std::string* chat, std::string* popup);
    // 走格暗雷（lua「任务触发暗雷」）：命中则返回 true 并给出战斗脚本，调用方据此进剧情战斗
    bool TryStepAmbush(RoleInfo& role, int mapId, std::string* script, std::string* popup);
    // 是否属于本模块刷出的剧情怪（按 script 前缀判断）
    bool IsStoryScript(const std::string& script);

    // 自检：把一称四个完成标记置真并触发领取称谓（仅 GDXY2_STORYFORCE 使用）
    void DebugForceFirstDone(RoleInfo& role, std::string* chat, std::string* popup);
    void DebugForceSecondDone(RoleInfo& role, std::string* chat, std::string* popup);
    void DebugForceThirdDone(RoleInfo& role, std::string* chat, std::string* popup);
    void DebugForceFourthDone(RoleInfo& role, std::string* chat, std::string* popup);
    void DebugForceFifthDone(RoleInfo& role, std::string* chat, std::string* popup);
    void DebugForceSixthDone(RoleInfo& role, std::string* chat, std::string* popup);
    void DebugForceSeventhDone(RoleInfo& role, std::string* chat, std::string* popup);
    void DebugForceEighthDone(RoleInfo& role, std::string* chat, std::string* popup);
    void DebugForceNinthDone(RoleInfo& role, std::string* chat, std::string* popup);
    void DebugForceTenthDone(RoleInfo& role, std::string* chat, std::string* popup);
    void DebugForceEleventhDone(RoleInfo& role, std::string* chat, std::string* popup);
    void DebugAddMasterExp(RoleInfo& role, int n, std::string* chat);
    void DebugForceTwelfthDone(RoleInfo& role, std::string* chat, std::string* popup);
    void DebugForceThirteenthDone(RoleInfo& role, std::string* chat, std::string* popup);
    void DebugForceFourteenthDone(RoleInfo& role, std::string* chat, std::string* popup);
    // 自检：直接把某任务的某个键写成指定值（GDXY2_QUEST_SET 用，仅调试）
    void DebugSetQuestNum(RoleInfo& role, const std::string& quest,
                          const std::string& key, int value);
    // 自检：读某任务的某个键（GDXY2_QUEST_GET 用，仅调试；任务不存在返回 -1）
    int DebugGetQuestNum(RoleInfo& role, const std::string& quest,
                         const std::string& key);
}
