// ===========================================================================
//  platform/android_win32_stub.cpp
//  ---------------------------------------------------------------------------
//  安卓侧的 Win32 API 落地实现（对应 platform/android_include/windows.h 的声明）。
//
//  为什么要这一层：
//    游戏源码里有 20 来个文件直接 #include <windows.h> 并用 GetFileAttributesA /
//    FindFirstFileA / CreateFileA 这类调用来摸资源目录。安卓构建时这些头被垫片
//    接管，语法过了，但链接期这些符号没有实现 —— 本文件就是补上这一块。
//
//  实现原则：
//    · 文件类 API 全部落到 POSIX（stat / opendir / open / read / rename）
//    · 窗口类 API（GetParent / IsWindow / GetForegroundWindow…）一律返回"没有窗口"，
//      因为安卓没有 Win32 窗口，游戏侧这些分支本来就走"单开、无嵌入"逻辑
//    · DPAPI（CryptProtectData）与重启管理器（Rm*）直接返回失败，
//      对应功能（存档加密、删库守护）在安卓上降级为"不启用"
//
//  只在 安卓 / iOS（GDXY2_IOS）下参与编译，PC 版一行都不受影响。
// ===========================================================================
#if defined(__ANDROID__) || defined(GDXY2_IOS)

#include <windows.h>

#include <dirent.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <sys/types.h>
#include <limits.h>
#include <unistd.h>
#include <fcntl.h>
#include <pthread.h>
#include <errno.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

#if defined(__ANDROID__)
#  include <android/log.h>
#  define STUB_LOG(...) __android_log_print(ANDROID_LOG_ERROR, "gdxy2", __VA_ARGS__)
#else
   // iOS：没有 android/log.h，直接进 stderr（Xcode 控制台可见）
#  define STUB_LOG(...) do { fprintf(stderr, "[gdxy2] " __VA_ARGS__); fprintf(stderr, "\n"); } while (0)
#endif

#include "android_crypto_core.h"   // 可移植 AES-256-GCM（DPAPI 等价实现用）

