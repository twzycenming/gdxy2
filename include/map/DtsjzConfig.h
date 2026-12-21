#pragma once

#include <string>
#include <vector>

// 传送圈数据结构：渲染 / 踩点判定 / NPC 就近选点都用它。
// 数据源已经不再读 assets\dtsjz\<地图编号>.txt：
//   现在由 main.cpp 的 ReloadDtsjz 从 MapJumpTable（lua 的 数据\jump.lua 全量跳转点）
//   填出来，只放「踩点型」出口，NPC 型靠 NPC 对话触发。
// 坐标单位是地图格子坐标，和窗口左上角显示的格子坐标一致：
//   像素 x = 格子 x * DTSJZ_TILE_W，像素 y = 格子 y * DTSJZ_TILE_H
extern const int DTSJZ_TILE_W;
extern const int DTSJZ_TILE_H;

struct DtsjzCircle
{
    int  tileX;       // 第1项：本图 x（格）
    int  tileY;       // 第2项：本图 y（格）
    int  targetMap;   // 第3项：目标地图编号，如 1410
    int  targetX;     // 第4项：目标地图 x（格），-1 = 不指定落点
    int  targetY;     // 第5项：目标地图 y（格），-1 = 不指定落点
    bool show;        // 第6项：显示=true/false，false 的圈不画也不触发
    int  param;       // 第7项：参数=0（保留字段）
    int  sourceIndex = -1;  // 来自 MapJumpTable（MapJumpData.dat / inc原文件）的行号；-1=非表内
};

class DtsjzConfig
{
public:
    std::string name;                  // dtsjz.名称
    std::string music;                 // dtsjz.音乐
    std::vector<DtsjzCircle> circles; // dtsjz.传送圈[1..n]

    // 读取 txt 文本配置（内容沿用地图配置的 Lua 写法，只做文本扫描，不执行 Lua）
    // 解析只认 ASCII 结构（"[n]={"、数字、true/false），不依赖文件是 GBK 还是 UTF-8
    bool Load(const std::string& path);
};

// 按地图文件名取地图编号："assets\1410.map" -> "1410"
std::string DtsjzMapId(const std::string& mapFile);
