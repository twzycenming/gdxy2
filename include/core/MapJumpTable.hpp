#pragma once
// ============================================================================
//  MapJumpTable -- 全地图跳转点表（数据源 lua\lua-Client\数据\jump.lua）
//
//  这就是 lua 客户端跨地图寻路用的那张表：main.lua 把每条按 mid 收进全局 __jump，
//  任务追踪的 findPaths(startMap, endMap) 在 __jump 上做 BFS 求最短跳转链。
//  本模块把同一份数据搬到 C++：
//    · ExitsFrom(mapId)          某张图的全部出口（踩点 + NPC）
//    · FindPath(from, to)        同 findPaths：最短跳转链（返回每段的跳转点）
//
//  字段口径（全部照 lua）：
//    gx/gy   源格，y 从地图底边往上数（= lua 的显示坐标）
//    tx/ty   目标格，同口径
//    isNpc   1 = 这条跳转要靠 NPC 对话触发（lua 原文 外形=false 或 desc 带 (NPC)）
//            0 = 地上看得见的门/跳转点，踩上去就传
//
//  生成物：src\core\MapJumpData.inc（tools\gen_map_jumps.py，勿手改）
// ============================================================================

#include <string>
#include <vector>

struct MapJumpEntry
{
    int         mid;      // 源图
    int         gx, gy;   // 源格（lua 底边原点）
    int         tid;      // 目标图
    int         tx, ty;   // 目标格（lua 底边原点）
    int         isNpc;    // 1 = NPC 传送
    const char* desc;     // lua 原文 desc（"东海渔村 -> 长安桥" / "(NPC)…"）
};

namespace MapJumpTable
{

int Count();
const MapJumpEntry* All();

// 某张图的全部出口（顺序同表内顺序）
std::vector<const MapJumpEntry*> ExitsFrom(int mapId);

// 同 lua 的 findPaths：BFS 求最短跳转链。
// 返回的每一项是"要踩/要点的那个跳转点"，第 i 项的 mid 应等于上一项 tid；
// 最后一项的 tid == toMap。不可达返回空；fromMap == toMap 也返回空。
std::vector<const MapJumpEntry*> FindPath(int fromMap, int toMap);

// 某条跳转在 kMapJumpTable 里的行号（-1 = 不是表内指针）
int IndexOf(const MapJumpEntry* e);

// GM 传送点坐标编辑（Alt+S）：把第 tableIndex 行的源坐标 gx/gy 写回
//   tools/inc加密/inc原文件/MapJumpData.inc（只改该行第 2、3 个数字，保留原排版与说明），
//   同时更新本进程内存表，回到本图后无需重启也能看到新坐标。
//   用户随后自行执行：
//     python tools\inc加密\批量加密.py tools\inc加密\inc原文件 data\tables
bool SaveSourcePositionInInc(int tableIndex, int mapId, int gx, int gy, std::string* err = nullptr);

} // namespace MapJumpTable
