#include "h264_bridge.h"
#include "openh_client.h"
#include "openh_api.h"

#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <string>

#ifndef GDXY2_APP_VERSION
#define GDXY2_APP_VERSION "1.0.0"
#endif

static HANDLE          g_thread  = NULL;
static HANDLE          g_stopEvt = NULL;
static volatile LONG   g_inited  = 0;
static std::string     g_err;

static char g_textBuf[256];
static char g_errBuf[512];

static DWORD WINAPI WorkerProc(LPVOID)
{
    while (WaitForSingleObject(g_stopEvt, 1000) == WAIT_TIMEOUT)
    {
        openh::Client::Get().Tick();
    }
    return 0;
}

static std::string ResolveIni(const char* iniPath)
{
    if (!iniPath || !iniPath[0])
        return std::string("gdxy2.ini");

    if (strchr(iniPath, '\\') || strchr(iniPath, '/') || (iniPath[1] == ':'))
        return std::string(iniPath);

    char exeDir[MAX_PATH] = { 0 };
    OpenhGetExeDir(exeDir, sizeof(exeDir));
    std::string p = exeDir;
    p += iniPath;
    return p;
}

static std::string ReadStr(const std::string& ini, const char* sec, const char* key, const char* def)
{
    char buf[512] = { 0 };
    GetPrivateProfileStringA(sec, key, def ? def : "", buf, (DWORD)sizeof(buf), ini.c_str());
    return std::string(buf);
}

static int ReadInt(const std::string& ini, const char* sec, const char* key, int def)
{
    return (int)GetPrivateProfileIntA(sec, key, def, ini.c_str());
}

/* ---------------------------------------------------------------------------
 * 服务端连接参数改为编译进 exe，不再从 gdxy2.ini 读（Host/Port/Account/Password/Yzm
 * 五个键已废弃，ini 里写了也不生效）。目的：
 *   1) 不在 ini 里放明文 IP / 账号 / 口令 / 验证码，别人拿到安装目录也看不到；
 *   2) 换服务器只需要改这里 + 重编，不用逐台改配置。
 * 值按字节 XOR 混淆存放，运行时解码，避免用记事本/strings 直接搜到明文。
 * ★ 改端口/账号等：用 tools\inc加密 里的脚本或按同样方式重算字节表，别直接写明文。
 * ------------------------------------------------------------------------- */
namespace {

const unsigned char kXorKey = 0x5B;

template <size_t N>
static std::string Unseal(const unsigned char (&enc)[N])
{
    std::string s(N ? N - 1 : 0, '\0');
    for (size_t i = 0; i + 1 < N; ++i) s[i] = (char)(enc[i] ^ kXorKey);
    return s;
}

const unsigned char kEncHost[] = { 0x6A, 0x6B, 0x6D, 0x75, 0x6E, 0x68, 0x75, 0x6A, 0x6A, 0x62, 0x75, 0x63, 0x63, 0x00 };
const unsigned char kEncAccount[] = { 0x21, 0x33, 0x3A, 0x35, 0x3C, 0x28, 0x3A, 0x35, 0x00 };
const unsigned char kEncPassword[] = { 0x6A, 0x69, 0x68, 0x6F, 0x6E, 0x6D, 0x00 };
const unsigned char kEncYzm[] = { 0x38, 0x3E, 0x35, 0x21, 0x2E, 0x34, 0x36, 0x32, 0x35, 0x3C, 0x1B, 0x69, 0x6B, 0x69, 0x6D, 0x00 };
const unsigned char kEncPort[] = { 0x6C, 0x7E };   /* 小端：0x2537 = 9527 */

}  // namespace

