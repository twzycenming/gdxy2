#pragma once
// ============================================================================
//  NpcJumpLink -- 「jump.lua 的 NPC 型跳转」↔「NPC 菜单项」映射表
//
//  为什么需要它：
//    jump.lua 的 NPC 型条目只知道「某图的某坐标 → 目标图 + 落点」，
//    而 lua 客户端真实执行的是「点这个 NPC → 在对话里选中某个选项 →
//    NPC 脚本里 玩家:切换地图(id,x,y)」。落点最终由脚本决定，
//    jump.lua 里那条落点只是旁路数据。
//
//    这张表把 jump 条目对回 NPC 菜单项，于是跨图自动寻路可以做完整链路：
//      A* 走到该 NPC → 弹他的对话 → 自动选中对应选项 → 脚本切图（落点用脚本值）
//
//  数据来源（tools\gen_npc_jump_links.py 生成）：
//    lua\lua-Client\数据\jump.lua  +  NpcMenuAction.inc  +  NpcMapData.inc
//  生成物：src\core\NpcJumpLink.inc（勿手改）
// ============================================================================

#include <string>

struct NpcJumpLinkEntry
{
    int         mid;          // 源图
    int         npcX, npcY;   // 该 NPC 在本图的格（lua 底边原点）
    int         tid;          // 目标图
    const char* script;       // NPC 脚本路径
    const char* flag;         // 菜单项 flag（lua 里选项的标识）
    int         fallX, fallY; // 脚本里 切换地图(id,x,y) 的落点（lua 格）
    int         shape;        // NPC 外形 id（对话头像也用它）
    const char* name;         // NPC 名
};

namespace NpcJumpLink
{

int Count();

// 按「源图 + 跳转点坐标 + 目标图」找映射：同图同目标图里取离 (gx,gy) 最近的 NPC。
// 找不到返回 nullptr（调用方退回 jump.lua 的落点）。
const NpcJumpLinkEntry* Find(int mid, int gx, int gy, int tid);

} // namespace NpcJumpLink
