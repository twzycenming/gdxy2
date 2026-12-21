#include "utils.hpp"
#include <stdio.h>
#include <stdarg.h>
#include <fstream>
#include <windows.h>
#include <dbghelp.h>
#include <psapi.h>
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <io.h>
#include <algorithm>
#include <thread>
#include <map>
#include <mutex>
#include <vector>
#if !defined(_WIN32)
#include <dirent.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
// 安卓专有的日志镜像（logcat + /sdcard 外部文件）。iOS 构建里 GDXY2_ANDROID 也定义着，
// 但既没有 android/log.h、也没有可写的 /sdcard，必须排除；
// iOS 的日志照常写 Documents/gdxy2/debug.txt。
#if defined(GDXY2_ANDROID) && !defined(GDXY2_IOS)
#include <android/log.h>
#include <unistd.h>
#include <sys/stat.h>

// ---------------------------------------------------------------------------
//  外部日志镜像（安卓专用，真机排查用）
//  私有目录 /data/data/<包> 没 root 拿不到，所以另写一份到
//  /sdcard/Android/data/<包>/files/gdxy2_log.txt —— 文件管理器/数据线都能直接拷。
// ---------------------------------------------------------------------------
static FILE* g_extLog      = nullptr;
static bool  g_extLogTried = false;

static void ExtLogOpen()
{
    if (g_extLogTried) return;
    g_extLogTried = true;

    std::string pkg;
    FILE* f = fopen("/proc/self/cmdline", "rb");
    if (f) {
        char buf[256] = {0};
        const size_t n = fread(buf, 1, sizeof(buf) - 1, f);
        fclose(f);
        for (size_t i = 0; i < n; ++i) {
            if (buf[i] == ':' || buf[i] == 0) break;
            pkg.push_back(buf[i]);
        }
    }

    if (!pkg.empty() && pkg[0] != '/') {
        const std::string dir = "/sdcard/Android/data/" + pkg + "/files";
        mkdir(dir.c_str(), 0775);
        g_extLog = fopen((dir + "/gdxy2_log.txt").c_str(), "a");
    }
    if (!g_extLog) g_extLog = fopen("/data/local/tmp/gdxy2_log.txt", "a");
}
#endif
#include <atomic>

// 非 ASCII 资源名的 ASCII 别名（platform/path_alias.h），供 ResDataPathGbk 兜底用
#include "../../platform/path_alias.h"

bool g_logEnabled = false;

// 日志文件名：默认 debug.txt；真实鼠标回归脚本等多实例同时跑时用环境变量
// GDXY2_LOG_FILE 指定独立文件，避免几个进程互相覆盖同一条日志流
static const char* LogFilePath()
{
    const char* p = getenv("GDXY2_LOG_FILE");
    return (p && *p) ? p : "debug.txt";
}

// 日志策略（调试期，按「退出时一次性写」实现）：
//   1) 运行期完全不碰最终日志文件：所有输出（Log 的、printf 的、stderr 的）
//      先写进同名的 .raw 文件，用 1MB 全缓冲，几乎不产生磁盘 I/O。
//      之前每写一行都 fopen/vfprintf/fclose，点一次 NPC 写 5~6 行，
//      叠加 Windows 杀毒实时扫描能卡几百 ms 甚至几秒（实测 76~244ms → 6ms）。
//   2) 程序正常退出时（atexit）一次性把 .raw 读完，做编码归一，再写成 debug.txt。
//   3) 编码归一：源码都是 UTF-8，但有些老模块会把 GBK 的资源路径塞进 UTF-8 文本，
//      一行里混排两种编码 → 整个文件对编辑器来说就不是合法 UTF-8，
//      记事本会按 ANSI(GBK) 打开，于是正常的 UTF-8 中文全变成乱码。
//      这里逐字节把「合法 UTF-8 序列」原样保留、把「GBK 双字节」转成 UTF-8，
//      保证输出一定是合法 UTF-8（并加 BOM，记事本/VSCode 都能正确识别）。
//   4) 需要同时看控制台：GDXY2_LOG_CONSOLE=1（回显到原控制台的 fd）。
static bool g_logConsoleEcho = false;
static int  g_origStdout = -1;             // freopen 之前的控制台 fd（仅回显用）

// ---- 抗「卡死/崩溃丢日志」的配套状态 ----
// 卡死时 atexit 不跑：日志缓冲区里的内容永远到不了 debug.txt。
// 所以这里加两层保险：①Log 定时 flush .raw；②后台看门狗每 1.5s 把 .raw 同步成 debug.txt
static std::atomic<bool> g_logStop{false};
static std::atomic<bool> g_logFinalized{false};
static std::atomic<uint64_t> g_logLastRawSize{0};
static std::thread g_logWatchdog;
static DWORD g_logLastFlushTick = 0;
static int   g_logPendingLines = 0;

static std::string LogRawPath()
{
    return std::string(LogFilePath()) + ".raw";
}

// 单条 GBK 双字节 -> UTF-8
static std::string GbkPairToUtf8(unsigned char c1, unsigned char c2)
{
    char two[3] = { (char)c1, (char)c2, 0 };
    return GbkToUtf8(two);
}

