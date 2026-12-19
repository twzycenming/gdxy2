#ifndef OPENH_API_H
#define OPENH_API_H

/*
 * openh.dll 的接口表（动态加载）。
 *
 * 本次只做「连接服务器 / 主程序版本自更新 / DLL 热更新」三块功能，
 * 但这里把 DLL 全部业务导出都声明成函数指针：
 *   · 现在 : Client 类只封装上面三块；
 *   · 以后 : 直接用 openh::Client::Get().api()->XXX(...) 就能调任意接口，
 *            不需要再改加载器。
 *
 * 说明：
 *   · 9 个 hook_* 导出属于 libuiohook（鼠标钩子库）静态链接带出来的，
 *     不是本项目业务接口，这里不声明。
 *   · 结构体必须与 DLL 内部定义逐字节一致。
 */

#include <windows.h>

typedef unsigned long long P2P_CLIENT_ID;

struct P2P_CHAT_MESSAGE
{
    P2P_CLIENT_ID senderId;
    char senderAccount[64];
    char text[4097];
};

struct P2P_CLIENT_INFO
{
    P2P_CLIENT_ID clientId;
    char account[64];
};

typedef struct _OPENH_FILE_INFO
{
    char  name[MAX_PATH];
    char  fullPath[MAX_PATH];
    DWORD attributes;
    unsigned long long size;
    char  date[64];
    int   isDirectory;
} OPENH_FILE_INFO;

/*
 * 主程序身份标识：must 出现在 was_test.exe 的字节流里（main.cpp 用
 * __attribute__((used)) 硬留一份明文常量）。
 * 桥接层在替换 exe 之前会在下载到的 monitor_update.exe 里搜这个串，
 * 搜不到就判定"服务端下发的不是本程序"并拒绝替换 —— 服务端 SERVER_EXE_FILE
 * 现在还是 monitor_client.exe，没有这层校验就会把游戏本体换成监控客户端。
 */
#define OPENH_EXE_MAGIC "GDXY2-WAS-TEST-EXE-2026"

