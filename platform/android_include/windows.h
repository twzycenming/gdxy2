// ===========================================================================
//  platform/android_include/windows.h
//  ---------------------------------------------------------------------------
//  安卓编译用的 Win32 垫片（shim）。
//
//  目的只有一个：让原本写死 #include <windows.h> 的游戏源码在 NDK clang 下能
//  编过，并且 Android 实现走 POSIX，不依赖任何 Windows 特性。
//
//  编译方式：-Iplatform/android_include 放在所有 -I 之前，于是
//  <windows.h> / <psapi.h> 等技术上命中的是本目录里的假头，而不是系统头。
//
//  !! 只声明"够用"的东西，不实现行为 !!  —— 真正的行为在 platform_posix.cpp 里。
// ===========================================================================
#pragma once

#include <stddef.h>   // size_t
#include <stdint.h>
#include <time.h>
#include <wchar.h>
#include <wctype.h>
typedef long NTSTATUS;

// ---- 基础类型 ----
typedef unsigned char      BYTE;
typedef unsigned short     WORD;
typedef unsigned long      DWORD;
typedef int                INT;
typedef int                BOOL;
typedef unsigned int       UINT;
typedef long               LONG;
typedef unsigned long      ULONG;
typedef long long          LONGLONG;
typedef unsigned long long ULONGLONG;
typedef char               CHAR;
typedef wchar_t            WCHAR;
typedef void*              HANDLE;
typedef void*              HWND;
typedef void*              HINSTANCE;
typedef void*              HMODULE;
typedef void*              HKEY;
typedef void*              HDC;
typedef void*              HBITMAP;
typedef void*              HICON;
typedef void*              HMENU;
typedef void*              HBRUSH;
typedef void*              HFONT;
typedef char*              LPSTR;
typedef const char*        LPCSTR;
typedef unsigned char*     LPBYTE;
typedef wchar_t*           LPWSTR;
typedef const wchar_t*     LPCWSTR;
typedef void*              LPVOID;
typedef const void*        LPCVOID;
typedef DWORD*             LPDWORD;
typedef LONG*              LPLONG;
typedef unsigned short*    LPWORD;
typedef int                INT_PTR;
typedef unsigned int       UINT_PTR;
typedef long long          LONG_PTR;
typedef void*              FARPROC;
typedef DWORD              COLORREF;
typedef DWORD              ACCESS_MASK;
typedef short              SHORT;
typedef unsigned long long ULONG_PTR;

// ---- 常量 ----
#define TRUE  1
#define FALSE 0
#define MAX_PATH 260
#define INVALID_HANDLE_VALUE ((HANDLE)(long long)-1)
#define INVALID_FILE_ATTRIBUTES ((DWORD)-1)
#define INVALID_SOCKET (~(unsigned int)0)
#define CP_UTF8 65001
#define CP_ACP  0
#define MB_OK 0x0
#define MB_ICONINFORMATION 0x40
#define MB_ICONERROR 0x10
#define FILE_ATTRIBUTE_DIRECTORY 0x10
#define FILE_ATTRIBUTE_NORMAL 0x80
#define MOVEFILE_REPLACE_EXISTING 0x1
#define ES_CONTINUOUS 0x80000000
#define ES_SYSTEM_REQUIRED 0x1
#define ES_DISPLAY_REQUIRED 0x2
#define GENERIC_READ 0x80000000
#define GENERIC_WRITE 0x40000000
#define OPEN_EXISTING 3
#define CREATE_ALWAYS 2
#define FILE_SHARE_READ 0x1
#define FILE_SHARE_WRITE 0x2
#define FILE_BEGIN 0
#define FILE_CURRENT 1
#define FILE_END 2
#define WAIT_OBJECT_0 0
#define INFINITE 0xFFFFFFFF
#define SW_SHOW 5
#define SW_HIDE 0
#define HWND_TOPMOST ((HWND)-1)
#define GWL_EXSTYLE (-20)
#define WS_EX_LAYERED 0x80000
#define LWA_ALPHA 0x2

