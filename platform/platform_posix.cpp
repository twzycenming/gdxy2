// ============================================================================
//  platform_posix.cpp —— 平台抽象层的 Android / iOS 实现
//
//  与 Windows 版的区别只有三点：
//    1. 没有盘符和当前工作目录 → BaseDir 走 SDL_GetBasePath、可写目录走 SDL_GetPrefPath
//    2. 文件系统原生 UTF-8 → ToNative / FromNative 是恒等函数（不再转 GBK）
//    3. 没有多进程共享内存 / 没有多开外壳 → CrossProcessSupported() 返回 false
//
//  ⚠️ 已知差异（还没处理，先记在这里）：
//     Android 的 assets 如果打包进 APK，就不是普通文件，标准的 fopen/ifstream
//     打不开，必须走 AAssetManager。本项目 3GB 素材不适合塞 APK，
//     计划走"首次启动解压到 PrefDir"，所以本层先按普通文件实现。
//     真要走 APK 内置资源时，在这里加一个 AssetExists/AssetRead 分支即可。
// ============================================================================
#include "platform.h"

#if !PLAT_WINDOWS

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <system_error>

#include <sys/stat.h>

#if defined(__has_include)
#  if __has_include(<SDL2/SDL.h>)
#    include <SDL2/SDL.h>
#  else
#    include <SDL.h>
#  endif
#else
#  include <SDL2/SDL.h>
#endif

#if defined(__ANDROID__) || defined(__APPLE__)
#  include <fnmatch.h>
#  define PLAT_HAVE_FNMATCH 1
#else
#  define PLAT_HAVE_FNMATCH 0
#endif

namespace fs = std::filesystem;

