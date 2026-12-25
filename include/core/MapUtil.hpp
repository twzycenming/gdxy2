#pragma once
// 地图工具（B1 拆分：原 main.cpp 第 112~144 / 272~330 行，逐字搬出，逻辑未改）
//   - 图号 ↔ 地图文件路径、文件存在性检查
//   - 地图热切换（SwitchMap）
//   - 方向换算 / 线性插值 / 离屏截图

#include <string>
#include <memory>
#include <functional>

#include <SDL2/SDL.h>

#include "gdmap.hpp"     // GDMap（SwitchMap 的 map 参数）

// 地图文件是否存在（只看文件系统，不解析内容）
bool MapFileExists(const char* mapFile);

// 地图文件按 lua 的地图编号取：先 newscene\<id>.map，再 scene\<id>.map；找不到返回空串
std::string MapPathById(int id);

// 从地图文件路径里取图号（...\scene\1208.map -> 1208）
int MapIdFromPath(const std::string& p);

// 逻辑地图号归一：5 位重复地图保留完整号，6 位 10xxxx 长号折成后 4 位
int NormalizeLogicMapId(int id);

// 地图热切换逻辑，保证原子性和内存安全
bool SwitchMap(SDL_Renderer* renderer, const char* mapFile,
               std::unique_ptr<GDMap>& map, int& viewX, int& viewY);

// 走路/朝向：numDirs = 4 或 8，返回该套素材的「1 基方向号」
int GetDirection(float dx, float dy, int numDirs);

// 两点线性插值（四舍五入到整数像素）
SDL_Point LerpPoint(const SDL_Point& a, const SDL_Point& b, float t);

// 离屏渲染到一张纹理（地图快照等）；renderFunc 内部照常调用 SDL_Render* 即可
SDL_Texture* CreateMapSnapshot(SDL_Renderer* renderer, int w, int h,
                               std::function<void()> renderFunc);