// ---- 结构体（只保证 sizeof/字段编译通过）----
struct OVERLAPPED { ULONG_PTR Internal; ULONG_PTR InternalHigh; DWORD Offset; DWORD OffsetHigh; HANDLE hEvent; };
struct SECURITY_ATTRIBUTES { DWORD nLength; LPVOID lpSecurityDescriptor; BOOL bInheritHandle; };
struct FILETIME { DWORD dwLowDateTime; DWORD dwHighDateTime; };
struct SYSTEMTIME { WORD wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds; };
struct WIN32_FIND_DATAA {
    DWORD dwFileAttributes;
    FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime;
    DWORD nFileSizeHigh, nFileSizeLow, dwReserved0, dwReserved1;
    CHAR  cFileName[MAX_PATH];
    CHAR  cAlternateFileName[14];
};
struct WIN32_FIND_DATAW {
    DWORD dwFileAttributes;
    FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime;
    DWORD nFileSizeHigh, nFileSizeLow, dwReserved0, dwReserved1;
    WCHAR cFileName[MAX_PATH];
    WCHAR cAlternateFileName[14];
};
typedef WIN32_FIND_DATAA WIN32_FIND_DATA;
struct RECT { LONG left, top, right, bottom; };
struct POINT { LONG x, y; };
struct PROCESSENTRY32 { DWORD dwSize; DWORD cntUsage; DWORD th32ProcessID; ULONG_PTR th32DefaultHeapID; DWORD th32ModuleID; DWORD cntThreads; DWORD th32ParentProcessID; LONG pcPriClassBase; DWORD dwFlags; CHAR szExeFile[MAX_PATH]; };

// ---- 函数（安卓下一律返回失败/空，真正需要的在 platform_posix.cpp 里另写）----
#ifdef __cplusplus
extern "C" {
#endif
DWORD GetFileAttributesA(const char*);
DWORD GetFileAttributesW(const wchar_t*);
BOOL  SetFileAttributesA(const char*, DWORD);
BOOL  CreateDirectoryA(const char*, void*);
BOOL  RemoveDirectoryA(const char*);
BOOL  DeleteFileA(const char*);
BOOL  MoveFileA(const char*, const char*);
BOOL  CopyFileA(const char*, const char*, BOOL);
HANDLE FindFirstFileA(const char*, WIN32_FIND_DATAA*);
BOOL  FindNextFileA(HANDLE, WIN32_FIND_DATAA*);
BOOL  FindClose(HANDLE);
DWORD GetLastError(void);
void  SetLastError(DWORD);
int   MultiByteToWideChar(UINT, DWORD, const char*, int, wchar_t*, int);
int   WideCharToMultiByte(UINT, DWORD, const wchar_t*, int, char*, int, const char*, BOOL*);
int   MessageBoxA(HWND, const char*, const char*, UINT);
int   MessageBoxW(HWND, const wchar_t*, const wchar_t*, UINT);
void  OutputDebugStringA(const char*);
DWORD GetTickCount(void);
ULONGLONG GetTickCount64(void);
void  Sleep(DWORD);
BOOL  QueryPerformanceCounter(long long*);
BOOL  QueryPerformanceFrequency(long long*);
DWORD GetCurrentProcessId(void);
HANDLE GetCurrentProcess(void);
DWORD GetModuleFileNameA(HMODULE, char*, DWORD);
DWORD GetModuleFileNameW(HMODULE, wchar_t*, DWORD);
HMODULE LoadLibraryA(const char*);
FARPROC GetProcAddress(HMODULE, const char*);
BOOL  FreeLibrary(HMODULE);
DWORD GetShortPathNameA(const char*, char*, DWORD);
DWORD GetFullPathNameA(const char*, DWORD, char*, char**);
BOOL  SetCurrentDirectoryA(const char*);
DWORD GetCurrentDirectoryA(DWORD, char*);
HANDLE CreateFileA(const char*, DWORD, DWORD, SECURITY_ATTRIBUTES*, DWORD, DWORD, HANDLE);
BOOL  ReadFile(HANDLE, void*, DWORD, DWORD*, OVERLAPPED*);
BOOL  WriteFile(HANDLE, const void*, DWORD, DWORD*, OVERLAPPED*);
BOOL  CloseHandle(HANDLE);
BOOL  SetFilePointerEx(HANDLE, LONGLONG, LONGLONG*, DWORD);
BOOL  GetFileSizeEx(HANDLE, LONGLONG*);
BOOL  SetEndOfFile(HANDLE);
DWORD GetEnvironmentVariableA(const char*, char*, DWORD);
BOOL  SetEnvironmentVariableA(const char*, const char*);
#ifdef __cplusplus
}
#endif