// ===========================================================================
//  内部工具
// ===========================================================================
namespace {

thread_local DWORD t_lastError = 0;

struct HObj {
    int             kind;      // 1=文件 2=目录流 3=互斥量
    int             fd;
    DIR*            dir;
    pthread_mutex_t mtx;
};

enum { HK_FILE = 1, HK_DIR = 2, HK_MUTEX = 3 };

HObj* AsObj(HANDLE h)
{
    if (!h || h == INVALID_HANDLE_VALUE) return nullptr;
    return reinterpret_cast<HObj*>(h);
}

void SetErrFromErrno()
{
    switch (errno) {
        case ENOENT:       t_lastError = 2;   break;   // ERROR_FILE_NOT_FOUND
        case EACCES:       t_lastError = 5;   break;
        case EEXIST:       t_lastError = 80;  break;   // ERROR_FILE_EXISTS
        case ENOTEMPTY:    t_lastError = 145; break;
        default:           t_lastError = 1;   break;
    }
}

// 进程私有目录（/data/data/<包名>/files）。
//
// 注意：不能用 SDL_GetPrefPath。libmain.so 里有全局对象的构造函数（GameData 的
// 静态表）在 .so 被 dlopen 的 call_constructors 阶段就会调用 GetModuleFileNameA，
// 那时 SDL 的 Java 侧还没初始化，SDL_AndroidGetInternalStoragePath 内部是空指针，
// 直接 SIGSEGV。所以这里只靠 /proc/self/cmdline 推包名，纯 native、零依赖。
const std::string& HomeDir()
{
    static std::string dir;
    if (dir.empty()) {
#if defined(GDXY2_IOS)
        // iOS 没有 /proc，$HOME 是"沙箱容器根"，系统不允许在里面新建条目。
        // 所以这里直接给可写目录 Documents/gdxy2 —— 和 ios_entry.c 设的 cwd 是同一个，
        // 所有"exe 同目录"派生出来的路径（ini / 日志 / 存档）才建得出来。
        const char* home = ::getenv("HOME");
        const std::string h = home ? std::string(home) : std::string("/tmp");
        ::mkdir((h + "/Documents").c_str(), 0775);
        dir = h + "/Documents/gdxy2";
        ::mkdir(dir.c_str(), 0775);
        ::mkdir((dir + "/data").c_str(), 0775);
        while (!dir.empty() && (dir.back() == '/' || dir.back() == '\\')) dir.pop_back();
        return dir;
#else
        std::string pkg;

        // /proc/self/cmdline 的第一段就是包名（形如 com.GGELUA.game）
        FILE* f = ::fopen("/proc/self/cmdline", "rb");
        if (f) {
            char buf[256] = {0};
            const size_t n = ::fread(buf, 1, sizeof(buf) - 1, f);
            ::fclose(f);
            if (n > 0) {
                buf[n] = 0;
                for (size_t i = 0; i < n; ++i) {
                    if (buf[i] == ':' || buf[i] == 0) break;   // 去掉 ":remote" 之类的后缀
                    pkg.push_back(buf[i]);
                }
            }
        }

        if (!pkg.empty() && pkg[0] != '/') {
            dir = "/data/data/" + pkg + "/files";
        } else {
            const char* home = ::getenv("HOME");
            dir = home ? std::string(home) : std::string("/data/local/tmp/gdxy2");
        }

        // 目录不存在就建出来（失败也不影响后面拼路径）
        ::mkdir(dir.c_str(), 0775);
        ::mkdir((dir + "/data").c_str(), 0775);

        while (!dir.empty() && (dir.back() == '/' || dir.back() == '\\')) dir.pop_back();
#endif   // GDXY2_IOS
    }
    return dir;
}

// ---- 通配符匹配（只支持 * 和 ?，够 FindFirstFileA 用）----
bool WildMatch(const char* pat, const char* name)
{
    if (!*pat) return !*name;
    if (*pat == '*') {
        for (const char* p = name; ; ++p) {
            if (WildMatch(pat + 1, p)) return true;
            if (!*p) return false;
        }
    }
    if (!*name) return false;
    if (*pat == '?' || *pat == *name) return WildMatch(pat + 1, name + 1);
    return false;
}

void FillFindData(const std::string& full, const char* name, WIN32_FIND_DATAA* fd)
{
    std::memset(fd, 0, sizeof(*fd));
    struct stat st;
    if (::stat(full.c_str(), &st) == 0) {
        fd->dwFileAttributes  = S_ISDIR(st.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
        fd->nFileSizeLow      = (DWORD)(st.st_size & 0xFFFFFFFF);
        fd->nFileSizeHigh     = (DWORD)((unsigned long long)st.st_size >> 32);
        unsigned long long t = (unsigned long long)st.st_mtime * 10000000ULL + 116444736000000000ULL;
        fd->ftLastWriteTime.dwLowDateTime  = (DWORD)(t & 0xFFFFFFFF);
        fd->ftLastWriteTime.dwHighDateTime = (DWORD)(t >> 32);
    }
    std::strncpy(fd->cFileName, name, MAX_PATH - 1);
}

// UTF-8 -> UTF-16
int Utf8ToUtf16(const char* s, int slen, wchar_t* out, int outCap)
{
    if (slen < 0) slen = (int)std::strlen(s);
    const unsigned char* p = (const unsigned char*)s;
    const unsigned char* end = p + slen;
    int n = 0;
    while (p < end) {
        unsigned cp = *p++;
        if (cp >= 0xF0)      { cp = ((cp & 0x07) << 18) | ((p[0] & 0x3F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F); p += 3; }
        else if (cp >= 0xE0) { cp = ((cp & 0x0F) << 12) | ((p[0] & 0x3F) << 6) | (p[1] & 0x3F); p += 2; }
        else if (cp >= 0xC0) { cp = ((cp & 0x1F) << 6) | (p[0] & 0x3F); p += 1; }
        if (cp > 0xFFFF) {                       // 代理对
            cp -= 0x10000;
            if (out && n + 1 < outCap) { out[n] = (wchar_t)(0xD800 + (cp >> 10)); out[n + 1] = (wchar_t)(0xDC00 + (cp & 0x3FF)); }
            n += 2;
        } else {
            if (out && n < outCap) out[n] = (wchar_t)cp;
            n += 1;
        }
    }
    return n;
}

// UTF-16 -> UTF-8
int Utf16ToUtf8(const wchar_t* s, int slen, char* out, int outCap)
{
    if (slen < 0) slen = (int)wcslen(s);
    int n = 0;
    for (int i = 0; i < slen; ++i) {
        unsigned cp = (unsigned)s[i];
        if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < slen) {
            cp = 0x10000 + ((cp - 0xD800) << 10) + ((unsigned)s[i + 1] - 0xDC00);
            ++i;
        }
        if (cp < 0x80) {
            if (out && n < outCap) out[n] = (char)cp;
            n += 1;
        } else if (cp < 0x800) {
            if (out && n + 1 < outCap) { out[n] = (char)(0xC0 | (cp >> 6)); out[n + 1] = (char)(0x80 | (cp & 0x3F)); }
            n += 2;
        } else if (cp < 0x10000) {
            if (out && n + 2 < outCap) { out[n] = (char)(0xE0 | (cp >> 12)); out[n + 1] = (char)(0x80 | ((cp >> 6) & 0x3F)); out[n + 2] = (char)(0x80 | (cp & 0x3F)); }
            n += 3;
        } else {
            if (out && n + 3 < outCap) { out[n] = (char)(0xF0 | (cp >> 18)); out[n + 1] = (char)(0x80 | ((cp >> 12) & 0x3F)); out[n + 2] = (char)(0x80 | ((cp >> 6) & 0x3F)); out[n + 3] = (char)(0x80 | (cp & 0x3F)); }
            n += 4;
        }
    }
    return n;
}

} // namespace

// ===========================================================================
//  错误码
// ===========================================================================
extern "C" DWORD GetLastError(void)                 { return t_lastError; }
extern "C" void  SetLastError(DWORD e)              { t_lastError = e; }

// ===========================================================================
//  文件 / 目录
// ===========================================================================
extern "C" DWORD GetFileAttributesA(const char* path)
{
    if (!path || !*path) { t_lastError = 3; return INVALID_FILE_ATTRIBUTES; }
    struct stat st;
    if (::stat(path, &st) != 0) { SetErrFromErrno(); return INVALID_FILE_ATTRIBUTES; }
    return S_ISDIR(st.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
}

extern "C" DWORD GetFileAttributesW(const wchar_t* path)
{
    if (!path) { t_lastError = 3; return INVALID_FILE_ATTRIBUTES; }
    char buf[1024];
    Utf16ToUtf8(path, -1, buf, sizeof(buf));
    return GetFileAttributesA(buf);
}

extern "C" BOOL SetFileAttributesA(const char*, DWORD) { return TRUE; }

extern "C" BOOL CreateDirectoryA(const char* path, void*)
{
    if (!path || !*path) { t_lastError = 3; return FALSE; }
    // 语义上 Win32 只建最后一层，这里顺手把中间层也建掉，安卓上更省事
    std::string p(path);
    for (size_t i = 1; i <= p.size(); ++i) {
        if (i == p.size() || p[i] == '/') {
            std::string sub = p.substr(0, i);
            ::mkdir(sub.c_str(), 0775);
        }
    }
    struct stat st;
    if (::stat(path, &st) == 0 && S_ISDIR(st.st_mode)) return TRUE;
    SetErrFromErrno();
    return FALSE;
}

extern "C" BOOL RemoveDirectoryA(const char* path)
{
    if (!path) return FALSE;
    if (::rmdir(path) == 0) return TRUE;
    SetErrFromErrno();
    return FALSE;
}

extern "C" BOOL DeleteFileA(const char* path)
{
    if (!path) return FALSE;
    if (::unlink(path) == 0) return TRUE;
    SetErrFromErrno();
    return FALSE;
}

extern "C" BOOL MoveFileA(const char* from, const char* to)
{
    return MoveFileExA(from, to, MOVEFILE_REPLACE_EXISTING);
}

extern "C" BOOL CopyFileA(const char* from, const char* to, BOOL failIfExists)
{
    if (!from || !to) return FALSE;
    if (failIfExists && ::access(to, F_OK) == 0) { t_lastError = 80; return FALSE; }
    FILE* fi = ::fopen(from, "rb");
    if (!fi) { SetErrFromErrno(); return FALSE; }
    FILE* fo = ::fopen(to, "wb");
    if (!fo) { ::fclose(fi); SetErrFromErrno(); return FALSE; }
    char buf[64 * 1024];
    size_t n;
    while ((n = ::fread(buf, 1, sizeof(buf), fi)) > 0) ::fwrite(buf, 1, n, fo);
    ::fclose(fi);
    ::fclose(fo);
    return TRUE;
}

extern "C" BOOL MoveFileExA(const char* from, const char* to, DWORD)
{
    if (!from || !to) return FALSE;
    if (::rename(from, to) == 0) return TRUE;
    // 跨分区时 rename 会 EXDEV，退回"复制 + 删源"
    if (errno == EXDEV && CopyFileA(from, to, FALSE)) {
        ::unlink(from);
        return TRUE;
    }
    SetErrFromErrno();
    return FALSE;
}

extern "C" BOOL GetFileAttributesExA(const char* path, int, WIN32_FILE_ATTRIBUTE_DATA* out)
{
    if (!path || !out) return FALSE;
    struct stat st;
    if (::stat(path, &st) != 0) { SetErrFromErrno(); return FALSE; }
    std::memset(out, 0, sizeof(*out));
    out->dwFileAttributes = S_ISDIR(st.st_mode) ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL;
    out->nFileSizeLow     = (DWORD)(st.st_size & 0xFFFFFFFF);
    out->nFileSizeHigh    = (DWORD)((unsigned long long)st.st_size >> 32);
    unsigned long long t = (unsigned long long)st.st_mtime * 10000000ULL + 116444736000000000ULL;
    out->ftLastWriteTime.dwLowDateTime  = (DWORD)(t & 0xFFFFFFFF);
    out->ftLastWriteTime.dwHighDateTime = (DWORD)(t >> 32);
    return TRUE;
}

// ---- 目录遍历 ----
extern "C" HANDLE FindFirstFileA(const char* pattern, WIN32_FIND_DATAA* fd)
{
    if (!pattern || !fd) return INVALID_HANDLE_VALUE;

    std::string pat(pattern);
    for (auto& c : pat) if (c == '\\') c = '/';

    std::string dirPart = ".";
    std::string namePat = pat;
    size_t slash = pat.find_last_of('/');
    if (slash != std::string::npos) {
        dirPart = pat.substr(0, slash);
        if (dirPart.empty()) dirPart = "/";
        namePat = pat.substr(slash + 1);
    }

    DIR* d = ::opendir(dirPart.c_str());
    if (!d) { SetErrFromErrno(); return INVALID_HANDLE_VALUE; }

    HObj* h = new HObj();
    h->kind = HK_DIR; h->fd = -1; h->dir = d;

    for (;;) {
        struct dirent* e = ::readdir(d);
        if (!e) { ::closedir(d); delete h; t_lastError = 2; return INVALID_HANDLE_VALUE; }
        if (e->d_name[0] == '.' && (e->d_name[1] == 0 || (e->d_name[1] == '.' && e->d_name[2] == 0))) continue;
        if (!WildMatch(namePat.c_str(), e->d_name)) continue;
        FillFindData(dirPart + "/" + e->d_name, e->d_name, fd);
        return h;
    }
}

extern "C" BOOL FindNextFileA(HANDLE handle, WIN32_FIND_DATAA* fd)
{
    HObj* h = AsObj(handle);
    if (!h || h->kind != HK_DIR || !fd) return FALSE;
    for (;;) {
        struct dirent* e = ::readdir(h->dir);
        if (!e) { t_lastError = 18; return FALSE; }   // ERROR_NO_MORE_FILES
        if (e->d_name[0] == '.' && (e->d_name[1] == 0 || (e->d_name[1] == '.' && e->d_name[2] == 0))) continue;
        FillFindData(std::string(".") + "/" + e->d_name, e->d_name, fd);
        return TRUE;
    }
}

extern "C" BOOL FindClose(HANDLE handle)
{
    HObj* h = AsObj(handle);
    if (!h) return FALSE;
    if (h->kind == HK_DIR && h->dir) ::closedir(h->dir);
    if (h->kind == HK_FILE && h->fd >= 0) ::close(h->fd);
    delete h;
    return TRUE;
}

// ---- 低层句柄 ----
extern "C" HANDLE CreateFileA(const char* path, DWORD access, DWORD, SECURITY_ATTRIBUTES*,
                              DWORD disposition, DWORD, HANDLE)
{
    if (!path) return INVALID_HANDLE_VALUE;

    int flags = 0;
    const bool wantWrite = (access & (GENERIC_WRITE | 0x00010000 /*DELETE*/)) != 0;

    switch (disposition) {
        case OPEN_EXISTING: flags = wantWrite ? O_RDWR : O_RDONLY; break;
        case CREATE_ALWAYS: flags = O_CREAT | O_TRUNC | O_RDWR;     break;
        case CREATE_NEW:    flags = O_CREAT | O_EXCL  | O_RDWR;     break;
        default:            flags = O_CREAT | O_RDWR;               break;
    }

    int fd = ::open(path, flags, 0664);
    if (fd < 0) { SetErrFromErrno(); return INVALID_HANDLE_VALUE; }

    HObj* h = new HObj();
    h->kind = HK_FILE; h->fd = fd; h->dir = nullptr;
    return h;
}

extern "C" BOOL ReadFile(HANDLE handle, void* buf, DWORD toRead, DWORD* readOut, OVERLAPPED*)
{
    HObj* h = AsObj(handle);
    if (!h || h->kind != HK_FILE) return FALSE;
    ssize_t n = ::read(h->fd, buf, toRead);
    if (n < 0) { SetErrFromErrno(); return FALSE; }
    if (readOut) *readOut = (DWORD)n;
    return TRUE;
}

extern "C" BOOL WriteFile(HANDLE handle, const void* buf, DWORD toWrite, DWORD* wroteOut, OVERLAPPED*)
{
    HObj* h = AsObj(handle);
    if (!h || h->kind != HK_FILE) return FALSE;
    ssize_t n = ::write(h->fd, buf, toWrite);
    if (n < 0) { SetErrFromErrno(); return FALSE; }
    if (wroteOut) *wroteOut = (DWORD)n;
    return TRUE;
}

extern "C" BOOL SetFilePointerEx(HANDLE handle, LONGLONG move, LONGLONG* newPos, DWORD method)
{
    HObj* h = AsObj(handle);
    if (!h || h->kind != HK_FILE) return FALSE;
    int whence = (method == FILE_BEGIN) ? SEEK_SET : (method == FILE_END ? SEEK_END : SEEK_CUR);
    off_t r = ::lseek(h->fd, (off_t)move, whence);
    if (r < 0) { SetErrFromErrno(); return FALSE; }
    if (newPos) *newPos = (LONGLONG)r;
    return TRUE;
}

extern "C" BOOL GetFileSizeEx(HANDLE handle, LONGLONG* size)
{
    HObj* h = AsObj(handle);
    if (!h || h->kind != HK_FILE || !size) return FALSE;
    struct stat st;
    if (::fstat(h->fd, &st) != 0) { SetErrFromErrno(); return FALSE; }
    *size = (LONGLONG)st.st_size;
    return TRUE;
}

extern "C" BOOL SetEndOfFile(HANDLE handle)
{
    HObj* h = AsObj(handle);
    if (!h || h->kind != HK_FILE) return FALSE;
    off_t cur = ::lseek(h->fd, 0, SEEK_CUR);
    return ::ftruncate(h->fd, cur) == 0;
}

extern "C" BOOL CloseHandle(HANDLE handle)
{
    HObj* h = AsObj(handle);
    if (!h) return FALSE;
    if (h->kind == HK_FILE && h->fd >= 0) ::close(h->fd);
    if (h->kind == HK_DIR && h->dir) ::closedir(h->dir);
    if (h->kind == HK_MUTEX) { ::flock(h->fd, LOCK_UN); ::close(h->fd); pthread_mutex_destroy(&h->mtx); }
    delete h;
    return TRUE;
}

// ---- 互斥量（单实例守护用：靠文件锁实现"已存在"语义）----
extern "C" HANDLE CreateMutexA(SECURITY_ATTRIBUTES*, BOOL, const char* name)
{
    HObj* h = new HObj();
    h->kind = HK_MUTEX; h->dir = nullptr;
    pthread_mutex_init(&h->mtx, nullptr);

    std::string path = HomeDir() + "/.lock_";
    if (name) for (const char* p = name; *p; ++p) path += (*p == '/' || *p == '\\' || *p == ':') ? '_' : *p;
    else      path += "default";

    h->fd = ::open(path.c_str(), O_CREAT | O_RDWR, 0664);
    if (h->fd >= 0 && ::flock(h->fd, LOCK_EX | LOCK_NB) != 0) {
        t_lastError = ERROR_ALREADY_EXISTS;      // 已有实例持锁
    }
    return h;
}

extern "C" BOOL ReleaseMutex(HANDLE handle)
{
    HObj* h = AsObj(handle);
    if (!h || h->kind != HK_MUTEX) return FALSE;
    if (h->fd >= 0) ::flock(h->fd, LOCK_UN);
    return TRUE;
}

DWORD WaitForSingleObject(HANDLE handle, DWORD)
{
    HObj* h = AsObj(handle);
    if (!h) return WAIT_OBJECT_0;
    if (h->kind == HK_MUTEX) {
        if (pthread_mutex_trylock(&h->mtx) == 0) return WAIT_OBJECT_0;
        pthread_mutex_lock(&h->mtx);
    }
    return WAIT_OBJECT_0;
}

// ===========================================================================
//  进程 / 模块 / 环境
// ===========================================================================
extern "C" DWORD GetCurrentProcessId(void) { return (DWORD)::getpid(); }
extern "C" HANDLE GetCurrentProcess(void)  { return (HANDLE)(long long)-1; }
extern "C" void  Sleep(DWORD ms)           { ::usleep((useconds_t)ms * 1000); }

extern "C" DWORD GetTickCount(void)
{
    struct timespec ts;
    ::clock_gettime(CLOCK_MONOTONIC, &ts);
    return (DWORD)((unsigned long long)ts.tv_sec * 1000ULL + ts.tv_nsec / 1000000ULL);
}

extern "C" ULONGLONG GetTickCount64(void)
{
    struct timespec ts;
    ::clock_gettime(CLOCK_MONOTONIC, &ts);
    return (ULONGLONG)ts.tv_sec * 1000ULL + (ULONGLONG)(ts.tv_nsec / 1000000ULL);
}

extern "C" BOOL QueryPerformanceCounter(long long* out)
{
    struct timespec ts;
    ::clock_gettime(CLOCK_MONOTONIC, &ts);
    if (out) *out = (long long)ts.tv_sec * 1000000000LL + ts.tv_nsec;
    return TRUE;
}

extern "C" BOOL QueryPerformanceFrequency(long long* out)
{
    if (out) *out = 1000000000LL;
    return TRUE;
}

extern "C" DWORD GetModuleFileNameA(HMODULE, char* buf, DWORD size)
{
    // 安卓没有 exe。这里给一个"看着像 exe"的绝对路径：
    // 游戏里所有 "取 exe 所在目录" 的地方都会因此拿到进程私有目录，
    // 于是 config / 日志 / 存档都落在 /data/user/0/<pkg>/files/... 下，可写。
    std::string p = HomeDir() + "/gdxy2.exe";
    if (!buf || size == 0) return (DWORD)p.size();
    std::strncpy(buf, p.c_str(), size - 1);
    buf[size - 1] = 0;
    return (DWORD)std::strlen(buf);
}

extern "C" DWORD GetModuleFileNameW(HMODULE, wchar_t* buf, DWORD size)
{
    char tmp[1024];
    GetModuleFileNameA(nullptr, tmp, sizeof(tmp));
    return (DWORD)Utf8ToUtf16(tmp, -1, buf, (int)size);
}

// 安卓没有可加载的 DLL：openh 桥接已经走空实现，这里返回 NULL 即可
extern "C" HMODULE LoadLibraryA(const char*)        { return nullptr; }
extern "C" FARPROC GetProcAddress(HMODULE, const char*) { return nullptr; }
extern "C" BOOL    FreeLibrary(HMODULE)             { return TRUE; }

extern "C" DWORD GetShortPathNameA(const char* in, char* out, DWORD size)
{
    if (!in) return 0;
    if (!out || size == 0) return (DWORD)std::strlen(in) + 1;
    std::strncpy(out, in, size - 1);
    out[size - 1] = 0;
    return (DWORD)std::strlen(out);
}

extern "C" DWORD GetFullPathNameA(const char* in, DWORD size, char* out, char**)
{
    if (!in) return 0;
    char resolved[PATH_MAX];
    if (!::realpath(in, resolved)) {
        std::strncpy(resolved, in, sizeof(resolved) - 1);
        resolved[sizeof(resolved) - 1] = 0;
    }
    if (!out || size == 0) return (DWORD)std::strlen(resolved) + 1;
    std::strncpy(out, resolved, size - 1);
    out[size - 1] = 0;
    return (DWORD)std::strlen(out);
}

extern "C" BOOL SetCurrentDirectoryA(const char* path)
{
    return (path && ::chdir(path) == 0) ? TRUE : FALSE;
}

extern "C" DWORD GetCurrentDirectoryA(DWORD size, char* buf)
{
    char tmp[1024];
    if (!::getcwd(tmp, sizeof(tmp))) return 0;
    if (!buf || size == 0) return (DWORD)std::strlen(tmp) + 1;
    std::strncpy(buf, tmp, size - 1);
    buf[size - 1] = 0;
    return (DWORD)std::strlen(buf);
}

extern "C" DWORD GetEnvironmentVariableA(const char* name, char* buf, DWORD size)
{
    if (!name) return 0;
    const char* v = ::getenv(name);
    if (!v) return 0;
    if (!buf || size == 0) return (DWORD)std::strlen(v) + 1;
    std::strncpy(buf, v, size - 1);
    buf[size - 1] = 0;
    return (DWORD)std::strlen(buf);
}

extern "C" BOOL SetEnvironmentVariableA(const char* name, const char* value)
{
    if (!name) return FALSE;
    return ::setenv(name, value ? value : "", 1) == 0 ? TRUE : FALSE;
}

// ===========================================================================
//  字符集转换（全工程内部统一 UTF-8，CP_ACP 也按 UTF-8 处理）
// ===========================================================================
extern "C" int MultiByteToWideChar(UINT, DWORD, const char* src, int srcLen, wchar_t* dst, int dstCap)
{
    if (!src) return 0;
    return Utf8ToUtf16(src, srcLen, dst, dstCap);
}

extern "C" int WideCharToMultiByte(UINT, DWORD, const wchar_t* src, int srcLen,
                                   char* dst, int dstCap, const char*, BOOL*)
{
    if (!src) return 0;
    return Utf16ToUtf8(src, srcLen, dst, dstCap);
}

// ===========================================================================
//  窗口（安卓无 Win32 窗口，一律"没有"）
// ===========================================================================
extern "C" HWND GetParent(HWND)              { return nullptr; }
extern "C" BOOL IsWindow(HWND)               { return FALSE; }
extern "C" BOOL IsIconic(HWND)               { return FALSE; }
extern "C" BOOL IsWindowVisible(HWND)        { return FALSE; }
extern "C" HWND GetForegroundWindow(void)    { return nullptr; }
extern "C" HWND GetActiveWindow(void)        { return nullptr; }
extern "C" HWND GetAncestor(HWND, UINT)      { return nullptr; }

extern "C" int  MessageBoxA(HWND, const char* text, const char* caption, UINT)
{
    STUB_LOG("%s: %s", caption ? caption : "", text ? text : "");
    return 1;
}

extern "C" int  MessageBoxW(HWND, const wchar_t* text, const wchar_t* caption, UINT)
{
    char t[1024] = {0}, c[256] = {0};
    if (text)    Utf16ToUtf8(text, -1, t, sizeof(t));
    if (caption) Utf16ToUtf8(caption, -1, c, sizeof(c));
    return MessageBoxA(nullptr, t, c, 0);
}

extern "C" void OutputDebugStringA(const char* s)
{
    if (s) STUB_LOG("%s", s);
}

extern "C" BOOL SetConsoleOutputCP(UINT) { return TRUE; }
extern "C" BOOL SetConsoleCP(UINT)       { return TRUE; }

extern "C" LPTOP_LEVEL_EXCEPTION_FILTER SetUnhandledExceptionFilter(LPTOP_LEVEL_EXCEPTION_FILTER)
{
    return nullptr;   // 安卓用 NDK 自己的崩溃捕获，不接这个
}

// ===========================================================================
//  时间
// ===========================================================================
extern "C" void GetSystemTimeAsFileTime(FILETIME* ft)
{
    if (!ft) return;
    struct timespec ts;
    ::clock_gettime(CLOCK_REALTIME, &ts);
    unsigned long long t = ((unsigned long long)ts.tv_sec + 11644473600ULL) * 10000000ULL
                         + (unsigned long long)(ts.tv_nsec / 100);
    ft->dwLowDateTime  = (DWORD)(t & 0xFFFFFFFF);
    ft->dwHighDateTime = (DWORD)(t >> 32);
}

void GetLocalTime(SYSTEMTIME* st)
{
    if (!st) return;
    time_t now = ::time(nullptr);
    struct tm tmv;
    ::localtime_r(&now, &tmv);
    st->wYear         = (WORD)(tmv.tm_year + 1900);
    st->wMonth        = (WORD)(tmv.tm_mon + 1);
    st->wDayOfWeek    = (WORD)tmv.tm_wday;
    st->wDay          = (WORD)tmv.tm_mday;
    st->wHour         = (WORD)tmv.tm_hour;
    st->wMinute       = (WORD)tmv.tm_min;
    st->wSecond       = (WORD)tmv.tm_sec;
    st->wMilliseconds = 0;
}

// ===========================================================================
//  内存统计
// ===========================================================================
extern "C" BOOL GetProcessMemoryInfo(HANDLE, PPROCESS_MEMORY_COUNTERS out, DWORD)
{
    if (!out) return FALSE;
    std::memset(out, 0, sizeof(*out));
    out->cb = sizeof(*out);
    FILE* f = ::fopen("/proc/self/statm", "r");
    if (!f) return TRUE;
    unsigned long size = 0, resident = 0;
    if (::fscanf(f, "%lu %lu", &size, &resident) == 2) {
        const size_t page = 4096;
        out->WorkingSetSize     = resident * page;
        out->PeakWorkingSetSize = resident * page;
        out->PagefileUsage      = size * page;
    }
    ::fclose(f);
    return TRUE;
}

// ===========================================================================
//  DPAPI：安卓没有 Windows 的用户级加密，这里用「本机密钥 + AES-256-GCM」等价实现
//    密钥：<私有目录>/dpapi.key（32 字节随机，0600），一机一密、不可迁移
//    封装："GDX1"(4) | nonce(12) | tag(16) | 密文
//  语义与 Windows 一致：CryptProtectData 出来的 blob 只能在本机解开，
//  换设备/换 user 解不开，上层逻辑（存档签名、vault）无需改动。
// ===========================================================================
namespace {

const char kDpapiMagic[4] = { 'G', 'D', 'X', '1' };

bool RandBytes(uint8_t* p, size_t n)
{
    FILE* f = ::fopen("/dev/urandom", "rb");
    if (!f) return false;
    const size_t got = ::fread(p, 1, n, f);
    ::fclose(f);
    return got == n;
}

bool LoadOrCreateDpapiKey(uint8_t key[32])
{
    const std::string path = HomeDir() + "/dpapi.key";

    FILE* f = ::fopen(path.c_str(), "rb");
    if (f) {
        const size_t n = ::fread(key, 1, 32, f);
        ::fclose(f);
        if (n == 32) return true;
    }

    if (!RandBytes(key, 32)) return false;

    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) return false;
    const ssize_t w = ::write(fd, key, 32);
    ::close(fd);
    return w == 32;
}

bool DpapiSeal(const uint8_t* in, size_t n, uint8_t** out, size_t* outLen)
{
    uint8_t key[32];
    if (!LoadOrCreateDpapiKey(key)) return false;

    const size_t total = 4 + 12 + 16 + n;
    uint8_t* buf = (uint8_t*)::malloc(total);
    if (!buf) return false;

    std::memcpy(buf, kDpapiMagic, 4);
    if (!RandBytes(buf + 4, 12) || !in) { ::free(buf); return false; }

    uint8_t tag[16] = {0};
    if (!acrypto::gcm_crypt(key, 32, buf + 4, 12, nullptr, 0, in, (int)n, buf + 32, tag, true))
    {
        ::free(buf);
        return false;
    }
    std::memcpy(buf + 16, tag, 16);

    *out = buf;
    *outLen = total;
    return true;
}

bool DpapiOpen(const uint8_t* in, size_t n, uint8_t** out, size_t* outLen)
{
    if (!in || n < 32 || std::memcmp(in, kDpapiMagic, 4) != 0) return false;

    uint8_t key[32];
    if (!LoadOrCreateDpapiKey(key)) return false;

    const size_t ctLen = n - 32;
    uint8_t* buf = (uint8_t*)::malloc(ctLen ? ctLen : 1);
    if (!buf) return false;

    uint8_t tag[16];
    std::memcpy(tag, in + 16, 16);
    if (!acrypto::gcm_crypt(key, 32, in + 4, 12, nullptr, 0, in + 32, (int)ctLen, buf, tag, false))
    {
        ::free(buf);
        return false;
    }

    *out = buf;
    *outLen = ctLen;
    return true;
}

} // namespace

extern "C" BOOL CryptProtectData(DATA_BLOB* pIn, const wchar_t*, DATA_BLOB*, void*, void*, DWORD, DATA_BLOB* pOut)
{
    if (!pIn || !pOut) { t_lastError = 87; return FALSE; }   // ERROR_INVALID_PARAMETER

    uint8_t* b = nullptr;
    size_t   n = 0;
    if (!DpapiSeal(pIn->pbData, pIn->cbData, &b, &n)) { t_lastError = 50; return FALSE; }

    pOut->pbData = b;
    pOut->cbData = (DWORD)n;
    return TRUE;
}

extern "C" BOOL CryptUnprotectData(DATA_BLOB* pIn, wchar_t** descr, DATA_BLOB*, void*, void*, DWORD, DATA_BLOB* pOut)
{
    if (descr) *descr = nullptr;                              // 调用方 free 它，这里不给
    if (!pIn || !pOut) { t_lastError = 87; return FALSE; }

    uint8_t* b = nullptr;
    size_t   n = 0;
    if (!DpapiOpen(pIn->pbData, pIn->cbData, &b, &n)) { t_lastError = 50; return FALSE; }

    pOut->pbData = b;
    pOut->cbData = (DWORD)n;
    return TRUE;
}

extern "C" void LocalFree(void* p) { ::free(p); }

extern "C" DWORD RmStartSession(DWORD*, DWORD, wchar_t*)  { return 50; }
extern "C" DWORD RmRegisterResources(DWORD, UINT, const wchar_t**, UINT, void*, UINT, const wchar_t**) { return 50; }
extern "C" DWORD RmEndSession(DWORD)                      { return 50; }
extern "C" DWORD RmGetList(DWORD, UINT* n, UINT*, void*, DWORD*) { if (n) *n = 0; return 50; }

#endif // __ANDROID__