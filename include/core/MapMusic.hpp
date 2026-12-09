#pragma once
// ============================================================================
//  MapMusic -- 「地图编号 → 背景音乐」查表
//
//  lua 依据：
//    地图/地图.lua:20  local t = require('数据/地图库')[id]
//    地图/地图.lua:22  __res:地图音乐(t.music)
//    资源/声音.lua:25  function 声音:地图音乐(id)
//                       先停掉旧的 _背景音乐，再 getmusic('music/%s.ogg', id) 循环播
//
//  也就是说「进哪张图就播这张图的 music」，数据全在 数据/地图库.lua。
//  本工程资源是 data\music\<music>.mp3。
//
//  生成物：src\core\MapMusicData.inc（tools\gen_map_music.py，勿手改）
// ============================================================================

namespace MapMusic
{

// 图号 → 音乐名（如 1208 → "1036"）；没有 music 字段的图返回空串
const char* NameFor(int mapId);

// 表项数（自检日志用）
int Count();

} // namespace MapMusic