// ===========================================================================
//  第二批：全量语法扫描后按报错逐个补齐（2026-12-06）
// ===========================================================================
typedef unsigned short      USHORT;
typedef unsigned char*      PUCHAR;
typedef PUCHAR*             PPUCHAR;
typedef void*               PVOID;
typedef const char*         PCSTR;
typedef char*               PSTR;

#define _snprintf   snprintf
#define _vsnprintf  vsnprintf
#define _fseeki64   fseeko
#define _ftelli64   ftello
#define _fileno     fileno
#define _dup        dup
#define _access     access
#define _unlink     unlink
#define _stricmp    strcasecmp
#define _strnicmp   strncasecmp

#define MOVEFILE_WRITE_THROUGH 0x8
#define CREATE_NEW      1
#define ERROR_SUCCESS   0
#define ERROR_ALREADY_EXISTS 183
#define GetFileExInfoStandard 0
#define GA_ROOT 2
#define TH32CS_SNAPPROCESS 0x2

union ULARGE_INTEGER {
    struct { DWORD LowPart; DWORD HighPart; };
    ULONGLONG QuadPart;
};

typedef struct _WIN32_FILE_ATTRIBUTE_DATA {
    DWORD    dwFileAttributes;
    FILETIME ftCreationTime;
    FILETIME ftLastAccessTime;
    FILETIME ftLastWriteTime;
    DWORD    nFileSizeHigh;
    DWORD    nFileSizeLow;
} WIN32_FILE_ATTRIBUTE_DATA, *LPWIN32_FILE_ATTRIBUTE_DATA;

typedef struct _PROCESS_MEMORY_COUNTERS {
    DWORD  cb;
    DWORD  PageFaultCount;
    size_t PeakWorkingSetSize;
    size_t WorkingSetSize;
    size_t QuotaPeakPagedPoolUsage;
    size_t QuotaPagedPoolUsage;
    size_t QuotaPeakNonPagedPoolUsage;
    size_t QuotaNonPagedPoolUsage;
    size_t PagefileUsage;
    size_t PeakPagefileUsage;
} PROCESS_MEMORY_COUNTERS, *PPROCESS_MEMORY_COUNTERS;

typedef struct _PROCESS_MEMORY_COUNTERS_EX {
    DWORD  cb;
    DWORD  PageFaultCount;
    size_t PeakWorkingSetSize;
    size_t WorkingSetSize;
    size_t QuotaPeakPagedPoolUsage;
    size_t QuotaPagedPoolUsage;
    size_t QuotaPeakNonPagedPoolUsage;
    size_t QuotaNonPagedPoolUsage;
    size_t PagefileUsage;
    size_t PeakPagefileUsage;
    size_t PrivateUsage;
} PROCESS_MEMORY_COUNTERS_EX, *PPROCESS_MEMORY_COUNTERS_EX;

typedef struct _DATA_BLOB {
    DWORD cbData;
    BYTE* pbData;
} DATA_BLOB, *PDATA_BLOB;

#define CRYPTPROTECT_UI_FORBIDDEN 0x1

// ---- bcrypt 句柄与 GCM 模式结构 ----
typedef void* BCRYPT_ALG_HANDLE;
typedef void* BCRYPT_HASH_HANDLE;
typedef void* BCRYPT_KEY_HANDLE;
#define BCRYPT_USE_SYSTEM_PREFERRED_RNG 0x00000002
#define BCRYPT_ALG_HANDLE_HMAC_FLAG     0x00000008
#define BCRYPT_CHAINING_MODE            "ChainingMode"

