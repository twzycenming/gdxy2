// ============================================================================
//  platform_win32.cpp —— 平台抽象层的 Windows 实现
//
//  这一份是"把现有代码里的 Win32 调用原样搬进来"，行为与改动前逐字等价：
//    GetModuleFileNameA / GetFileAttributesA / FindFirstFileA / MoveFileExA ...
//  所以接进 PC 版之后，功能与日志表现不会有任何变化。
//
//  只有 PLAT_WINDOWS 为真时才参与编译，Android/iOS 构建时会自动被 CMake 排除。
// ============================================================================
#include "platform.h"

#if PLAT_WINDOWS

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <SDL2/SDL_syswm.h>   // 取 HWND（多开外壳 / 声音门控用）

#include <algorithm>
#include <cstring>

namespace plat {
namespace {

// UTF-8 -> 窄字符串（CP_ACP，中文系统即 GBK），与 utils.cpp 的 Utf8ToGbk 同源，
// 但这里自己实现一份：平台层不依赖上层 utils，避免反向依赖。
std::string Utf8ToAcp(const std::string& utf8)
{
    if (utf8.empty()) return utf8;
    int wlen = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), (int)utf8.size(), nullptr, 0);
    if (wlen <= 0) return utf8;
    std::wstring w(static_cast<size_t>(wlen), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), (int)utf8.size(), &w[0], wlen);

    int alen = WideCharToMultiByte(CP_ACP, 0, w.c_str(), wlen, nullptr, 0, nullptr, nullptr);
    if (alen <= 0) return utf8;
    std::string out(static_cast<size_t>(alen), '\0');
    WideCharToMultiByte(CP_ACP, 0, w.c_str(), wlen, &out[0], alen, nullptr, nullptr);
    return out;
}

// CP_ACP -> UTF-8
std::string AcpToUtf8(const char* acp)
{
    if (!acp || !*acp) return {};
    int wlen = MultiByteToWideChar(CP_ACP, 0, acp, -1, nullptr, 0);
    if (wlen <= 0) return {};
    std::wstring w(static_cast<size_t>(wlen), L'\0');
    MultiByteToWideChar(CP_ACP, 0, acp, -1, &w[0], wlen);

    int ulen = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (ulen <= 0) return {};
    std::string out(static_cast<size_t>(ulen), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, &out[0], ulen, nullptr, nullptr);
    while (!out.empty() && out.back() == '\0') out.pop_back();
    return out;
}

// 统一成 '/' 分隔并以 '/' 结尾
std::string ToSlashDir(std::string p)
{
    for (char& c : p) if (c == '\\') c = '/';
    if (!p.empty() && p.back() != '/') p += '/';
    return p;
}

// 把 "a/b/" + "c" 拼成 "a/b/c"（不产生 "//"）
std::string JoinPath(const std::string& dir, const std::string& rel)
{
    if (dir.empty()) return rel;
    if (rel.empty()) return dir;
    if (dir.back() == '/' || dir.back() == '\\') return dir + rel;
    return dir + "/" + rel;
}

} // namespace

// ---------------------------------------------------------------- 编码
std::string ToNative(const std::string& utf8) { return Utf8ToAcp(utf8); }
std::string FromNative(const char* native)    { return AcpToUtf8(native); }