namespace plat {
namespace {

std::string ToSlashDir(std::string p)
{
    if (!p.empty() && p.back() != '/') p += '/';
    return p;
}

std::string JoinPath(const std::string& dir, const std::string& rel)
{
    if (dir.empty()) return rel;
    if (rel.empty()) return dir;
    if (dir.back() == '/') return dir + rel;
    return dir + "/" + rel;
}

std::string StrFromSDL(char* p, const std::string& fallback)
{
    if (!p) return fallback;
    std::string s(p);
    SDL_free(p);
    return s;
}

} // namespace

// ---------------------------------------------------------------- 编码
// 移动端文件系统就是 UTF-8 字节，不需要转换。
std::string ToNative(const std::string& utf8) { return utf8; }
std::string FromNative(const char* native)    { return native ? std::string(native) : std::string(); }

// ---------------------------------------------------------------- 目录
std::string BaseDir()
{
    // 只读根：Android = APK 所在的 native 库目录，iOS = .app 包内
    return ToSlashDir(StrFromSDL(SDL_GetBasePath(), "./"));
}

std::string PrefDir()
{
    // 可写根：/data/user/0/<pkg>/files/gdxy2/  或  <app>/Documents/gdxy2/
    std::string s = StrFromSDL(SDL_GetPrefPath("gdxy2", "gdxy2"), std::string());
    if (s.empty()) s = BaseDir();
    return ToSlashDir(s);
}

std::string TempDir()
{
    const char* t = std::getenv("TMPDIR");
    if (t && *t) return ToSlashDir(t);
    return ToSlashDir(JoinPath(PrefDir(), "tmp"));
}

// ---------------------------------------------------------------- 查询
bool FileExists(const std::string& path)
{
    struct stat st;
    if (::stat(path.c_str(), &st) != 0) return false;
    return !S_ISDIR(st.st_mode);
}

bool DirExists(const std::string& path)
{
    if (path.empty()) return false;
    struct stat st;
    if (::stat(path.c_str(), &st) != 0) return false;
    return S_ISDIR(st.st_mode);
}

int64_t FileSize(const std::string& path)
{
    struct stat st;
    if (::stat(path.c_str(), &st) != 0) return -1;
    if (S_ISDIR(st.st_mode)) return -1;
    return static_cast<int64_t>(st.st_size);
}

int64_t FileMTime(const std::string& path)
{
    struct stat st;
    if (::stat(path.c_str(), &st) != 0) return 0;
    return static_cast<int64_t>(st.st_mtime);
}

// ---------------------------------------------------------------- 修改
// 注意：这些函数都用 error_code 版本，不抛异常 —— 项目全局是 -fno-exceptions。
bool EnsureDir(const std::string& path)
{
    if (path.empty()) return false;
    if (DirExists(path)) return true;
    std::error_code ec;
    fs::create_directories(fs::path(path), ec);
    return !ec || DirExists(path);
}

bool EnsureDirForFile(const std::string& filePath)
{
    size_t s = filePath.find_last_of('/');
    if (s == std::string::npos || s == 0) return true;
    return EnsureDir(filePath.substr(0, s));
}

bool RemoveFile(const std::string& path)
{
    std::error_code ec;
    fs::remove(fs::path(path), ec);
    return !ec || !FileExists(path);
}

bool RemoveDirTree(const std::string& path)
{
    if (!DirExists(path)) return true;
    std::error_code ec;
    fs::remove_all(fs::path(path), ec);
    return !ec || !DirExists(path);
}

bool RenameReplace(const std::string& from, const std::string& to)
{
    EnsureDirForFile(to);
    std::error_code ec;
    fs::rename(fs::path(from), fs::path(to), ec);
    if (!ec) return true;

    // 跨分区 rename 会失败（EXDEV）：退化成"删目标 + 重试"。
    // 移动端同一沙箱内一般不会跨分区，这条分支主要是给桌面 Linux 兜底。
    std::error_code ec2;
    fs::remove(fs::path(to), ec2);
    fs::rename(fs::path(from), fs::path(to), ec);
    return !ec;
}

bool CopyReplace(const std::string& from, const std::string& to)
{
    EnsureDirForFile(to);
    std::error_code ec;
    fs::copy_file(fs::path(from), fs::path(to), fs::copy_options::overwrite_existing, ec);
    return !ec;
}

// ---------------------------------------------------------------- 枚举
std::vector<DirEntry> ListDir(const std::string& dir, const char* pattern)
{
    std::vector<DirEntry> out;
    if (dir.empty()) return out;

    const char* pat = (pattern && *pattern) ? pattern : "*";
    const char* self = std::strrchr(pat, '/');       // 允许 "sub/*.wdf" 这种写法
    const char* mask = self ? self + 1 : pat;
    std::string base = self ? JoinPath(dir, std::string(pat, self - pat)) : dir;

    std::error_code ec;
    fs::directory_iterator it(fs::path(base), ec);
    if (ec) return out;

    for (const auto& de : it)
    {
        std::string name = de.path().filename().string();
        if (name.empty() || name == "." || name == "..") continue;

#if PLAT_HAVE_FNMATCH
        if (std::strcmp(mask, "*") != 0 && ::fnmatch(mask, name.c_str(), 0) != 0)
            continue;
#else
        (void)mask;
#endif

        DirEntry e;
        e.name  = name;
        e.isDir = de.is_directory(ec);
        e.size  = e.isDir ? 0 : static_cast<int64_t>(de.file_size(ec));
        if (ec) { ec.clear(); e.size = 0; }
        out.push_back(e);
    }

    std::sort(out.begin(), out.end(),
              [](const DirEntry& a, const DirEntry& b) { return a.name < b.name; });
    return out;
}

// ---------------------------------------------------------------- 杂项
void SleepMs(int ms) { if (ms > 0) SDL_Delay(static_cast<Uint32>(ms)); }
void SetConsoleUtf8() { /* 移动端没有控制台代码页 */ }
bool CrossProcessSupported() { return false; }
const char* Name()
{
#if PLAT_ANDROID
    return "android";
#elif PLAT_IOS
    return "ios";
#else
    return "unix";
#endif
}


// ---------------------------------------------------------------- 原生句柄
// 移动端没有 HWND 这回事：返回 nullptr，调用方（多开外壳 / 声音门控 / 窗口嵌入）
// 拿到空句柄后自然整块跳过。
void* WindowNativeHandle(void*) { return nullptr; }

} // namespace plat)

#endif // !PLAT_WINDOWS