static std::string NormalizeToUtf8(const std::string& in)
{
    std::string out;
    out.reserve(in.size() + 64);
    size_t i = 0, n = in.size();
    while (i < n)
    {
        unsigned char c = (unsigned char)in[i];
        if (c < 0x80) { out += in[i]; ++i; continue; }

        // ① 合法 UTF-8 多字节序列：原样保留
        int len = 0;
        if (c >= 0xC2 && c <= 0xDF)      len = 2;
        else if (c >= 0xE0 && c <= 0xEF) len = 3;
        else if (c >= 0xF0 && c <= 0xF4) len = 4;
        if (len && i + (size_t)len <= n)
        {
            bool ok = true;
            for (int k = 1; k < len; ++k)
            {
                unsigned char cc = (unsigned char)in[i + k];
                if (cc < 0x80 || cc > 0xBF) { ok = false; break; }
            }
            if (ok)
            {
                if (len == 2)
                {
                    int cp = ((c & 0x1F) << 6) | ((unsigned char)in[i + 1] & 0x3F);
                    // GBK 双字节的次字节常落在 0x80~0xBF，会被误当 2 字节 UTF-8
                    // （典型：「戏」= CF B7 → 被解成 U+03F7 Ϸ）。
                    // 日志语境不会出现希腊/西里尔/希伯来文字，cp>=0x0100 一律按 GBK 处理。
                    if (cp >= 0x0100) ok = false;
                }
                if (len == 3)
                {
                    int cp = ((c & 0x0F) << 12)
                           | (((unsigned char)in[i + 1] & 0x3F) << 6)
                           | ((unsigned char)in[i + 2] & 0x3F);
                    // 排除 overlong 与代理区，避免把 GBK 误当 UTF-8
                    if (cp < 0x0800 || (cp >= 0xD800 && cp <= 0xDFFF)) ok = false;
                }
                if (ok) { out.append(in, i, (size_t)len); i += (size_t)len; continue; }
            }
        }

        // ② GBK 双字节：转成 UTF-8
        if (c >= 0x81 && c <= 0xFE && i + 1 < n)
        {
            unsigned char c2 = (unsigned char)in[i + 1];
            if (c2 >= 0x40 && c2 <= 0xFE && c2 != 0x7F)
            {
                out += GbkPairToUtf8(c, c2);
                i += 2;
                continue;
            }
        }

        // ③ 兜底：丢弃
        out += '?';
        ++i;
    }
    return out;
}