int H264_Init(const char* iniPath)
{
    if (InterlockedCompareExchange(&g_inited, 1, 0) != 0)
        return H264_Ready() ? 1 : 0;

    std::string ini = ResolveIni(iniPath);

    if (ReadInt(ini, "H264", "Enable", 1) == 0)
    {
        g_err = "配置 [H264] Enable=0，已跳过 ggulua.dll 加载";
        return 0;
    }

    openh::BridgeConfig cfg;
    cfg.dllPath        = ReadStr(ini, "H264", "DllPath", "ggulua.dll");
    /* 旧配置兼容：历史版本 ini 写的是 openh.dll，统一按新文件名 ggulua.dll 加载 */
    if (cfg.dllPath.empty() || _stricmp(cfg.dllPath.c_str(), "openh.dll") == 0)
        cfg.dllPath = "ggulua.dll";
    /* 连接参数一律用编译内置值，忽略 ini 里的 Host/Port/Account/Password/Yzm */
#ifdef GDXY2_RELEASE
    /* 正式版（was_test_rel.exe）：连内置的线上服务器地址，保持不变 */
    cfg.host           = Unseal(kEncHost);
#else
    /* 调试版（was_test.exe）：固定连本机 127.0.0.1，方便本地起 openh_Server 验证链路 */
    cfg.host           = "127.0.0.1";
#endif
    cfg.port           = (unsigned short)((kEncPort[0] ^ kXorKey) |
                                          ((kEncPort[1] ^ kXorKey) << 8));
    cfg.account        = Unseal(kEncAccount);
    cfg.password       = Unseal(kEncPassword);
    cfg.yzm            = Unseal(kEncYzm);
    cfg.exeVersion     = ReadStr(ini, "H264", "ExeVersion", GDXY2_APP_VERSION);
    cfg.autoConnect    = ReadInt(ini, "H264", "AutoConnect", 1) != 0;
    cfg.autoUpdateExe  = ReadInt(ini, "H264", "AutoUpdateExe", 1) != 0;
    cfg.autoUpdateDll  = ReadInt(ini, "H264", "AutoUpdateDll", 1) != 0;
    cfg.connectRetryMs = (unsigned)ReadInt(ini, "H264", "ConnectRetryMs", 5000);
    cfg.versionCheckMs = (unsigned)ReadInt(ini, "H264", "VersionCheckMs", 60000);

    if (cfg.exeVersion.empty())
        cfg.exeVersion = GDXY2_APP_VERSION;

    std::string err;
    if (!openh::Client::Get().Init(cfg, &err))
    {
        g_err = err.empty() ? "ggulua.dll 初始化失败" : err;
        return 0;
    }

    g_stopEvt = CreateEventA(NULL, TRUE, FALSE, NULL);
    if (!g_stopEvt)
    {
        g_err = "创建后台线程事件失败";
        openh::Client::Get().Shutdown();
        return 0;
    }

    g_thread = CreateThread(NULL, 0, WorkerProc, NULL, 0, NULL);
    if (!g_thread)
    {
        g_err = "创建后台线程失败";
        CloseHandle(g_stopEvt);
        g_stopEvt = NULL;
        openh::Client::Get().Shutdown();
        return 0;
    }

    return 1;
}

void H264_Shutdown(void)
{
    if (g_stopEvt)
    {
        SetEvent(g_stopEvt);
        if (g_thread)
        {
            // 必须等后台 Tick 线程真正退出后再 Shutdown/卸载 DLL：
            // 旧代码等 5 秒超时后照样 CloseHandle + Shutdown，Tick 还在 DLL 里时
            // 并发走 ShutdownAll/FreeLibrary，关闭窗口时偶发 APPCRASH（ntdll）。
            DWORD wr = WaitForSingleObject(g_thread, 15000);
            if (wr == WAIT_TIMEOUT)
            {
                OutputDebugStringA("[H264] 后台线程 15 秒未退出，跳过 DLL 清理（进程退出由系统回收）\n");
                return;   // 不 CloseHandle、不 Shutdown，避免和仍在 Tick 的线程并发
            }
            CloseHandle(g_thread);
            g_thread = NULL;
        }
        CloseHandle(g_stopEvt);
        g_stopEvt = NULL;
    }
    openh::Client::Get().Shutdown();
}

int H264_Ready(void)
{
    return openh::Client::Get().Ready() ? 1 : 0;
}

int H264_Connected(void)
{
    return openh::Client::Get().IsConnected() ? 1 : 0;
}

int H264_ConnectState(void)
{
    openh::Status s = openh::Client::Get().GetStatus();
    return s.connectState;
}

int H264_UpdateExe(void)
{
    return openh::Client::Get().CheckExeUpdate() ? 1 : 0;
}

int H264_UpdateDll(void)
{
    return openh::Client::Get().CheckDllUpdate() ? 1 : 0;
}

const OpenhApi* H264_Api(void)
{
    return openh::Client::Get().api();
}

int H264_PollGmCommand(H264_GmCommand* out)
{
    if (!out) return 0;
    openh::GmCommand gc;
    memset(&gc, 0, sizeof(gc));
    if (!openh::Client::Get().PollGmCommand(&gc))
        return 0;
    out->op    = gc.op;
    out->value = gc.value;
    memcpy(out->text, gc.text, sizeof(out->text));
    out->text[sizeof(out->text) - 1] = 0;
    return 1;
}

/* ---- 服务端授权位（GM管理窗口下发；默认未授权，失败关闭）---- */
static volatile LONG g_gmAuthorized = 0;

int H264_GmAuthorized(void)
{
    return InterlockedCompareExchange(&g_gmAuthorized, 0, 0) ? 1 : 0;
}

void H264_SetGmAuthorized(int on)
{
    InterlockedExchange(&g_gmAuthorized, on ? 1 : 0);
}