// ---------------------------------------------------------------- 目录
std::string BaseDir()
{
    char buf[MAX_PATH] = {0};
    DWORD n = GetModuleFileNameA(nullptr, buf, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return "./";

    std::string full(buf, n);
    for (char& c : full) if (c == '\\') c = '/';
    size_t slash = full.find_last_of('/');
    if (slash == std::string::npos) return "./";
    return full.substr(0, slash + 1);
}

// 桌面端返回空串：现有代码里 "assets/data"、"data/game.db" 是相对【工作目录】的，
// 空串拼接后结果与改动前完全一致。要改成"exe 同级目录"时，改这一行即可。
std::string PrefDir() { return std::string(); }

std::string TempDir()
{
    char buf[MAX_PATH] = {0};
    DWORD n = GetTempPathA(MAX_PATH, buf);
    if (n == 0 || n >= MAX_PATH) return BaseDir();
    return ToSlashDir(std::string(buf, n));
}

// ---------------------------------------------------------------- 查询
bool FileExists(const std::string& path)
{
    DWORD a = GetFileAttributesA(ToNative(path).c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

bool DirExists(const std::string& path)
{
    if (path.empty()) return false;
    DWORD a = GetFileAttributesA(ToNative(path).c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

static bool StatRaw(const std::string& path, WIN32_FILE_ATTRIBUTE_DATA& out)
{
    return GetFileAttributesExA(ToNative(path).c_str(), GetFileExInfoStandard, &out) != 0;
}

int64_t FileSize(const std::string& path)
{
    WIN32_FILE_ATTRIBUTE_DATA d;
    if (!StatRaw(path, d)) return -1;
    if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return -1;
    return (static_cast<int64_t>(d.nFileSizeHigh) << 32) | d.nFileSizeLow;
}

int64_t FileMTime(const std::string& path)
{
    WIN32_FILE_ATTRIBUTE_DATA d;
    if (!StatRaw(path, d)) return 0;
    ULARGE_INTEGER t;
    t.LowPart  = d.ftLastWriteTime.dwLowDateTime;
    t.HighPart = d.ftLastWriteTime.dwHighDateTime;
    const uint64_t kEpochDiff = 116444736000000000ULL;   // 1601 -> 1970，单位 100ns
    uint64_t v = t.QuadPart;
    if (v < kEpochDiff) return 0;
    return static_cast<int64_t>((v - kEpochDiff) / 10000000ULL);
}

// ---------------------------------------------------------------- 修改
bool EnsureDir(const std::string& path)
{
    if (path.empty()) return false;
    if (DirExists(path)) return true;

    std::string native = ToNative(path);
    for (char& c : native) if (c == '/') c = '\\';

    // 逐级建：D:\a\b\c 依次建 D:\a、D:\a\b、D:\a\b\c
    std::string cur;
    size_t i = 0;
    if (native.size() >= 2 && native[1] == ':') {          // 盘符
        cur = native.substr(0, 2);
        i = 2;
    } else if (native.size() >= 2 && native[0] == '\\' && native[1] == '\\') {
        // UNC 路径：跳过 \\server\share 两段
        size_t p = native.find('\\', 2);
        if (p != std::string::npos) p = native.find('\\', p + 1);
        if (p == std::string::npos) return false;
        cur = native.substr(0, p);
        i = p;
    }
    for (; i < native.size(); ++i) {
        if (native[i] == '\\' || native[i] == '/') {
            if (!cur.empty() && cur.back() != ':') CreateDirectoryA(cur.c_str(), nullptr);
        }
        cur += native[i];
    }
    if (!cur.empty()) CreateDirectoryA(cur.c_str(), nullptr);

    return DirExists(path);
}

bool EnsureDirForFile(const std::string& filePath)
{
    size_t s = filePath.find_last_of("/\\");
    if (s == std::string::npos || s == 0) return true;
    return EnsureDir(filePath.substr(0, s));
}

bool RemoveFile(const std::string& path)
{
    if (!FileExists(path)) return true;
    return DeleteFileA(ToNative(path).c_str()) != 0;
}

bool RemoveDirTree(const std::string& path)
{
    if (!DirExists(path)) return true;

    std::vector<DirEntry> items = ListDir(path, nullptr);
    for (const DirEntry& e : items)
    {
        std::string child = JoinPath(path, e.name);
        if (e.isDir) { if (!RemoveDirTree(child)) return false; }
        else         { if (!RemoveFile(child))  return false; }
    }
    return RemoveDirectoryA(ToNative(path).c_str()) != 0;
}

bool RenameReplace(const std::string& from, const std::string& to)
{
    return MoveFileExA(ToNative(from).c_str(), ToNative(to).c_str(),
                       MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}

bool CopyReplace(const std::string& from, const std::string& to)
{
    EnsureDirForFile(to);
    return CopyFileA(ToNative(from).c_str(), ToNative(to).c_str(), FALSE) != 0;
}

// ---------------------------------------------------------------- 枚举
std::vector<DirEntry> ListDir(const std::string& dir, const char* pattern)
{
    std::vector<DirEntry> out;
    if (dir.empty()) return out;

    std::string pat = (pattern && *pattern) ? pattern : "*";
    std::string full = JoinPath(dir, pat);
    for (char& c : full) if (c == '/') c = '\\';

    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(ToNative(full).c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return out;

    do {
        if (std::strcmp(fd.cFileName, ".") == 0 || std::strcmp(fd.cFileName, "..") == 0)
            continue;
        DirEntry e;
        e.name  = FromNative(fd.cFileName);
        e.isDir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        e.size  = e.isDir ? 0
                          : ((static_cast<int64_t>(fd.nFileSizeHigh) << 32) | fd.nFileSizeLow);
        out.push_back(e);
    } while (FindNextFileA(h, &fd));
    FindClose(h);

    std::sort(out.begin(), out.end(),
              [](const DirEntry& a, const DirEntry& b) { return a.name < b.name; });
    return out;
}

// ---------------------------------------------------------------- 杂项
void SleepMs(int ms) { if (ms > 0) Sleep(static_cast<DWORD>(ms)); }
void SetConsoleUtf8() { SetConsoleOutputCP(CP_UTF8); }
bool CrossProcessSupported() { return true; }
const char* Name() { return "windows"; }

// ---------------------------------------------------------------- 原生句柄
void* WindowNativeHandle(void* sdlWindow)
{
    if (!sdlWindow) return nullptr;
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (SDL_GetWindowWMInfo(static_cast<SDL_Window*>(sdlWindow), &info) &&
        info.subsystem == SDL_SYSWM_WINDOWS)
        return (void*)info.info.win.window;
    return nullptr;
}

} // namespace plat

#endif // PLAT_WINDOWS