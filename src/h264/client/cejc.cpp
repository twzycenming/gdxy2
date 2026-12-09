//cejc.cpp

#include <string>
#include <vector>
#include <windows.h>
#include <tlhelp32.h>
#include <cstring>
#include <cstdio>
#include <atomic>

// ==================== 全局变量 ====================
static std::atomic<bool> g_monitorRunning(false);
static HANDLE g_monitorThread = NULL;
static HANDLE g_stopEvent = NULL;
static int    g_checkIntervalMs = 2000;

// ==================== 黑名单 ====================
static const char* g_blacklist[] = {
    "cheatengine-x86_64.exe", "cheatengine-i386.exe", "cheatengine.exe",
    "artmoney.exe", "artmoneypro.exe",
    "wpepro.exe", "wpepro0.9.exe", "wireshark.exe", "tshark.exe",
    "fiddler.exe", "charles.exe", "sniffpass.exe", "smartsniffer.exe",
    "packetmon.exe", "winsockexpert.exe",
    "ollydbg.exe", "x64dbg.exe", "x32dbg.exe",
    "ida.exe", "ida64.exe", "idaq.exe", "idaq64.exe", "gdb.exe", "windbg.exe",
    "gameguardian.exe", "gameconqueror.exe", "scanmem.exe", "pcheat.exe",
    "speedhack.exe", "speedgear.exe", "variablespeed.exe",
    "processhacker.exe", "procexp.exe", "procexp64.exe",
    "ceoverlay.exe", "dbvm.exe",
    NULL
};

struct SnapParam {
    HANDLE hSnap;
};

static DWORD WINAPI SafeSnapProc(LPVOID p) {
    SnapParam* param = (SnapParam*)p;
    param->hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    return 0;
}

static HANDLE SafeCreateProcessSnapshot(DWORD timeoutMs) {
    SnapParam param = { INVALID_HANDLE_VALUE };
    HANDLE hThread = CreateThread(NULL, 0, SafeSnapProc, &param, 0, NULL);
    if (!hThread) return INVALID_HANDLE_VALUE;
    DWORD waitRet = WaitForSingleObject(hThread, timeoutMs);
    CloseHandle(hThread);
    if (waitRet == WAIT_TIMEOUT) {
        return INVALID_HANDLE_VALUE;
    }
    return param.hSnap;
}

// ==================== 工具函数 ====================
static void toLowerStr(char* dst, const char* src, size_t maxLen) {
    size_t i;
    for (i = 0; i < maxLen - 1 && src[i] != '\0'; i++) {
        dst[i] = (char)tolower((unsigned char)src[i]);
    }
    dst[i] = '\0';
}

static bool isBlacklisted(const char* processName) {
    char lowerName[260];
    toLowerStr(lowerName, processName, sizeof(lowerName));
    for (int i = 0; g_blacklist[i] != NULL; i++) {
        if (strcmp(lowerName, g_blacklist[i]) == 0) return true;
    }
    return false;
}

// ==================== 扫描并杀死黑名单进程 ====================
static int scanAndKillBlacklist() {
    int totalKilled = 0;
    HANDLE hSnapshot = SafeCreateProcessSnapshot(3000);
    if (hSnapshot == INVALID_HANDLE_VALUE) {
        return 0;
    }
    PROCESSENTRY32 pe;
    pe.dwSize = sizeof(PROCESSENTRY32);
    if (Process32First(hSnapshot, &pe)) {
        do {
            if (pe.th32ProcessID == 0 || pe.th32ProcessID == 4) continue;
            if (isBlacklisted(pe.szExeFile)) {
                HANDLE hProcess = OpenProcess(PROCESS_TERMINATE, FALSE, pe.th32ProcessID);
                if (hProcess != NULL) {
                    if (TerminateProcess(hProcess, 1)) totalKilled++;
                    CloseHandle(hProcess);
                }
            }
        } while (Process32Next(hSnapshot, &pe));
    }
    CloseHandle(hSnapshot);

    char msg[128];
    snprintf(msg, sizeof(msg), "[scanAndKill] EXIT killed=%d", totalKilled);
    return totalKilled;
}

// ==================== 监控线程 ====================
static DWORD WINAPI MonitorThreadProc(LPVOID lpParam) {
    (void)lpParam;
    while (g_monitorRunning.load()) {
        scanAndKillBlacklist();//定时查杀恶意进程
        WaitForSingleObject(g_stopEvent, (DWORD)g_checkIntervalMs);
    }
    return 0;
}

// ==================== 自动初始化线程====================
static DWORD WINAPI InitThreadProc(LPVOID lpParam) {
    (void)lpParam;
    Sleep(500);
    if (!g_monitorRunning.load()) {
        g_stopEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
        if (g_stopEvent) {
            g_monitorRunning.store(true);
            g_monitorThread = CreateThread(NULL, 0, MonitorThreadProc, NULL, 0, NULL);
            if (g_monitorThread) {
                SetThreadPriority(g_monitorThread, THREAD_PRIORITY_BELOW_NORMAL);
            } else {
                g_monitorRunning.store(false);
                CloseHandle(g_stopEvent);
                g_stopEvent = NULL;
            }
        }
    }
    return 0;
}