/* ---- 业务导出：每个都用 cdecl（DLL 里是 extern "C" 默认 cdecl）---- */
#define OPENH_API_LIST(X)                                                                       \
    X(int,         ConnectServer,            (const char*, unsigned short, const char*, const char*, const char*)) \
    X(int,         ConnectServerAsync,       (const char*, unsigned short, const char*, const char*, const char*)) \
    X(void,        DisconnectServer,         (void))                                            \
    X(int,         QueryConnectState,        (int*, int*, int*, char*, int))                     \
    X(int,         RequestServerMode,        (void))                                            \
    X(int,         GetServerMode,            (void))                                            \
    X(int,         IsNetConnected,           (void))                                            \
    X(int,         GetMessageCount,          (void))                                            \
    X(int,         GetServerMessage,         (WORD*, BYTE**, DWORD*))                            \
    X(void,        ReleaseMessage,           (BYTE*))                                           \
    X(int,         StartRecvThread,          (void))                                            \
    X(int,         StopRecvThread,           (void))                                            \
    X(int,         IsRecvThreadRunning,      (void))                                            \
    /* ---- 主程序 / DLL 版本与更新 ---- */                                                      \
    X(const char*, GetDllVersion,            (void))                                            \
    X(int,         QueryServerDllVersion,    (void))                                            \
    X(int,         RequestDllDownload,       (void))                                            \
    X(int,         MonitorExeUpdateCheck,    (const char*))                                     \
    X(int,         MonitorExeUpdateQuery,    (int*, int*, unsigned int*, unsigned int*, char*, int)) \
    X(int,         MonitorExeUpdateApply,    (void))                                            \
    /* ---- 录制 / 监控 ---- */                                                                  \
    X(int,         StartRecord,              (const char*, int))                                \
    X(int,         StartRecordEx,            (const char*, int, int, const char*, USHORT))       \
    X(void,        StopRecord,               (void))                                            \
    X(int,         IsRecording,              (void))                                            \
    X(void,        ForceIDR,                 (void))                                            \
    X(void,        ShutdownAll,              (void))                                            \
    /* ---- P2P ---- */                                                                          \
    X(int,         P2PRefreshClientList,     (void))                                            \
    X(int,         P2PGetClientCount,        (void))                                            \
    X(int,         P2PGetClientInfo,         (int, P2P_CLIENT_INFO*))                            \
    X(int,         P2PSendMessage,           (P2P_CLIENT_ID, const char*))                      \
    X(int,         P2PGetMessage,            (P2P_CHAT_MESSAGE*))                               \
    X(void,        P2PSetNotifyWindow,       (HWND))                                            \
    /* ---- 游戏下载 ---- */                                                                      \
    X(int,         RequestGameDownload,      (void))                                            \
    X(int,         QueryGameDownloadProgress,(int*, double*, unsigned long long*, unsigned long long*)) \
    X(void,        CancelGameDownload,       (void))                                            \
    /* ---- 视频包队列 ---- */                                                                    \
    X(int,         GetPacketCount,           (void))                                            \
    X(int,         GetPacket,                (unsigned char**, int*))                           \
    X(void,        ReleasePacket,            (unsigned char*))                                  \
    /* ---- 文件浏览 ---- */                                                                      \
    X(int,         RefreshDirectory,         (const char*))                                     \
    X(int,         GetFileCount,             (void))                                            \
    X(int,         GetFileInfo,              (int, OPENH_FILE_INFO*))                            \
    /* ---- 系统控制 ---- */                                                                      \
    X(int,         RunProgram,               (const char*, const char*))                         \
    X(int,         KillProcessByName,        (const char*))                                     \
    X(const char*, GetAppProcesses,          (void))                                            \
    X(int,         RestartPC,                (void))                                            \
    X(int,         ShutdownPC,               (void))                                            \
    X(void,        SwitchInputMethod,        (void))                                            \
    X(int,         SetMemoryGuard,           (int, int))                                        \
    X(int,         IsMemoryGuardRunning,     (void))                                            \
    X(int,         ScanBlacklistOnce,        (void))                                            \
    /* ---- 本地注入 / 抓屏 / 采集参数（不依赖服务端，宿主可直接调用）---- */                    \
    X(void,        InjectMouseMove,          (int, int))                                        \
    X(void,        InjectMouseClick,         (int, int, int))                                   \
    X(void,        InjectMouseWheel,         (int, int, int))                                   \
    X(void,        InjectKey,                (int, int))                                        \
    X(void,        GetScreenSize,            (int*, int*))                                      \
    X(int,         CaptureScreenToBMP,       (const char*))                                     \
    X(int,         SetVideoParams,           (unsigned int, unsigned int, unsigned int))        \
    X(int,         GetVideoParams,           (unsigned int*, unsigned int*, unsigned int*))     \
    X(int,         SetAudioBitrate,          (int, int))                                      \
    /* ---- 本机唯一硬盘标识（离线授权 / 服务端授权键）---- */                               \
    X(int,         GetDiskUniqueId,          (char*, int))                                  \
    /* ---- 离线授权状态回报（服务端 GM 窗口据此显示 已授权/硬盘ID|天数）---- */             \
    X(int,         SetOfflineAuthStatus,     (int, int))                                    \
    /* ---- 客户端 exe 版本号（登录上报给服务端在线列表）---- */                                \
    X(void,        SetClientVersion,         (const char*))

#define OPENH_TYPEDEF(RET, NAME, ARGS) typedef RET (__cdecl *PFN_##NAME) ARGS;
OPENH_API_LIST(OPENH_TYPEDEF)
#undef OPENH_TYPEDEF

struct OpenhApi
{
#define OPENH_MEMBER(RET, NAME, ARGS) PFN_##NAME NAME;
    OPENH_API_LIST(OPENH_MEMBER)
#undef OPENH_MEMBER

    HMODULE module;          /* LoadLibrary 得到的句柄，未加载时 NULL */
    int     missing;         /* GetProcAddress 失败的个数（0 = 全齐） */
    char    path[MAX_PATH];  /* 实际加载的 DLL 绝对路径 */
};

/*
 * 加载 / 卸载。
 *   dllPath 可为空：按 exe 目录 → h264 子目录 → src\h264 子目录 → 系统搜索顺序查找。
 *   返回 true 表示 LoadLibrary 成功；即使有少量导出缺失也会返回 true，
 *   out->missing 记录缺失个数（用关键接口前请检查对应指针非空）。
 */
bool OpenhLoad(const char* dllPath, OpenhApi* out, char* errText, int errLen);
void OpenhUnload(OpenhApi* api);

/* 取当前进程 exe 所在目录（含尾反斜杠） */
void OpenhGetExeDir(char* out, int size);

#endif /* OPENH_API_H */
