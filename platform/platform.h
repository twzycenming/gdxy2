// ============================================================================
//  platform.h —— 平台抽象层（跨平台移植的第一块基石）
//
//  设计原则：
//    1. 本头文件【不包含任何系统头】(windows.h / dirent.h / SDL.h 都不出现)，
//       项目里任何 .cpp 都能安全 include，不会和现有 Windows 代码冲突。
//    2. 所有字符串一律 UTF-8。路径编码转换在各平台实现内部完成，
//       调用方不需要再关心 GBK —— 这就是 utils.cpp 里 146 处 Utf8ToGbk 的归宿。
//    3. 本层只负责"与操作系统打交道"的四件事：路径 / 文件 / 编码 / 杂项。
//       游戏逻辑、渲染、音频一律不进这里。
//
//  当前状态：骨架。Windows 分支已完整实现（等价于现有 Win32 调用），
//  Android / iOS 分支已实现文件与目录部分，加密见 crypto.h。
//
//  ⚠️ 注意：本目录（platform/）刻意放在 src/ 之外，因为 Makefile 用
//     $(wildcard src/*.cpp) $(wildcard src/*/*.cpp) 收集源文件，
//     放在 src/ 下会被自动编进 PC 版。放外面 = 对现有 PC 编译链路零影响。
// ============================================================================
#ifndef GDXY2_PLATFORM_H
#define GDXY2_PLATFORM_H

// ---------------------------------------------------------------- 平台判定
#if defined(_WIN32)
#  define PLAT_WINDOWS 1
#else
#  define PLAT_WINDOWS 0
#endif

#if defined(__ANDROID__)
#  define PLAT_ANDROID 1
#else
#  define PLAT_ANDROID 0
#endif

#if defined(__APPLE__)
#  include <TargetConditionals.h>
#  if defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
#    define PLAT_IOS 1
#  else
#    define PLAT_IOS 0
#  endif
#else
#  define PLAT_IOS 0
#endif

// 移动端（无控制台、无多开、无进程间共享内存）
#define PLAT_MOBILE (PLAT_ANDROID || PLAT_IOS)

#include <cstdint>
#include <string>
#include <vector>

namespace plat {

// ================================================================ 目录
//
//  BaseDir()  只读根：exe 所在目录（桌面）/ .app 包或 APK 内 assets 的相对基准（移动端）
//  PrefDir()  可写根：存档、日志、临时文件的落点
//
//  兼容性关键：桌面端 PrefDir() 返回【空串】。
//  现有代码里 "assets/data"、"data/game.db" 都是相对【当前工作目录】的，
//  只要 PrefDir() 是空串，拼接结果与现在完全一致，不会改变 PC 版行为。
//  移动端没有"工作目录"概念，PrefDir() 返回沙箱路径（形如 /data/user/0/<pkg>/files/gdxy2/）。
//
std::string BaseDir();    // 以 '/' 结尾，不会为空
std::string PrefDir();    // 以 '/' 结尾；桌面端返回 ""
std::string TempDir();    // 以 '/' 结尾，不会为空

// ================================================================ 编码
//
//  只用于【文件系统路径】。游戏数据内容（lua 脚本、ini 文本）的 GBK 转换
//  仍然走 utils.cpp 的 GbkToUtf8 / Utf8ToGbk，两者不要混用。
//
//  Windows : UTF-8 <-> 当前 ANSI 代码页(936/GBK)
//  Android/iOS: 恒等（Linux/iOS 文件系统原生就是 UTF-8 字节）
//
std::string ToNative(const std::string& utf8);   // UTF-8  -> 系统调用可用的字节串
std::string FromNative(const char* native);      // 系统返回的字节串 -> UTF-8

// ================================================================ 查询
bool    FileExists(const std::string& path);
bool    DirExists(const std::string& path);
int64_t FileSize(const std::string& path);       // 失败返回 -1
int64_t FileMTime(const std::string& path);      // Unix 秒，失败返回 0

// ================================================================ 修改
bool EnsureDir(const std::string& path);                        // 逐级创建，已存在算成功
bool EnsureDirForFile(const std::string& filePath);             // 为某个文件建好父目录
bool RemoveFile(const std::string& path);                       // 不存在算成功
bool RemoveDirTree(const std::string& path);                    // 递归删除
bool RenameReplace(const std::string& from, const std::string& to);   // 原子替换
bool CopyReplace(const std::string& from, const std::string& to);

// ================================================================ 枚举
struct DirEntry {
    std::string name;    // 仅文件名，不含目录
    bool        isDir;
    int64_t     size;
};

// pattern 为通配符（"*.wdf"），nullptr 或 "*" 表示全部；不递归。
// 返回值按文件名排序，保证不同文件系统的枚举顺序一致（Windows 与 Linux 的
// readdir/FindFirstFile 顺序不同，直接依赖会导致"资源加载顺序"两头不一致）。
std::vector<DirEntry> ListDir(const std::string& dir, const char* pattern = nullptr);

// ================================================================ 杂项
void SleepMs(int ms);
void SetConsoleUtf8();          // Windows: SetConsoleOutputCP(CP_UTF8)；移动端空实现

// 取 SDL 窗口的原生句柄（Windows: HWND；移动端: nullptr）。
// 参数与返回值都用 void*，本头文件因此不依赖 SDL。
// 多开外壳 / 声音门控 / 窗口嵌入这些逻辑只在 Windows 有意义，
// 移动端拿到 nullptr 后自然整块跳过，不需要在每个调用点写 #ifdef。
void* WindowNativeHandle(void* sdlWindow);

// 是否支持"同一台机器多进程共享"（PlayerNet 的命名共享内存、dk.cpp 的多开外壳）。
// 桌面 true，移动端 false —— 调用方据此跳过整块逻辑，而不是去 #ifdef。
bool CrossProcessSupported();

// 供日志/自检打印，形如 "windows" / "android" / "ios"
const char* Name();

} // namespace plat

#endif // GDXY2_PLATFORM_H