typedef struct _BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO {
    ULONG cbSize;
    ULONG dwInfoVersion;
    PUCHAR pbNonce;  ULONG cbNonce;
    PUCHAR pbAuthData; ULONG cbAuthData;
    PUCHAR pbTag;    ULONG cbTag;
    PUCHAR pbMacContext; ULONG cbMacContext;
    ULONG cbAAD;
    ULONGLONG cbData;
    ULONG dwFlags;
} BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO, *PBCRYPT_AUTHENTICATED_CIPHER_MODE_INFO;

#define BCRYPT_INIT_AUTH_MODE_INFO(_AUTH_INFO_STRUCT_) \
    {                                                  \
        (_AUTH_INFO_STRUCT_).cbSize = sizeof(BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO); \
        (_AUTH_INFO_STRUCT_).dwInfoVersion = 1;        \
        (_AUTH_INFO_STRUCT_).pbNonce = 0;              \
        (_AUTH_INFO_STRUCT_).cbNonce = 0;              \
        (_AUTH_INFO_STRUCT_).pbAuthData = 0;           \
        (_AUTH_INFO_STRUCT_).cbAuthData = 0;           \
        (_AUTH_INFO_STRUCT_).pbTag = 0;                \
        (_AUTH_INFO_STRUCT_).cbTag = 0;                \
        (_AUTH_INFO_STRUCT_).pbMacContext = 0;         \
        (_AUTH_INFO_STRUCT_).cbMacContext = 0;         \
        (_AUTH_INFO_STRUCT_).cbAAD = 0;                \
        (_AUTH_INFO_STRUCT_).cbData = 0;               \
        (_AUTH_INFO_STRUCT_).dwFlags = 0;              \
    }

#ifdef __cplusplus
extern "C" {
#endif
BOOL  MoveFileExA(const char*, const char*, DWORD);
BOOL  GetFileAttributesExA(const char*, int, WIN32_FILE_ATTRIBUTE_DATA*);
void  GetSystemTimeAsFileTime(FILETIME*);
BOOL  GetProcessMemoryInfo(HANDLE, PPROCESS_MEMORY_COUNTERS, DWORD);
HANDLE CreateMutexA(SECURITY_ATTRIBUTES*, BOOL, const char*);
BOOL  ReleaseMutex(HANDLE);
HWND  GetParent(HWND);
BOOL  IsWindow(HWND);
BOOL  IsIconic(HWND);
BOOL  IsWindowVisible(HWND);
HWND  GetForegroundWindow(void);
HWND  GetActiveWindow(void);
HWND  GetAncestor(HWND, UINT);
BOOL  SetConsoleOutputCP(UINT);
BOOL  SetConsoleCP(UINT);
BOOL  CryptProtectData(DATA_BLOB*, const wchar_t*, DATA_BLOB*, void*, void*, DWORD, DATA_BLOB*);
BOOL  CryptUnprotectData(DATA_BLOB*, wchar_t**, DATA_BLOB*, void*, void*, DWORD, DATA_BLOB*);
void  LocalFree(void*);
DWORD RmStartSession(DWORD*, DWORD, wchar_t*);
DWORD RmRegisterResources(DWORD, UINT, const wchar_t**, UINT, void*, UINT, const wchar_t**);
DWORD RmEndSession(DWORD);
DWORD RmGetList(DWORD, UINT*, UINT*, void*, DWORD*);
ULONG BCryptGenRandom(void*, PUCHAR, ULONG, ULONG);
#ifdef __cplusplus
}
#endif

// MSVC 的 localtime_s 是 (tm*, const time_t*)，POSIX 的 localtime_r 参数顺序反过来
inline int localtime_s(struct tm* _tm, const time_t* _time) { return localtime_r(_time, _tm) ? 0 : 22; }
// ===========================================================================
//  第三批：Win32 回调约定 / 哈希 API / 重启管理器结构
// ===========================================================================
#ifndef WINAPI
#  define WINAPI
#endif
#ifndef CALLBACK
#  define CALLBACK
#endif
#ifndef APIENTRY
#  define APIENTRY
#endif