int H264_GetDiskUniqueId(char* out, int size)
{
    if (out && size > 0) out[0] = 0;
    const OpenhApi* api = H264_Api();
    if (api && api->GetDiskUniqueId)
        return api->GetDiskUniqueId(out, size);
    return 0;
}

int H264_SetOfflineAuthStatus(int valid, int days)
{
    const OpenhApi* api = H264_Api();
    if (api && api->SetOfflineAuthStatus)
        return api->SetOfflineAuthStatus(valid, days);
    return 0;
}

int H264_ExeUpdateReady(void)
{
    return openh::Client::Get().IsExeUpdateReady() ? 1 : 0;
}

int H264_ApplyExeUpdate(void)
{
    return openh::Client::Get().ApplyExeUpdateWhenReady() ? 1 : 0;
}

int H264_ExeUpdateState(void)
{
    return openh::Client::Get().GetStatus().exeUpdateState;
}

/* ---------------- 启动即强制升级（防杀进程绕过） ---------------- */

static bool FileHasMagic(const char* path, const char* magic)
{
    HANDLE h = CreateFileA(path, GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return false;

    const size_t mlen = strlen(magic);
    std::string tail;
    char buf[64 * 1024];
    DWORD got = 0;
    bool found = false;
    while (ReadFile(h, buf, sizeof(buf), &got, NULL) && got > 0)
    {
        tail.append(buf, got);
        if (tail.find(magic) != std::string::npos) { found = true; break; }
        if (tail.size() > mlen * 2) tail.erase(0, tail.size() - mlen * 2);
    }
    CloseHandle(h);
    return found;
}

static bool FileNewer(const char* a, const char* b)
{
    WIN32_FILE_ATTRIBUTE_DATA fa, fb;
    if (!GetFileAttributesExA(a, GetFileExInfoStandard, &fa)) return false;
    if (!GetFileAttributesExA(b, GetFileExInfoStandard, &fb)) return false;
    return CompareFileTime(&fa.ftLastWriteTime, &fb.ftLastWriteTime) > 0;
}

static void UpdLog(const std::string& dir, const char* fmt, ...)
{
    char line[1024] = { 0 };
    va_list ap;
    va_start(ap, fmt);
    _vsnprintf(line, sizeof(line) - 3, fmt, ap);
    va_end(ap);
    strcat(line, "\r\n");

    /* 两处都写：debug.txt 每次启动会被 ClearLog 清掉，upd_force.log 只追加，
       用来事后核对"启动时到底有没有强制升级过" */
    const char* files[2] = { "\\debug.txt", "\\upd_force.log" };
    for (int i = 0; i < 2; ++i)
    {
        const std::string p = dir + files[i];
        HANDLE h = CreateFileA(p.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                               NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h == INVALID_HANDLE_VALUE) continue;
        DWORD w = 0;
        WriteFile(h, line, (DWORD)strlen(line), &w, NULL);
        CloseHandle(h);
    }
}

int H264_ForceApplyPendingUpdate(void)
{
    char exePath[MAX_PATH] = { 0 };
    if (GetModuleFileNameA(NULL, exePath, MAX_PATH) <= 0) return 0;

    std::string exe(exePath);
    size_t slash = exe.find_last_of("\\/");
    if (slash == std::string::npos) return 0;
    const std::string dir  = exe.substr(0, slash);
    const std::string upd  = dir + "\\monitor_update.exe";   /* 与 openh_client.cpp 的 EXE_UPD_FILE_NAME 一致 */
    const std::string bat  = dir + "\\apply_update.bat";
    const std::string old  = exe + ".old";

    if (GetFileAttributesA(upd.c_str()) == INVALID_FILE_ATTRIBUTES)
        return 0;   /* 没有待替换的新版 */

    /* 身份校验：只认带本程序标记的文件，避免把服务端误发的 monitor_client.exe 当新版 */
    if (!FileHasMagic(upd.c_str(), OPENH_EXE_MAGIC))
    {
        UpdLog(dir, "[UPD] 启动检查：%s 不含 %s，删除并继续启动", upd.c_str(), OPENH_EXE_MAGIC);
        DeleteFileA(upd.c_str());
        return 0;
    }

    /* 比本 exe 还旧的残留（例如开发时重新编译了 was_test.exe）→ 删掉，别覆盖新构建 */
    if (!FileNewer(upd.c_str(), exe.c_str()))
    {
        UpdLog(dir, "[UPD] 启动检查：%s 比 was_test.exe 旧，视为残留，删除", upd.c_str());
        DeleteFileA(upd.c_str());
        return 0;
    }

    /* 替换脚本：等本进程退出（按 PID 精确等待，避免多开时被别的实例卡住）
       → 覆盖 was_test.exe（覆盖失败先改名再搬） → 重新拉起游戏 → 删自己 */
    const DWORD pid = GetCurrentProcessId();
    std::string s;
    s += "@echo off\r\n";
    s += "setlocal\r\n";
    s += "set try=0\r\n";
    s += ":wait\r\n";
    s += "tasklist /FI \"PID eq " + std::to_string(pid) + "\" 2>nul | find /I \"" + std::to_string(pid) + "\" >nul\r\n";
    s += "if not errorlevel 1 (\r\n";
    s += "  >nul timeout /t 1 /nobreak\r\n";
    s += "  goto wait\r\n";
    s += ")\r\n";
    s += ":apply\r\n";
    s += "set /a try += 1\r\n";
    s += "if not exist \"" + upd + "\" goto startexe\r\n";
    s += "move /Y \"" + upd + "\" \"" + exe + "\" >nul 2>&1\r\n";
    s += "if errorlevel 1 (\r\n";
    s += "  move /Y \"" + exe + "\" \"" + old + "\" >nul 2>&1\r\n";
    s += "  move /Y \"" + upd + "\" \"" + exe + "\" >nul 2>&1\r\n";
    s += ")\r\n";
    s += "if exist \"" + upd + "\" (\r\n";
    s += "  if %try% GEQ 30 goto startexe\r\n";
    s += "  >nul timeout /t 1 /nobreak\r\n";
    s += "  goto apply\r\n";
    s += ")\r\n";
    s += ":startexe\r\n";
    s += "start \"\" \"" + exe + "\"\r\n";
    s += "if exist \"" + old + "\" del /F /Q \"" + old + "\" >nul 2>&1\r\n";
    s += "del /F /Q \"%~f0\"\r\n";

    HANDLE h = CreateFileA(bat.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE)
    {
        UpdLog(dir, "[UPD] 启动检查：写替换脚本失败（%lu），本次照常启动", (unsigned long)GetLastError());
        return 0;
    }
    DWORD w = 0;
    WriteFile(h, s.data(), (DWORD)s.size(), &w, NULL);
    CloseHandle(h);

    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof(si));
    ZeroMemory(&pi, sizeof(pi));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;

    std::string cmd = "cmd.exe /c \"" + bat + "\"";
    if (!CreateProcessA(NULL, (LPSTR)cmd.c_str(), NULL, NULL, FALSE,
                        CREATE_NO_WINDOW, NULL, dir.c_str(), &si, &pi))
    {
        UpdLog(dir, "[UPD] 启动检查：拉起替换脚本失败（%lu），本次照常启动", (unsigned long)GetLastError());
        DeleteFileA(bat.c_str());
        return 0;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    UpdLog(dir, "[UPD] 启动检查：发现待替换新版（%s 比 was_test.exe 新），强制替换并重启", upd.c_str());
    /* 让脚本先跑起来，随后立刻退出释放文件占用（脚本会等本 PID 消失再动手） */
    Sleep(300);
    ExitProcess(0);
    return 1;   /* 不会到这里 */
}

const char* H264_StatusText(void)
{
    openh::Status s = openh::Client::Get().GetStatus();
    strncpy(g_textBuf, s.text, sizeof(g_textBuf) - 1);
    g_textBuf[sizeof(g_textBuf) - 1] = 0;
    return g_textBuf;
}

const char* H264_LastError(void)
{
    strncpy(g_errBuf, g_err.c_str(), sizeof(g_errBuf) - 1);
    g_errBuf[sizeof(g_errBuf) - 1] = 0;
    return g_errBuf;
}

const char* H264_DllVersion(void)
{
    openh::Status s = openh::Client::Get().GetStatus();
    strncpy(g_textBuf, s.dllVersion, sizeof(g_textBuf) - 1);
    g_textBuf[sizeof(g_textBuf) - 1] = 0;
    return g_textBuf;
}

const char* H264_ServerDllVersion(void)
{
    openh::Status s = openh::Client::Get().GetStatus();
    strncpy(g_textBuf, s.serverDllVersion, sizeof(g_textBuf) - 1);
    g_textBuf[sizeof(g_textBuf) - 1] = 0;
    return g_textBuf;
}

const char* H264_ExeUpdateText(void)
{
    openh::Status s = openh::Client::Get().GetStatus();
    strncpy(g_textBuf, s.exeUpdateText, sizeof(g_textBuf) - 1);
    g_textBuf[sizeof(g_textBuf) - 1] = 0;
    return g_textBuf;
}

int H264_ExeUpdatePercent(void)
{
    return openh::Client::Get().GetStatus().exeUpdatePercent;
}

const char* H264_DllUpdateText(void)
{
    openh::Status s = openh::Client::Get().GetStatus();
    strncpy(g_textBuf, s.dllUpdateText, sizeof(g_textBuf) - 1);
    g_textBuf[sizeof(g_textBuf) - 1] = 0;
    return g_textBuf;
}