// 把 .raw 当前已落盘的内容归一成 UTF-8 写进最终日志（临时文件 + 原子替换，避免读到半截）
//   .raw 是 stdout/stderr 的重定向目标；fflush 之后文件里就是「到现在为止的全部输出」，
//   所以卡死/崩溃时也能把最新几行救出来
static void SyncLogFile()
{
    if (g_logFinalized.load()) return;
    std::string rawPath = LogRawPath();
    HANDLE h = CreateFileA(rawPath.c_str(), GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    std::string raw;
    char buf[65536];
    DWORD got = 0;
    while (ReadFile(h, buf, sizeof(buf), &got, nullptr) && got > 0)
        raw.append(buf, got);
    CloseHandle(h);
    if (raw.empty()) return;
    if (raw.size() == g_logLastRawSize.load()) return;   // 没有新内容就不重写
    g_logLastRawSize.store(raw.size());

    std::string clean = NormalizeToUtf8(raw);
    std::string tmpPath = std::string(LogFilePath()) + ".tmp";
    FILE* out = fopen(tmpPath.c_str(), "wb");
    if (!out) return;
    const char bom[3] = { (char)0xEF, (char)0xBB, (char)0xBF };   // BOM：记事本据此判定 UTF-8
    fwrite(bom, 1, 3, out);
    fwrite(clean.data(), 1, clean.size(), out);
    fclose(out);
    if (!MoveFileExA(tmpPath.c_str(), LogFilePath(), MOVEFILE_REPLACE_EXISTING))
        remove(tmpPath.c_str());
}

// 崩溃时把调用栈按「模块名 + RVA」写到 crash_stack.txt，配合 link.map / 无 strip 符号定位源码行
static void WriteCrashStack(EXCEPTION_POINTERS* ep)
{
#ifdef _WIN32
    if (!ep || !ep->ContextRecord) return;
    HANDLE hf = CreateFileA("crash_stack.txt", GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hf == INVALID_HANDLE_VALUE) return;
    char line[512];
    int n = snprintf(line, sizeof(line), "ExceptionCode=0x%08lX Address=0x%08lX\n",
                     (unsigned long)ep->ExceptionRecord->ExceptionCode,
                     (unsigned long)ep->ExceptionRecord->ExceptionAddress);
    DWORD wr = 0;
    WriteFile(hf, line, (DWORD)n, &wr, nullptr);

    HMODULE dbg = LoadLibraryA("dbghelp.dll");
    if (!dbg) { CloseHandle(hf); return; }
    typedef BOOL (WINAPI *PFN_SymInitialize)(HANDLE, PCSTR, BOOL);
    typedef BOOL (WINAPI *PFN_StackWalk64)(DWORD, HANDLE, HANDLE, LPSTACKFRAME64, PVOID,
        PREAD_PROCESS_MEMORY_ROUTINE64, PFUNCTION_TABLE_ACCESS_ROUTINE64,
        PGET_MODULE_BASE_ROUTINE64, PTRANSLATE_ADDRESS_ROUTINE64);
    typedef BOOL (WINAPI *PFN_SymGetModuleInfo64)(HANDLE, DWORD64, PIMAGEHLP_MODULE64);
    typedef DWORD64 (WINAPI *PFN_SymGetModuleBase64)(HANDLE, DWORD64);
    typedef PVOID (WINAPI *PFN_SymFunctionTableAccess64)(HANDLE, DWORD64);
    typedef BOOL (WINAPI *PFN_SymSetOptions)(DWORD);
    typedef BOOL (WINAPI *PFN_SymCleanup)(HANDLE);
    auto pInit = (PFN_SymInitialize)GetProcAddress(dbg, "SymInitialize");
    auto pWalk = (PFN_StackWalk64)GetProcAddress(dbg, "StackWalk64");
    auto pModInfo = (PFN_SymGetModuleInfo64)GetProcAddress(dbg, "SymGetModuleInfo64");
    auto pModBase = (PFN_SymGetModuleBase64)GetProcAddress(dbg, "SymGetModuleBase64");
    auto pFuncTab = (PFN_SymFunctionTableAccess64)GetProcAddress(dbg, "SymFunctionTableAccess64");
    auto pSetOpt = (PFN_SymSetOptions)GetProcAddress(dbg, "SymSetOptions");
    auto pCleanup = (PFN_SymCleanup)GetProcAddress(dbg, "SymCleanup");
    if (!pInit || !pWalk || !pModInfo || !pModBase || !pFuncTab)
    {
        CloseHandle(hf);
        return;
    }
    HANDLE proc = GetCurrentProcess();
    HANDLE thr = GetCurrentThread();
    pInit(proc, nullptr, TRUE);
    if (pSetOpt) pSetOpt(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);

    CONTEXT ctx = *ep->ContextRecord;
    STACKFRAME64 frame;
    ZeroMemory(&frame, sizeof(frame));
    frame.AddrPC.Offset = (DWORD64)ctx.Eip;
    frame.AddrPC.Mode = AddrModeFlat;
    frame.AddrStack.Offset = (DWORD64)ctx.Esp;
    frame.AddrStack.Mode = AddrModeFlat;
    frame.AddrFrame.Offset = (DWORD64)ctx.Ebp;
    frame.AddrFrame.Mode = AddrModeFlat;

    for (int i = 0; i < 32; ++i)
    {
        if (!pWalk(IMAGE_FILE_MACHINE_I386, proc, thr, &frame, &ctx,
                   nullptr, pFuncTab, pModBase, nullptr))
            break;
        DWORD64 addr = frame.AddrPC.Offset;
        if (!addr) break;
        IMAGEHLP_MODULE64 mi;
        ZeroMemory(&mi, sizeof(mi));
        mi.SizeOfStruct = sizeof(mi);
        const char* mod = "?";
        DWORD64 base = 0;
        if (pModInfo(proc, addr, &mi))
        {
            mod = mi.ModuleName;
            base = mi.BaseOfImage;
        }
        else
        {
            base = pModBase(proc, addr);
        }
        unsigned long long off = (base && addr >= base) ? (unsigned long long)(addr - base) : 0ULL;
        n = snprintf(line, sizeof(line), "#%02d %s + 0x%08llX (addr=0x%08llX)\n",
                     i, mod, off, (unsigned long long)addr);
        WriteFile(hf, line, (DWORD)n, &wr, nullptr);
    }
    if (pCleanup) pCleanup(proc);
    CloseHandle(hf);
#endif
}

// 进程级 VEH：在所有 SEH / WER 之前拿到崩溃现场。只做原始栈内存转储（不调用堆/加载器），
// 避免在 heap 已损坏时二次崩溃；事后用 link.map 地址表把栈里的返回地址反查成函数名。
static LONG CALLBACK CrashVeh(PEXCEPTION_POINTERS ep)
{
#ifdef _WIN32
    if (!ep || !ep->ExceptionRecord || !ep->ContextRecord) return EXCEPTION_CONTINUE_SEARCH;
    const DWORD code = ep->ExceptionRecord->ExceptionCode;
    if (code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_STACK_OVERFLOW &&
        code != EXCEPTION_ILLEGAL_INSTRUCTION && code != EXCEPTION_PRIV_INSTRUCTION &&
        code != EXCEPTION_INT_DIVIDE_BY_ZERO && code != 0xC0000409)
        return EXCEPTION_CONTINUE_SEARCH;

    static volatile LONG s_handling = 0;
    if (InterlockedCompareExchange(&s_handling, 1, 0) != 0) return EXCEPTION_CONTINUE_SEARCH;

    CONTEXT* c = ep->ContextRecord;
    HMODULE hSelf = GetModuleHandleA(nullptr);
    DWORD selfBase = (DWORD)(DWORD_PTR)hSelf;
    DWORD selfSize = 0;
    {
        auto* dos = (IMAGE_DOS_HEADER*)hSelf;
        if (dos->e_magic == IMAGE_DOS_SIGNATURE)
        {
            auto* nt = (IMAGE_NT_HEADERS*)((BYTE*)hSelf + dos->e_lfanew);
            if (nt->Signature == IMAGE_NT_SIGNATURE) selfSize = nt->OptionalHeader.SizeOfImage;
        }
    }
    HANDLE hf = CreateFileA("crash_stack.txt", GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hf == INVALID_HANDLE_VALUE) { InterlockedExchange(&s_handling, 0); return EXCEPTION_CONTINUE_SEARCH; }
    char line[512];
    DWORD wr = 0;
    int n = snprintf(line, sizeof(line),
        "Code=0x%08lX FaultAddr=0x%08lX EIP=0x%08lX ESP=0x%08lX EBP=0x%08lX SelfBase=0x%08lX SelfSize=0x%08lX\n",
        (unsigned long)code,
        (unsigned long)(DWORD_PTR)ep->ExceptionRecord->ExceptionAddress,
        (unsigned long)c->Eip, (unsigned long)c->Esp, (unsigned long)c->Ebp,
        (unsigned long)selfBase, (unsigned long)selfSize);
    WriteFile(hf, line, (DWORD)n, &wr, nullptr);

    // EBP 链
    DWORD ebp = c->Ebp;
    n = snprintf(line, sizeof(line), "EBP chain:\n");
    WriteFile(hf, line, (DWORD)n, &wr, nullptr);
    for (int i = 0; i < 48 && ebp >= 0x10000; ++i)
    {
        MEMORY_BASIC_INFORMATION mbi;
        if (!VirtualQuery((LPCVOID)ebp, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT ||
            (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) || (ebp & 3)) break;
        DWORD* p = (DWORD*)ebp;
        DWORD next = p[0], ret = p[1];
        n = snprintf(line, sizeof(line), "  ebp=0x%08lX ret=0x%08lX\n",
                     (unsigned long)ebp, (unsigned long)ret);
        WriteFile(hf, line, (DWORD)n, &wr, nullptr);
        if (next <= ebp || next - ebp > 0x100000) break;
        ebp = next;
    }

    // 从 ESP 起原始的栈 dword（按页校验可读，最多 24KB）
    DWORD esp = c->Esp & ~3u;
    const DWORD maxBytes = 24 * 1024;
    n = snprintf(line, sizeof(line), "Stack raw from ESP=0x%08lX:\n", (unsigned long)esp);
    WriteFile(hf, line, (DWORD)n, &wr, nullptr);
    for (DWORD off = 0; off < maxBytes; off += 4)
    {
        DWORD addr = esp + off;
        MEMORY_BASIC_INFORMATION mbi;
        if (!VirtualQuery((LPCVOID)addr, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT ||
            (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)))
            break;
        DWORD v = *(volatile DWORD*)addr;
        n = snprintf(line, sizeof(line), "  +0x%04lX: %08lX\n", (unsigned long)off, (unsigned long)v);
        WriteFile(hf, line, (DWORD)n, &wr, nullptr);
    }
    CloseHandle(hf);
    // 保持 s_handling=1：后续若再异常直接交给系统，不重复写
#endif
    return EXCEPTION_CONTINUE_SEARCH;
}

// 崩溃时抢救日志：先 flush 缓冲，再写一次最终日志，然后交回系统默认处理（不吞异常）
static LONG WINAPI LogOnCrash(EXCEPTION_POINTERS* ep)
{
    (void)ep;   // 调用栈已由 VEH(CrashVeh) 先落盘，这里只抢救日志
    g_logStop.store(true);
    fflush(stdout);
    fflush(stderr);
    SyncLogFile();
    return EXCEPTION_CONTINUE_SEARCH;
}

static void LogWatchdogLoop()
{
    while (!g_logStop.load())
    {
        // 拆成 100ms 小睡，退出时能立刻响应，不用等满一个周期
        for (int i = 0; i < 15 && !g_logStop.load(); ++i) Sleep(100);
        if (g_logStop.load() || g_logFinalized.load()) break;
        fflush(stdout);
        fflush(stderr);
        SyncLogFile();
    }
}

// 退出时：.raw -> 归一编码 -> 最终日志（带 BOM 的 UTF-8）
static void FinalizeLog()
{
    g_logStop.store(true);
    if (g_logWatchdog.joinable()) g_logWatchdog.join();   // 等看门狗停下，避免和它抢文件
    g_logFinalized.store(true);

    fflush(stdout);
    fflush(stderr);

    std::string rawPath = LogRawPath();
    FILE* in = fopen(rawPath.c_str(), "rb");
    if (!in) return;
    std::string raw;
    char buf[65536];
    size_t nread = 0;
    while ((nread = fread(buf, 1, sizeof(buf), in)) > 0)
        raw.append(buf, nread);
    fclose(in);

    std::string clean = NormalizeToUtf8(raw);

    FILE* out = fopen(LogFilePath(), "w");
    if (out)
    {
        const char bom[3] = { (char)0xEF, (char)0xBB, (char)0xBF };
        fwrite(bom, 1, 3, out);            // BOM：记事本据此判定 UTF-8
        fwrite(clean.data(), 1, clean.size(), out);
        fclose(out);
    }
    // Windows 不允许删除仍被 stdout/stderr 打开的文件：先改指到 NUL，再删 .raw
    freopen("NUL", "w", stdout);
    freopen("NUL", "w", stderr);
    remove(rawPath.c_str());
}

void InstallCrashHandler()
{
    static bool s_veh = false;
    if (!s_veh)
    {
        s_veh = true;
        AddVectoredExceptionHandler(1, CrashVeh);
    }
    SetUnhandledExceptionFilter(LogOnCrash);
}

void ClearLog()
{
    if (!g_logEnabled) return;
    const char* p = LogFilePath();
    // 默认在控制台同步回显（调试期要能直接看到 Log 输出）；GDXY2_LOG_CONSOLE=0 关闭回显
    g_logConsoleEcho = true;
    {
        const char* echoEnv = getenv("GDXY2_LOG_CONSOLE");
        if (echoEnv && (echoEnv[0] == '0' || echoEnv[0] == 'n' || echoEnv[0] == 'N'))
            g_logConsoleEcho = false;
    }
    if (g_logConsoleEcho)
    {
        fflush(stdout);
        g_origStdout = _dup(_fileno(stdout));   // 记住原控制台，回显时写它
    }

    // 所有输出先落到 .raw（Log / printf / stderr 一视同仁），退出时再归一写正式日志
    std::string rawPath = LogRawPath();
    freopen(rawPath.c_str(), "w", stdout);
    freopen(rawPath.c_str(), "a", stderr);

    // 大缓冲 + 全缓冲（不用行缓冲）：运行期几乎不碰磁盘
    setvbuf(stdout, nullptr, _IOFBF, 1 << 20);
    setvbuf(stderr, nullptr, _IOFBF, 1 << 16);

    static bool hooked = false;
    if (!hooked)
    {
        hooked = true;
        atexit(FinalizeLog);      // ← 正常退出时写最终日志（.raw 也在这里被清掉）
        SetUnhandledExceptionFilter(LogOnCrash);   // ← 崩溃时抢救一次
        g_logLastFlushTick = GetTickCount();
        g_logWatchdog = std::thread(LogWatchdogLoop);   // ← 卡死时每 1.5s 同步一次
    }
}

// 单次日志最长 8KB（台词/调试串远小于这个量）
void Log(const char* fmt, ...)
{
    if (!g_logEnabled) return;
    char buf[8192];
    va_list args;
    va_start(args, fmt);
    int n = vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    if (n <= 0) return;
    const size_t len = std::min((size_t)n, sizeof(buf) - 1);
    fwrite(buf, 1, len, stdout);      // stdout 指向 .raw，走缓冲，不落盘
#if defined(GDXY2_ANDROID) && !defined(GDXY2_IOS)
    __android_log_print(ANDROID_LOG_INFO, "gdxy2log", "%s", buf);   // 安卓侧镜像到 logcat
    ExtLogOpen();                                                    // 再镜像一份到外部存储
    if (g_extLog) fwrite(buf, 1, len, g_extLog);
#endif
    if (g_logConsoleEcho && g_origStdout >= 0)
        _write(g_origStdout, buf, (unsigned)len);

    // 定时 flush：一次卡死最多丢最后 0.3 秒/64 行的输出，而不是整段丢掉。
    // 仍然不是「每条实时写」——正常运行时每 300ms 才碰一次盘
    ++g_logPendingLines;
    if (g_logPendingLines >= 64 || (GetTickCount() - g_logLastFlushTick) > 300)
    {
        fflush(stdout);
#if defined(GDXY2_ANDROID) && !defined(GDXY2_IOS)
        if (g_extLog) fflush(g_extLog);
#endif
        g_logPendingLines = 0;
        g_logLastFlushTick = GetTickCount();
    }
}

// ==================== 编码转换 ====================
std::string GbkToUtf8(const char* gbk)
{
    if (!gbk)
        return {};

    int wlen = MultiByteToWideChar(936, 0, gbk, -1, NULL, 0);
    if (wlen <= 0)
        return {};

    std::wstring wstr(wlen, L'\0');
    MultiByteToWideChar(936, 0, gbk, -1, &wstr[0], wlen);

    int len = WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), -1, NULL, 0, NULL, NULL);
    if (len <= 0)
        return {};

    std::string utf8(len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), -1, &utf8[0], len, NULL, NULL);
    while (!utf8.empty() && utf8.back() == '\0')
        utf8.pop_back();

    return utf8;
}