#define ERROR_MORE_DATA 234

typedef struct _EXCEPTION_RECORD { unsigned long ExceptionCode; } EXCEPTION_RECORD;
typedef struct _EXCEPTION_POINTERS {
    EXCEPTION_RECORD* ExceptionRecord;
    void*             ContextRecord;
} EXCEPTION_POINTERS, *LPEXCEPTION_POINTERS;
#define EXCEPTION_CONTINUE_SEARCH 0
#define EXCEPTION_EXECUTE_HANDLER 1
typedef LONG (*LPTOP_LEVEL_EXCEPTION_FILTER)(EXCEPTION_POINTERS*);

// ---- 重启管理器（ArchiveGuard 的删库守护）：结构体只需能编过 ----
typedef struct _RM_UNIQUE_PROCESS {
    DWORD dwProcessId;
    FILETIME ProcessStartTime;
} RM_UNIQUE_PROCESS;
typedef struct _RM_PROCESS_INFO {
    RM_UNIQUE_PROCESS Process;
    WCHAR strAppName[256];
    WCHAR strServiceShortName[64];
    unsigned long ApplicationType;
    ULONG AppStatus;
    DWORD TSSessionId;
    BOOL  bRestartable;
} RM_PROCESS_INFO;

#ifdef __cplusplus
extern "C" {
#endif
LPTOP_LEVEL_EXCEPTION_FILTER SetUnhandledExceptionFilter(LPTOP_LEVEL_EXCEPTION_FILTER);
NTSTATUS BCryptCreateHash(void*, void**, unsigned char*, unsigned long, unsigned char*, unsigned long, unsigned long);
NTSTATUS BCryptHashData(void*, unsigned char*, unsigned long, unsigned long);
NTSTATUS BCryptFinishHash(void*, unsigned char*, unsigned long, unsigned long);
NTSTATUS BCryptDestroyHash(void*);
#ifdef __cplusplus
}
#endif
// ---- 第四批 ----
#define WAIT_ABANDONED 0x80
#define WAIT_TIMEOUT   0x102
DWORD WaitForSingleObject(HANDLE, DWORD);

inline int _wcsicmp(const wchar_t* a, const wchar_t* b)
{
    while (*a && *b) {
        const int d = (int)towlower((wint_t)*a) - (int)towlower((wint_t)*b);
        if (d) return d;
        ++a; ++b;
    }
    return (int)(unsigned)*a - (int)(unsigned)*b;
}
// ===========================================================================
//  第五批：临界区 / 原子交换 / 本地时间 / INI 读取（openh_bridge 用）
// ===========================================================================
#include <pthread.h>

typedef struct _CRITICAL_SECTION {
    pthread_mutex_t m;
} CRITICAL_SECTION, *LPCRITICAL_SECTION;

inline void InitializeCriticalSection(CRITICAL_SECTION* cs) { pthread_mutex_init(&cs->m, NULL); }
inline void EnterCriticalSection(CRITICAL_SECTION* cs)      { pthread_mutex_lock(&cs->m); }
inline void LeaveCriticalSection(CRITICAL_SECTION* cs)      { pthread_mutex_unlock(&cs->m); }
inline void DeleteCriticalSection(CRITICAL_SECTION* cs)     { pthread_mutex_destroy(&cs->m); }

inline long InterlockedCompareExchange(volatile long* dest, long exch, long comp)
{
    return __sync_val_compare_and_swap(dest, comp, exch);
}
inline long InterlockedIncrement(volatile long* v) { return __sync_add_and_fetch(v, 1); }
inline long InterlockedDecrement(volatile long* v) { return __sync_sub_and_fetch(v, 1); }

void GetLocalTime(SYSTEMTIME*);

#ifdef __cplusplus
extern "C" {
#endif
DWORD GetPrivateProfileStringA(const char*, const char*, const char*, char*, DWORD, const char*);
UINT  GetPrivateProfileIntA(const char*, const char*, INT, const char*);
BOOL  WritePrivateProfileStringA(const char*, const char*, const char*, const char*);
#ifdef __cplusplus
}
#endif