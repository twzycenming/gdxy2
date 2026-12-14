#pragma once
// ============================================================================
//  NewbieQuest -- 新手剧情（lua task\新手剧情.lua）的静态移植
//
//  lua 原脚本是 17 步状态机：
//    任务:任务初始化()          self.进度 = 1
//    任务:任务NPC对话(玩家,NPC) 按当前进度给目标 NPC 追加菜单选项 / 或当场推进
//    任务:任务NPC菜单(玩家,NPC,i) 点选项 → 任务:完成进度(玩家, 进度+1)
//    任务:完成进度(玩家,p)     进度==p-1 时先 添加奖励(按旧进度) 再 进度+1
//    任务:玩家战斗结束 / 战斗结束 / 完成抓鬼  负责 14/15/17 三个战斗步骤的计数
//
//  本模块只做「进度推进 + 奖励发放 + 台词注入」，NPC 台词原串仍来自
//  NpcDialogData（静态表），调用方把本模块返回的追加段拼到台词末尾即可。
//
//  与 lua 原文的差异（已在实现处注明）：
//    · 装备生成（_新手装备 + 生成装备）未接，10/11 步改为发对应部位提示
//    · 称谓 / 召唤兽 / 技能 / 领养窗口未接，对应步只给聊天栏提示
//    · 14/15/17 三个战斗步骤依赖战斗系统的结束回调（main 里已挂接）
// ============================================================================

#include <string>
#include <vector>

struct RoleInfo;

namespace NewbieQuest
{
    // 菜单里要切地图时（渔夫 7→8 会 玩家:切换地图(1001,342,18)）
    struct TransferReq
    {
        int  mapId = 0;
        int  gx = 0;          // 格（lua 跳转.lua 口径：y 从地图底边算）
        int  gy = 0;
        bool pending = false;
        bool petAdopt = false; // 第 2 步：要打开宠物领养窗口（不是立刻推进）
    };

    // 当前进度；0 = 该角色没有这条任务
    int Progress(long long roleId);

    // 进入游戏后调用一次（对应 lua 任务:任务上线）
    //   首次上线 → 添加任务经验(400) → 提示窗口「#Y你获得了#R400#Y点经验」（chat/popup 双写）
    //   lua 那句 打开对话(..., 10086) 依赖合成对话对象，C++ 侧不含，仅对齐经验与弹窗
    void OnLogin(RoleInfo& role, std::string* chat, std::string* popup);

    // 打开 NPC 对话之前调用（对应 lua 任务:任务NPC对话）
    //   appendTalk: 追加到台词末尾的文本（形如 "\nmenu\n1|好呢！…\n2|算了…"），无追加则不动
    //   xfer:       本步要跳图时填
    //   chat:       需要刷到信息面板的提示（可为空）
    //   popup:      需要走「中央提示弹窗」的提示，逐条一行（可为空）。对应 lua 的
    //                 玩家:提示窗口(...) → 提示窗口列表 + 聊天；
    //                 玩家:常规提示(...) → 只弹提示窗口列表。
    //               chat 里还会保留同样一行（提示窗口在 lua 里就是双写），C++ 侧的诊断/进度行只进 chat。
    //   返回 true = 这个 NPC 在当前步骤有特殊处理
    bool OnNpcDialog(RoleInfo& role, const std::string& npcName, int mapId,
                     std::string* appendTalk, TransferReq* xfer, std::string* chat,
                     std::string* popup = nullptr);

    // 点选项之后调用（对应 lua 任务:任务NPC菜单）
    bool OnNpcMenu(RoleInfo& role, const std::string& npcName, int mapId,
                   const std::string& flag, TransferReq* xfer, std::string* chat,
                   std::string* popup = nullptr);

    // 宠物领养窗口点「领  养」之后调用（lua 任务:任务NPC菜单 里 r==1/2 后 完成进度(3)）
    //   chat/popup 语义同上（第 2→3 步的奖励会在这里发）
    bool OnPetAdopted(RoleInfo& role, std::string* chat = nullptr, std::string* popup = nullptr);

    // 战斗结束（对应 lua 任务:玩家战斗结束 / 任务:战斗结束）
    //   mapId=1004（大雁塔）累计 5 场 → 14→15；索命鬼胜利 → 15→16
    bool OnBattleEnd(RoleInfo& role, int mapId, bool win, std::string* chat,
                     std::string* popup = nullptr);

    // 任务窗 / 追踪面板文本（lua _说明 / _追踪描述）
    std::string TrackText(long long roleId);
    std::string DetailText(long long roleId);
    // 当前步骤别名（lua 任务.别名，任务窗显示名）
    std::string AliasOf(long long roleId);

    // 师门技能名表（lua 任务:被动学习技能(玩家,n) 的 _一法 口径）：
    //   race 1 人 / 2 魔 / 3 仙 / 4 鬼，sex 1 男 / 2 女。
    //   战斗里给"假人"按外形所属种族挑技能用（人混冰睡 / 魔震慑加攻 / 仙雷火水风 / 鬼遗忘三尸）。
    //   没有这张表时返回空表。
    std::vector<std::string> SkillSetOf(int race, int sex);
}