std::string Utf8ToGbk(const std::string& utf8)
{
    int wlen = MultiByteToWideChar(CP_UTF8, 0,utf8.c_str(), (int)utf8.size(),nullptr, 0);
    if (wlen <= 0)
        return utf8;
    std::wstring wstr(wlen, L'\0');
    MultiByteToWideChar(CP_UTF8, 0,utf8.c_str(), (int)utf8.size(),&wstr[0], wlen);
    int glen = WideCharToMultiByte(CP_ACP, 0,wstr.c_str(), wlen,nullptr, 0, nullptr, nullptr);
    if (glen <= 0)
        return utf8;
    std::string gbk(glen, '\0');
    WideCharToMultiByte(CP_ACP, 0,wstr.c_str(), wlen,&gbk[0], glen, nullptr, nullptr);
    return gbk;
}
// ==================== 文件读取 ====================
// iOS 诊断：资源打不开时把路径写进 Documents/gdxy2_boot.log，
//   真机上"NPC 不出现 / 地图名空白 / 没有地图音乐"这类现象，靠这一行就能定位到具体文件。
#if defined(GDXY2_IOS)
extern "C" void gdxy2_ios_log(const char* fmt, ...);
static void IosMissLog(const char* fn)
{
    static int n = 0;
    if (n >= 400) return;
    ++n;
    gdxy2_ios_log("[miss] 打开失败: %s\n", fn ? fn : "(null)");
}
#else
static void IosMissLog(const char*) {}
#endif

