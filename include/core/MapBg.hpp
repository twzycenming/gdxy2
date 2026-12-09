#pragma once
// ============================================================================
//  MapBg -- 「地图编号 → 战斗背景地图号」查表
//
//  lua 依据：
//    地图/地图.lua:25   self.背景 = t and t.bg or 104000    -- 战斗
//    辅助/战斗_背景.lua:31  local map = assert(__res:getmap(__map.背景))
//                          → 按 map.rownum/colnum 逐格 320×240 拼到 800×600 再拉伸铺满窗口
//
//  注意 getmap() 的编号规则（资源/旧资源/资源.lua:203-215）：
//    id > 100000 → id % 10000 读 newscene\<id%10000>.map（作战背景全在 newscene 的 4000 段）
//    id > 10000  → id % 10000 读 scene\...
//
//  生成物：src\core\MapBgData.inc（tools\gen_map_bg.py，勿手改）
// ============================================================================

namespace MapBg
{

// 图号 → 战斗背景地图号；没有 bg 字段的图按 lua 回退 104000
int IdFor(int mapId);

// 表项数（自检日志用）
int Count();

} // namespace MapBg
