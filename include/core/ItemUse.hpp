#pragma once
// ============================================================================
//  ItemUse.hpp -- 战斗外「右键使用道具」（lua 口径）
//
//  lua 客户端：  界面\窗口\道具\道具.lua
//      道具网格:右键弹起(x,y,i) → __rpc:角色_物品使用(m.I)
//      （图标上右键 = 使用物品；右键不在图标上，才是窗口的关闭）
//  lua 服务端：  2-服务端\lua\对象\角色\物品.lua 角色:角色_物品使用(i)
//      · 装备    → 检查要求 / 穿上（本工程暂未接）
//      · 人物可用 → item:使用(角色)           ← 药品走这里
//      · 其它    → 返回 nil，客户端提示 '#R该物品无法使用。'
//  lua 药品脚本：scripts\item\药物\{加血,加蓝}\*.lua
//      if 满血 → 提示 '#Y你已经满血！'（不扣数量）
//      else    → 对象:增减气血(N) / 增减魔法(N)，self.数量 = self.数量 - 1
// ============================================================================

#include <string>

struct RoleInfo;

// 使用结果
struct ItemUseResult
{
    int         code = 0;   // 0=不能用/满血 1=使用成功（还有余量） 2=使用成功且这格用完
    std::string msg;        // code==0 时的提示文本（lua 的提示窗口内容，已去掉 #Y/#R 色码）
    int         kind = 0;   // 0=非药品 1=气血 2=魔法 3=双加
    long long   value = 0;  // 实际回复量（kind=1/2）
    long long   valueMp = 0;// 双加时魔法回复量（kind=3）
    // 传送类道具：lua 对象:切换地图(id, X, Y)。>0 时由 main 走异步跳图。
    int         teleportMap = 0;
    int         teleportX = 0;
    int         teleportY = 0;
};

// 用背包第 slotIndex 格（0 基）的道具，成功时直接改 role 的数据 blob 并从 Inventory 扣 1。
// 落库（RoleSaveData）与窗口刷新由调用方负责，口径同 lua 服务端：先改属性再刷新客户端。
ItemUseResult RoleUseItem(RoleInfo& role, int slotIndex);

// lua 道具脚本（scripts-Server配置/item/**）里声明的 类别 码：
//   1=药物 3=材料 8/10=道具 11=礼包；没脚本的道具返回 0（客户端按 '道具' 兜底）
int ItemScriptCategory(const std::string& name);

// lua 道具脚本里声明的 类型 码（bit1=加气血 bit2=加魔法 → 3=双加）：
//   金针/灵芝 = 1、羊脂仙露 = 2、清风白雪这类 对象:双加() 的是 3；没脚本的返回 0。
int ItemScriptType(const std::string& name);