std::vector<uint8_t> ReadFile(const char* filename)
{
    std::ifstream fs(filename, std::ios::binary);
    if (!fs)
    {
        IosMissLog(filename);
        return {};
    }
    fs.seekg(0, std::ios::end);
    size_t size = static_cast<size_t>(fs.tellg());
    fs.seekg(0, std::ios::beg);
    std::vector<uint8_t> data(size);
    fs.read(reinterpret_cast<char*>(data.data()), size);
    if (!fs)
        return {};
    return data;
}

FileFormat DetectFormat(const uint8_t* data, size_t size)
{
    if (!data || size < 2) return FileFormat::Unknown;
    if (size >= 8 && memcmp(data, "\x89PNG\r\n\x1A\n", 8) == 0)
        return FileFormat::ImagePng;
    if (size >= 3 &&
        data[0] == 0xFF && data[1] == 0xD8 && data[2] == 0xFF)
        return FileFormat::ImageJpeg;
    if (size >= 2 && data[0] == 'B' && data[1] == 'M')
        return FileFormat::ImageBmp;
    if (size >= 6 && memcmp(data, "GIF87a", 6) == 0)
        return FileFormat::ImageGif;
    if (size >= 6 && memcmp(data, "GIF89a", 6) == 0)
        return FileFormat::ImageGif;
    if (size >= 12 && memcmp(data, "RIFF", 4) == 0 &&
        memcmp(data + 8, "WEBP", 4) == 0)
        return FileFormat::ImageWebp;
    if (size >= 4 && memcmp(data, "8BPS", 4) == 0)
        return FileFormat::ImagePsd;
    if (size >= 12 && memcmp(data, "RIFF", 4) == 0 &&
        memcmp(data + 8, "WAVE", 4) == 0)
        return FileFormat::AudioWav;
    if (size >= 4 && memcmp(data, "OggS", 4) == 0)
        return FileFormat::AudioOgg;
    if (size >= 4 && memcmp(data, "fLaC", 4) == 0)
        return FileFormat::AudioFlac;
    if (size >= 3 && memcmp(data, "ID3", 3) == 0)
        return FileFormat::AudioMp3ID3;
    if (size >= 2 && data[0] == 0xFF && (data[1] & 0xE0) == 0xE0)
        return FileFormat::AudioMp3Frame;
    if (size >= 18)
    {
        uint8_t idLen    = data[0];
        uint8_t cmType   = data[1];
        uint8_t imgType  = data[2];
        bool idLenOk   = (idLen <= 32);
        bool cmTypeOk  = (cmType <= 1);
        bool typeOk    = (imgType == 1 || imgType == 2 || imgType == 3 || imgType == 9 || imgType == 10 || imgType == 11);
        uint16_t w = data[12] | ((uint16_t)data[13] << 8);
        uint16_t h = data[14] | ((uint16_t)data[15] << 8);
        if (idLenOk && cmTypeOk && typeOk && w > 0 && h > 0 &&
            w < 4096 && h < 4096) {
            return FileFormat::ImageTga;
        }
    }

    return FileFormat::Unknown;
}

