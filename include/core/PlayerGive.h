#pragma once
// ============================================================================
//  PlayerGive.h -- 单机「玩家之间给予」
//
//  lua 服务端：角色_给予(target, cash, items) 会校验目标是否在线，再把物品
//  写进目标角色的背包（服务端只有一个共享存档库，所以天然是同一份数据）。
//  单机版没有服务器，多开时每个进程各持一个 SQLite 连接，但**存档库是同一个**
//  （data\game.db），因此「进程A的角色给进程B的角色」可以按这个思路实现：
//
//    1. 从给予者背包扣掉物品/银子（ItemStore，落库）
//    2. 直接把这些写进目标角色的背包/银子（目标角色可能正被另一个进程登录着）
//    3. 投递一个「收件箱」通知文件 data\give_inbox\to_<rid>_<seq>.txt；
//       对方进程每帧 PollInbox 扫自己的收件箱 → 刷新背包 + 聊天栏提示
//
//  这样两个进程不需要网络、不需要额外 IPC，靠共享库 + 收件箱文件就能互通。
//  （SQLite 已经在每次 Open 里设了 5000ms busy_timeout，短事务并发写安全。）
// ============================================================================

#include <string>
#include <vector>

namespace PlayerGive
{
struct RoleBrief
{
    long long   rid = 0;
    std::string name;      // UTF-8
    int         level = 0;
};

// 存档库里所有角色（跳过自己）
std::vector<RoleBrief> ListRoles(long long excludeRid);

// 按名字找角色 id；找不到返回 0。名字按 UTF-8 全等匹配（大小写/空格不忽略）
long long FindRole(const std::string& utf8Name, long long excludeRid);

// 跨角色给物品：从 fromRid 背包扣 qty 个 itemName，加到 toRid 背包，并投递收件箱
//   返回空串 = 成功；否则是给玩家看的中文错误说明
std::string TransferItem(long long fromRid, const std::string& fromName,
                         long long toRid,   const std::string& toName,
                         const std::string& itemName, int qty);

// 跨角色给银子（lua 角色_给予 的 cash 参数）
std::string TransferSilver(long long fromRid, const std::string& fromName,
                           long long toRid,   const std::string& toName,
                           long long silver);

// 轮询自己的收件箱（内部 400ms 节流，可每帧调）：返回本次收到的提示文案（已排好队）
std::vector<std::string> PollInbox(long long myRid);

// 清空自己的收件箱残留文件（登录新角色时调用，防止上一号的通知串到这一号）
void ClearInbox(long long myRid);
}
