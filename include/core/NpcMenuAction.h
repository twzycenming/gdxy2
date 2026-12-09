#pragma once
// ==================== NPC 菜单动作 ====================
// lua 的 NPC菜单 是脚本现场执行的（玩家:切换地图 / 生成任务 / 给物品 …），
// 单机版没有 lua 解释器，所以把能静态确定的动作抽成表（tools/gen_npc_menu.py 生成）。
//
// 已支持两类动作：
//   · 玩家:切换地图(id, x, y)   → mapId / px / py
//   · 生成任务 {名称 = 'xxx'}    → questName / questProgress
//     （也认「菜单里转手」的写法：if i=='2' then self:领取打海盗任务(玩家) end，
//       生成器会进到该函数体去找 生成任务）
//
// 以及「打开窗口」类动作（lua 菜单分支里直接开窗口，例如
//   玩家:购买窗口('scripts/shop/渔村药店.lua') / 玩家:打开宠物领养窗口() ）
#include <string>

// 窗口动作类型（与 tools/gen_npc_menu.py 的 OPEN_* 常量一致）
enum NpcOpenKind
{
    NPC_OPEN_NONE = 0,
    NPC_OPEN_PET_ADOPT = 1,   // 打开宠物领养窗口（lua 界面\窗口\npc\宠物领养.lua）
    NPC_OPEN_BUY = 2,         // 购买窗口，openArg = shop 脚本路径
    NPC_OPEN_GIVE = 3,        // 给予窗口（已有 GiveWindow）
    NPC_OPEN_PAWN = 4,        // 当铺窗口（暂未实现）
    NPC_OPEN_TIP = 5,         // 提示窗口，openArg = 静态文本
    NPC_OPEN_GANG_CREATE = 6, // 帮派创建窗口（lua 玩家:创建帮派窗口）
    NPC_OPEN_GANG_RESPOND = 7,// 帮派响应窗口（lua 玩家:响应帮派窗口(list)）
    NPC_OPEN_GANG_JOIN = 8,   // 加入帮派窗口（lua 玩家:申请帮派窗口(list)）
    NPC_OPEN_GANG_ENTER = 9,  // 进入帮派地图（lua 玩家:进入帮派）
    NPC_GANG_UPGRADE = 10,    // 帮派地图总管：我是帮主,我要升级帮派
    NPC_ENTER_BATTLE = 11     // 进入战斗，openArg = war 脚本路径（scripts/war/战斗_秦琼.lua）
};

struct NpcMenuActionRecord
{
    const char* script;        // npc/<地图>/<名称>.lua
    const char* flag;          // 菜单选项的 flag（"1" / "2" …）
    int         mapId;         // 目标地图编号（0 = 这个分支不切图）
    int         px;            // 落点像素 X（lua 20px 一格的口径）
    int         py;            // 落点像素 Y
    const char* questName;     // 生成任务 的名称（"" = 这个分支不给任务）
    int         questProgress; // 生成任务的初始进度（lua 进度=；缺省 0）
    const char* questText;     // 给完任务的动态台词模板（lua string.format 那段）
                               //   %s/%s 依次是 位置（"东海渔村(36,88)"）/ 怪名（"张老三"）
                               //   "" = lua 这个分支没有动态台词
    int         openType;      // NpcOpenKind：这个分支打开哪种窗口（0 = 没有）
    const char* openArg;       // 购买窗口 = shop 脚本路径；提示窗口 = 文本；其余 ""
};

namespace NpcMenuAction
{
// 按「脚本路径 + 选项 flag」查一条动作；查不到返回 nullptr
const NpcMenuActionRecord* Find(const std::string& script, const std::string& flag);
int Count();
}