FileFormat DetectFormat(const std::vector<uint8_t>& data)
{
    return DetectFormat(data.data(), data.size());
}

const char* FormatName(FileFormat f)
{
    switch (f) {
        case FileFormat::Unknown:       return "Unknown";
        case FileFormat::AudioWav:      return "WAV";
        case FileFormat::AudioMp3ID3:   return "MP3(ID3)";
        case FileFormat::AudioMp3Frame: return "MP3(Frame)";
        case FileFormat::AudioOgg:      return "OGG";
        case FileFormat::AudioFlac:     return "FLAC";
        case FileFormat::ImagePng:      return "PNG";
        case FileFormat::ImageJpeg:     return "JPEG";
        case FileFormat::ImageBmp:      return "BMP";
        case FileFormat::ImageTga:      return "TGA";
        case FileFormat::ImageGif:      return "GIF";
        case FileFormat::ImageWebp:     return "WEBP";
        case FileFormat::ImagePsd:      return "PSD";
    }
    return "Unknown";
}

bool IsAudioFormat(FileFormat f)
{
    return f == FileFormat::AudioWav || f == FileFormat::AudioMp3ID3 || f == FileFormat::AudioMp3Frame ||
           f == FileFormat::AudioOgg ||
           f == FileFormat::AudioFlac;
}

bool IsImageFormat(FileFormat f)
{
    return f == FileFormat::ImagePng || f == FileFormat::ImageJpeg || f == FileFormat::ImageBmp ||
           f == FileFormat::ImageTga || f == FileFormat::ImageGif || f == FileFormat::ImageWebp ||
           f == FileFormat::ImagePsd;
}

// ==================== 内存调试 ====================
void DumpMemory()
{
    PROCESS_MEMORY_COUNTERS_EX pmc;
    if (GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc),sizeof(pmc)))
    {
        // printf("[MEM] Working=%llu MB  Private=%llu MB\n",static_cast<unsigned long long>(pmc.WorkingSetSize / 1024 / 1024),
        //        static_cast<unsigned long long>(pmc.PrivateUsage / 1024 / 1024));
    }
}

// ==================== 资源路径 ====================
//   ↓↓↓ 换目录只改这 6 行 ↓↓↓
static std::string g_dataRoot = "assets/data";                     // 解包后的 data（相对 exe 工作目录，随项目整体移动）
static const char* k_wdfDir    = "D:/游戏/大话西游完整端/Data";        // WDF 数据
static const char* k_wdfDirAlt = "E:/cenming/xy2/Data";               // WDF 备用
static const char* k_assetsDir = "assets";                            // 工程素材
static std::string g_dbFile    = "data/game.db";                      // 单机存档库
static std::string g_luaClient = "D:/c++/gdxy2/lua/lua-Client";        // lua 客户端源码
//   ↑↑↑ 换目录只改这 6 行 ↑↑↑

static std::string g_dataRootGbk;
static bool g_resInitDone = false;

static bool DirExists(const std::string& dir)
{
    if (dir.empty()) return false;
    DWORD attr = GetFileAttributesA(dir.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY);
}

static void EnsureResInit()
{
    if (g_resInitDone) return;
    g_resInitDone = true;
    const char* env = getenv("GDXY_DATA");
    if (env && *env && DirExists(env)) g_dataRoot = env;
    const char* db = getenv("GDXY_DB");
    if (db && *db) g_dbFile = db;
}

