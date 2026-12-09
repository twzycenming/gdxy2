#pragma once
// ============================================================================
//  ResLoad.h  -- 【素材口径统一入口】解包 data 目录优先，WDF 只做兜底
//
//  背景（2026-11 核对 BUFF 特效时发现）：
//    lua 客户端的资源类 资源\资源.lua:get() 只读解包 data 目录
//    （D:/GGELUA2/projects/dahua/xy2/data），而 C++ 侧大量加载函数是
//    「WDF 优先、解包兜底」。两处同名的 .tca/.tcp 是**两套不同的美术**，
//    于是同一个 buff/技能/界面图在两边观感不一致（实测 effect/1005.tca：
//    解包 155564 字节，WDF 619478 字节）。
//
//  统一规则：凡是「按相对路径取素材」的地方都走 ResLoadLooseFirst()，
//    解包目录（= lua 同源）优先命中，WDF 仅在解包目录缺文件时兜底。
//  例外：按哈希取 WDF 资源的场合（0xXXXXXXXX / GetResource）没有路径可映射，
//    保持原样。
// ============================================================================

#include <cstdint>
#include <vector>

// rel 用 '/' 分隔，如 "magic/0105.tca"、"effect/1005.tca"、"shape/char/0019/run.tcp"。
// srcOut（可为 nullptr）：返回实际来源 "解包" / "WDF" / "WDF(裸名)"。
// 返回 false 表示两边都没有。
bool ResLoadLooseFirst(const char* rel, std::vector<uint8_t>& out, const char** srcOut = nullptr);

// 自检：打印解包路径、fopen 是否成功、读到的字节数（排查"解包优先"为何没命中）
void ResProbe(const char* rel);

#if defined(GDXY2_ENABLE_DEBUG_HOOKS)
// 自检：扫描 data/<dirRel> 下每个文件，比对「解包 vs WDF」字节数。
//   outTotal 返回该目录文件总数；返回值为字节数不同的文件条数。
int ResScanWdfDiff(const char* dirRel, int* outTotal);
#endif