// ==================== 权限与窗口枚举 ====================
static BOOL EnableShutdownPrivilege() {
    HANDLE hToken;
    TOKEN_PRIVILEGES tkp;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &hToken))
        return FALSE;
    LookupPrivilegeValue(NULL, SE_SHUTDOWN_NAME, &tkp.Privileges[0].Luid);
    tkp.PrivilegeCount = 1;
    tkp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    AdjustTokenPrivileges(hToken, FALSE, &tkp, 0, NULL, 0);
    CloseHandle(hToken);
    return (GetLastError() == ERROR_SUCCESS);
}

struct EnumWndData {
    DWORD pid;
    BOOL  hasVisible;
};

static BOOL CALLBACK EnumWndProc(HWND hwnd, LPARAM lParam) {
    EnumWndData* data = (EnumWndData*)lParam;
    DWORD wndPid = 0;
    GetWindowThreadProcessId(hwnd, &wndPid);
    if (wndPid == data->pid && IsWindowVisible(hwnd) && GetWindowTextLengthA(hwnd) > 0) {
        data->hasVisible = TRUE;
        return FALSE;
    }
    return TRUE;
}

//切换输入法
void qhsrf() {
    keybd_event(VK_CONTROL, 0, 0, 0);
    keybd_event(VK_SPACE, 0, 0, 0);
    keybd_event(VK_SPACE, 0, KEYEVENTF_KEYUP, 0);
    keybd_event(VK_CONTROL, 0, KEYEVENTF_KEYUP, 0);
}
//结束进程
int jsjc(const char* processName) {
    char msg[256];
    snprintf(msg, sizeof(msg), "[jsjc] ENTER target='%s'", processName ? processName : "NULL");
    if (!processName) return 0;
    int killedCount = 0;
    HANDLE hSnapshot = SafeCreateProcessSnapshot(3000);
    if (hSnapshot == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32 pe = {sizeof(PROCESSENTRY32)};
    if (Process32First(hSnapshot, &pe)) {
        do {
            if (_stricmp(pe.szExeFile, processName) == 0) {
                HANDLE hProcess = OpenProcess(PROCESS_TERMINATE, FALSE, pe.th32ProcessID);
                if (hProcess != NULL) {
                    if (TerminateProcess(hProcess, 0)) killedCount++;
                    CloseHandle(hProcess);
                }
            }
        } while (Process32Next(hSnapshot, &pe));
    }
    CloseHandle(hSnapshot);
    snprintf(msg, sizeof(msg), "[jsjc] EXIT killed=%d", killedCount);
    return killedCount;
}
//重启电脑
int restartPC() {
    EnableShutdownPrivilege();
    if (ExitWindowsEx(EWX_REBOOT | EWX_FORCE, 0)) return 1;
    return 0;
}
//关闭电脑
int shutdownPC() {
    EnableShutdownPrivilege();
    if (ExitWindowsEx(EWX_SHUTDOWN | EWX_POWEROFF | EWX_FORCE, 0)) return 1;
    return 0;
}
//执行程序
int runProgram(const char* filePath, const char* progType) {
    if (!filePath || strlen(filePath) == 0) return 0;
    DWORD attr = GetFileAttributesA(filePath);
    if (attr == INVALID_FILE_ATTRIBUTES) return 0;
    char workDir[MAX_PATH] = {0};
    strncpy(workDir, filePath, sizeof(workDir) - 1);
    char* lastSlash = strrchr(workDir, '\\');
    if (lastSlash) *lastSlash = '\0';
    else workDir[0] = '\0';
    const char* type = (progType && strlen(progType) > 0) ? progType : "exe";
    HINSTANCE hInst = NULL;
    if (_stricmp(type, "exe") == 0) {
        hInst = ShellExecuteA(NULL,"open",filePath,NULL,workDir[0] ? workDir : NULL,SW_SHOWNORMAL);
    } else if (_stricmp(type, "bat") == 0 || _stricmp(type, "cmd") == 0) {
        char cmdLine[MAX_PATH + 32] = {0};
        snprintf(cmdLine, sizeof(cmdLine), "cmd.exe /c \"%s\"", filePath);
        STARTUPINFOA si = { sizeof(STARTUPINFOA) };
        si.dwFlags = STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        PROCESS_INFORMATION pi = {0};
        BOOL ok = CreateProcessA(NULL, cmdLine, NULL, NULL, FALSE,CREATE_NO_WINDOW, NULL,workDir[0] ? workDir : NULL, &si, &pi);
        if (ok) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            hInst = (HINSTANCE)33;
        } else {
            hInst = (HINSTANCE)(LONG_PTR)GetLastError();
        }
    } else if (_stricmp(type, "vbs") == 0 || _stricmp(type, "vbe") == 0) {
        char params[MAX_PATH + 16] = {0};
        snprintf(params, sizeof(params), "\"%s\"", filePath);
        hInst = ShellExecuteA(NULL, "open", "wscript.exe", params,workDir[0] ? workDir : NULL, SW_SHOWNORMAL);
    } else if (_stricmp(type, "ps1") == 0) {
        char params[MAX_PATH + 64] = {0};
        snprintf(params, sizeof(params), "-ExecutionPolicy Bypass -File \"%s\"", filePath);
        hInst = ShellExecuteA(NULL, "open", "powershell.exe", params,workDir[0] ? workDir : NULL, SW_SHOWNORMAL);
    } else if (_stricmp(type, "py") == 0) {
        char params[MAX_PATH + 16] = {0};
        snprintf(params, sizeof(params), "\"%s\"", filePath);
        hInst = ShellExecuteA(NULL, "open", "python.exe", params,workDir[0] ? workDir : NULL, SW_SHOWNORMAL);
    } else {
        hInst = ShellExecuteA(NULL, "open", filePath, NULL,workDir[0] ? workDir : NULL, SW_SHOWNORMAL);
    }
    if ((LONG_PTR)hInst <= 32) return 0;
    return 1;
}
//查看前台所有进程
const char* getAppProcesses() {
    static std::string result;
    result.clear();
    result.reserve(4096);
    HANDLE hSnapshot = SafeCreateProcessSnapshot(3000);
    if (hSnapshot == INVALID_HANDLE_VALUE) {
        return "";
    }
    PROCESSENTRY32 pe;
    pe.dwSize = sizeof(PROCESSENTRY32);
    if (Process32First(hSnapshot, &pe)) {
        do {
            if (pe.th32ProcessID == 0 || pe.th32ProcessID == 4) continue;
            EnumWndData data = { pe.th32ProcessID, FALSE };
            EnumWindows(EnumWndProc, (LPARAM)&data);
            if (data.hasVisible) {
                char windowTitle[512] = {0};
                HWND hwnd = GetTopWindow(NULL);
                while (hwnd) {
                    DWORD wndPid = 0;
                    GetWindowThreadProcessId(hwnd, &wndPid);
                    if (wndPid == pe.th32ProcessID && IsWindowVisible(hwnd)) {
                        int len = GetWindowTextLengthA(hwnd);
                        if (len > 0) {
                            GetWindowTextA(hwnd, windowTitle, sizeof(windowTitle));
                            break;
                        }
                    }
                    hwnd = GetNextWindow(hwnd, GW_HWNDNEXT);
                }
                char line[1024];
                snprintf(line, sizeof(line), "%lu|%s|%s\n",
                            (unsigned long)pe.th32ProcessID,
                            pe.szExeFile,
                            windowTitle);
                result += line;
            }
        } while (Process32Next(hSnapshot, &pe));
    }
    CloseHandle(hSnapshot);
    return result.c_str();
}
//启动查杀线程
int startMemoryGuard(int enable, int intervalMs) {
    if (enable == 1) {
        if (g_monitorRunning.load()) return -1;
        if (intervalMs > 0) g_checkIntervalMs = intervalMs;
        g_stopEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
        if (!g_stopEvent) return 0;
        g_monitorRunning.store(true);
        g_monitorThread = CreateThread(NULL, 0, MonitorThreadProc, NULL, 0, NULL);
        if (!g_monitorThread) {
            g_monitorRunning.store(false);
            CloseHandle(g_stopEvent);
            g_stopEvent = NULL;
            return 0;
        }
        SetThreadPriority(g_monitorThread, THREAD_PRIORITY_BELOW_NORMAL);
        return 1;
    } else {
        if (!g_monitorRunning.load()) return -1;
        g_monitorRunning.store(false);
        if (g_stopEvent) SetEvent(g_stopEvent);
        if (g_monitorThread) {
            WaitForSingleObject(g_monitorThread, 5000);
            CloseHandle(g_monitorThread);
            g_monitorThread = NULL;
        }
        if (g_stopEvent) {
            CloseHandle(g_stopEvent);
            g_stopEvent = NULL;
        }
        return 1;
    }
}
//线程状态
int isMemoryGuardRunning() {
    return g_monitorRunning.load() ? 1 : 0;
}
//手动查杀恶意进程
int scanOnce() {
    return scanAndKillBlacklist();
}

//后台查杀线程初始化
void cejc_init() {
    HANDLE hInitThread = CreateThread(NULL, 0, InitThreadProc, NULL, 0, NULL);
    if (hInitThread) CloseHandle(hInitThread);
}

//后台查杀线程关闭
void cejc_cleanup() {
    if (g_monitorRunning.load()) {
        g_monitorRunning.store(false);
        if (g_stopEvent) SetEvent(g_stopEvent);
        if (g_monitorThread) {
            WaitForSingleObject(g_monitorThread, 3000);
            CloseHandle(g_monitorThread);
            g_monitorThread = NULL;
        }
        if (g_stopEvent) {
            CloseHandle(g_stopEvent);
            g_stopEvent = NULL;
        }
    }
}