const char* ResDataRoot()
{
    EnsureResInit();
    return g_dataRoot.c_str();
}

const char* ResDataRootGbk()
{
    EnsureResInit();
    if (g_dataRootGbk.empty()) g_dataRootGbk = Utf8ToGbk(g_dataRoot);
    return g_dataRootGbk.c_str();
}

static std::string g_wdfDirGbk;
const char* ResWdfDir()    { return k_wdfDir; }
const char* ResWdfDirGbk()
{
    if (g_wdfDirGbk.empty()) g_wdfDirGbk = Utf8ToGbk(std::string(k_wdfDir));
    return g_wdfDirGbk.c_str();
}
const char* ResWdfDirAlt() { return k_wdfDirAlt; }
const char* ResAssetsDir() { return k_assetsDir; }
const char* ResDbFile()    { EnsureResInit(); return g_dbFile.c_str(); }
const char* ResLuaClientDir() { EnsureResInit(); return g_luaClient.c_str(); }

// 反斜杠统一成正斜杠：Windows 的 fopen/GetFileAttributes 一样认 '/'，
// 但 POSIX（安卓）只认 '/'，历史上到处写 "newscene\\%d.map" 在手机上全是打不开。
// 在这一层收敛，所有走 ResDataPath 的调用点一次修好。
static std::string ToSlash(std::string s)
{
    for (size_t i = 0; i < s.size(); ++i)
        if (s[i] == '\\') s[i] = '/';
    return s;
}

std::string ResDataPath(const char* rel)
{
    EnsureResInit();
    if (!rel || !*rel) return g_dataRoot;
    std::string r = g_dataRoot;
    if (r.empty() || (r[r.size() - 1] != '/' && r[r.size() - 1] != '\\')) r += "/";
    return ToSlash(r + rel);
}

std::string ResDataPathGbk(const char* rel)
{
    std::string p = Utf8ToGbk(ResDataPath(rel));

    // 非 ASCII 名（中文目录/文件）的兜底：
    //   APK 里用的是别名树（见 platform/path_alias.h），只有 ASCII 名。
    //   PC 端原名一定存在，这里连一次 GetFileAttributes 都不会多跑。
    if (rel && plat::HasNonAscii(rel) &&
        GetFileAttributesA(p.c_str()) == INVALID_FILE_ATTRIBUTES) {
        const std::string alias = Utf8ToGbk(ResDataPath(plat::AliasAscii(rel).c_str()));
        if (GetFileAttributesA(alias.c_str()) != INVALID_FILE_ATTRIBUTES) return alias;
    }
    return p;
}

std::string ResAssetsPath(const char* rel)
{
    std::string r = k_assetsDir;
    if (!rel || !*rel) return r;
    if (!r.empty() && r[r.size() - 1] != '\\' && r[r.size() - 1] != '/') r += "\\";
    // 与 ResDataPath 一致：安卓/iOS 只认 '/'，历史调用点里的 "data/npk\\xxx.bin" 必须在这一层收敛。
    return ToSlash(r + rel);
}

