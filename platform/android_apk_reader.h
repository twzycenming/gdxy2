// ===========================================================================
//  platform/android_apk_reader.h
//  ---------------------------------------------------------------------------
//  直接从 base.apk（zip）里读 assets 的最小实现，不依赖 JNI / AAssetManager。
//
//  为什么需要它：
//    libmain.so 里的全局对象（GameData 静态表）在 linker 的 call_constructors
//    阶段就要读 data/tables/*.dat，而那时 SDL 还没 JNI_OnLoad（实测
//    SDL_AndroidGetJNIEnv() 返回空），AAssetManager 这条路走不通。
//    但 /proc/self/maps 里已经能看到 ".../base.apk!/lib/x86/libmain.so"，
//    于是可以直接 fopen 那个 apk，按 zip 结构把条目读出来 —— 纯 native。
//
//  这也是后面 2.1 GB 素材的候选读取方式：不用解压、不占双倍空间。
// ===========================================================================
#pragma once

#include <string>
#include <vector>
#include <cstdint>

namespace apkfs {

// 从 /proc/self/maps 找出本进程所属的 base.apk 绝对路径。
// 失败返回空串。
std::string FindApkPath();

// 读一个条目（名字形如 "assets/data/tables/ItemTable.dat"）。
// 支持 stored(0) 与 deflate(8) 两种压缩方式。成功返回 true。
bool ReadEntry(const std::string& apkPath, const std::string& entryName, std::vector<uint8_t>& out);

// 只判断存在性 / 取未压缩长度
bool EntryInfo(const std::string& apkPath, const std::string& entryName,
               uint32_t* compressedSize, uint32_t* uncompressedSize, uint16_t* method);

// 列某个前缀（目录）下的直接文件名，返回完整条目名。
bool ListDir(const std::string& apkPath, const std::string& dirPrefix,
             std::vector<std::string>& entryNames);

// 递归列出某前缀下的全部文件条目（完整条目名，不含目录项）。
bool ListTree(const std::string& apkPath, const std::string& dirPrefix,
              std::vector<std::string>& entryNames);

} // namespace apkfs