// ===========================================================================
//  ResFindPath —— 只给文件名，不关心它躺在 assets 下面哪一层
//
//  起因：UI 用的那些 hash 名小图（20029D76.was 这类）最早全堆在 assets 根，
//  后来一部分挪进了 assets/data/dbq，写死 assets\<名字> 的调用点就全断了。
//
//  PC 端和安卓端的目录结构是一一对应的（安卓靠 cwd = 私有目录 + 解压保持
//  相对路径），所以只要"找得到"，两端就是同一套素材、同一份代码，不需要
//  为安卓单独再放一份。
//
//  查找顺序（命中即返回，不额外 stat）：
//    1) assets/<name>            老位置，最先试，绝大多数命中就在这
//    2) assets/data/<name>       data 根
//    3) assets/data/dbq/<name>   气泡 / 花边小图的约定目录
//    4) 递归索引兜底             只有上面三条都没命中时才建，进程内缓存一次
// ===========================================================================
namespace {

bool ResExistsUtf8(const std::string& p)
{
    // PC 上文件系统是 GBK 码（GetFileAttributesA 要 GBK 串），安卓/iOS 恒等
    const std::string g = Utf8ToGbk(p);
    return GetFileAttributesA(g.c_str()) != INVALID_FILE_ATTRIBUTES;
}

void ResListDir(const std::string& dir,
                std::vector<std::string>& outFiles,
                std::vector<std::string>& outDirs)
{
#if defined(_WIN32)
    WIN32_FIND_DATAA fd;
    const std::string pat = Utf8ToGbk(dir + "/*");
    HANDLE h = FindFirstFileA(pat.c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        const char* n = fd.cFileName;
        if (!n[0] || (n[0] == '.' && (!n[1] || (n[1] == '.' && !n[2])))) continue;
        const std::string full = dir + "/" + n;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) outDirs.push_back(full);
        else                                               outFiles.push_back(full);
    } while (FindNextFileA(h, &fd));
    FindClose(h);
#else
    DIR* d = ::opendir(dir.c_str());
    if (!d) return;
    struct dirent* e;
    while ((e = ::readdir(d)) != nullptr) {
        const char* n = e->d_name;
        if (!n[0] || (n[0] == '.' && (!n[1] || (n[1] == '.' && !n[2])))) continue;
        const std::string full = dir + "/" + n;
        struct stat st;
        if (::stat(full.c_str(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) outDirs.push_back(full);
        else                     outFiles.push_back(full);
    }
    ::closedir(d);
#endif
}

std::map<std::string, std::string> g_assetIndex;   // basename -> 相对路径
bool g_assetIndexBuilt = false;
std::mutex g_assetIndexLock;

const std::string& AssetIndexFind(const std::string& fileName)
{
    static const std::string kEmpty;
    std::lock_guard<std::mutex> lk(g_assetIndexLock);

    if (!g_assetIndexBuilt) {
        g_assetIndexBuilt = true;
        std::vector<std::string> files, dirs, stack;
        stack.push_back(k_assetsDir);
        while (!stack.empty()) {
            const std::string cur = stack.back();
            stack.pop_back();
            files.clear();
            dirs.clear();
            ResListDir(cur, files, dirs);
            for (size_t i = 0; i < files.size(); ++i) {
                const std::string& f = files[i];
                const size_t s = f.find_last_of('/');
                const std::string base = (s == std::string::npos) ? f : f.substr(s + 1);
                // 同名冲突保留先遍历到的那个；hash 名理论上不会撞
                if (g_assetIndex.find(base) == g_assetIndex.end())
                    g_assetIndex[base] = f;
            }
            for (size_t i = 0; i < dirs.size(); ++i) stack.push_back(dirs[i]);
        }
    }

    std::map<std::string, std::string>::const_iterator it = g_assetIndex.find(fileName);
    return (it == g_assetIndex.end()) ? kEmpty : it->second;
}

} // namespace

std::string ResFindPath(const char* name)
{
    if (!name || !*name) return ResAssetsPath(name);

    std::string n(name);
    std::replace(n.begin(), n.end(), '\\', '/');
    const bool hasDir = (n.find('/') != std::string::npos);

    // 1) assets/<name>：老位置优先，命中就不再多花一次 stat
    std::string cand = ToSlash(ResAssetsPath(n.c_str()));
    if (ResExistsUtf8(cand)) return cand;
    // 调用方自己给了子目录，就按他给的找，不再猜
    if (hasDir) return cand;

    // 2) assets/data/<name>
    cand = ToSlash(ResDataPath(n.c_str()));
    if (ResExistsUtf8(cand)) return cand;

    // 3) assets/data/dbq/<name>
    cand = ToSlash(ResDataPath((std::string("dbq/") + n).c_str()));
    if (ResExistsUtf8(cand)) return cand;

    // 4) 递归索引兜底
    const std::string& hit = AssetIndexFind(n);
    if (!hit.empty()) return hit;

    // 全都没命中：返回老路径，让上层的报错信息保持原样可读
    return ToSlash(ResAssetsPath(n.c_str()));
}

std::string ResDbPath()
{
    EnsureResInit();
    return g_dbFile;
}

std::string ResLuaClientPath(const char* rel)
{
    EnsureResInit();
    if (!rel || !*rel) return g_luaClient;
    return g_luaClient + "/" + rel;
}

bool ResSetDataRoot(const char* dir)
{
    EnsureResInit();
    if (!dir || !*dir || !DirExists(dir)) return false;
    g_dataRoot = dir;
    g_dataRootGbk.clear();
    return true;
}

bool ResSetDbFile(const char* file)
{
    EnsureResInit();
    if (!file || !*file) return false;
    g_dbFile = file;
    return true;
}


// ==================== 编码自适应 ====================
bool IsValidUtf8(const char* s)
{
    if (!s) return false;
    const unsigned char* p = reinterpret_cast<const unsigned char*>(s);
    while (*p)
    {
        unsigned char c = *p;
        if (c < 0x80) { ++p; continue; }
        int n = 0;
        if ((c & 0xE0) == 0xC0)      { if (c < 0xC2) return false; n = 1; }
        else if ((c & 0xF0) == 0xE0) { n = 2; }
        else if ((c & 0xF8) == 0xF0) { if (c > 0xF4) return false; n = 3; }
        else return false;
        ++p;
        for (int i = 0; i < n; ++i)
        {
            if ((*p & 0xC0) != 0x80) return false;
            ++p;
        }
    }
    return true;
}

std::string ToUtf8Auto(const char* s)
{
    if (!s) return std::string();
    if (IsValidUtf8(s)) return std::string(s);
    return GbkToUtf8(s);
}

// ---------------------------------------------------------------
//  SDL2_mixer 初始化（幂等）
//  登录页的角色音效、按钮音效都走 AudioTrack，而 AudioTrack 依赖 mixer 已打开。
//  原来 Mix_OpenAudio 只在 ShowMapBlocks（进游戏后）里调，登录阶段所有音效
//  都会因为 mixer 没起而失败。这里提前到程序启动，并且可以重复调用。
// ---------------------------------------------------------------
#include <SDL2/SDL.h>
#include <SDL2/SDL_mixer.h>

bool EnsureAudioInit()
{
    int    freq = 0, chans = 0;
    Uint16 fmt  = 0;
    if (Mix_QuerySpec(&freq, &fmt, &chans) > 0) return true;   // 已经开着

    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0)
    {
        Log("[AUDIO] SDL_InitSubSystem(AUDIO) 失败: %s\n", SDL_GetError());
        return false;
    }
    if (Mix_OpenAudio(44100, MIX_DEFAULT_FORMAT, 2, 2048) < 0)
    {
        Log("[AUDIO] Mix_OpenAudio 失败: %s\n", Mix_GetError());
        return false;
    }
    Mix_QuerySpec(&freq, &fmt, &chans);
    Log("[AUDIO] mixer 就绪: %d Hz, %d 声道, fmt=0x%04X\n", freq, chans, (unsigned)fmt);
    return true;
}
