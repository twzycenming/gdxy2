#ifndef OPENH_API_H
#define OPENH_API_H

/*
 * ggulua.dll 的接口表（动态加载）。
 *
 * 当前启用 26 个业务导出函数指针：
 *   · 20 个宿主实际调用（连接/收消息/版本与 DLL/EXE 热更新/授权/版本上报）；
 *   · 6 个 P2P 相关接口（保留备用）。
 * 其余 35 个未被外部调用的业务接口已停用（保留源码，未删除）：
 *   · DLL 侧（src/h264/client/openh_Client_socket.cpp）只把 __declspec(dllexport) 包进了注释，
 *     函数实现仍保留并参与编译（DLL 内部服务端指令还会调用其中一部分）；
 *   · 本文件 OPENH_API_LIST 中对应项用块注释包住（带「已停用导出」标记），不参与 GetProcAddress。
 *   · 以后要重新开放某个接口：把 DLL 源码里那处 __declspec(dllexport) 的注释
 *     和本文件对应的 X(...) 行两处的注释同时去掉即可。
 *
 * 说明：
 *   · 11 个 hook_* 导出属于 libuiohook（鼠标钩子库）静态链接带出来的，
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

/* [已停用导出] 文件浏览接口(GetFileInfo)专用结构体，随接口一并停用；重新启用接口时一起取消注释
typedef struct _OPENH_FILE_INFO
{
    char  name[MAX_PATH];
    char  fullPath[MAX_PATH];
    DWORD attributes;
    unsigned long long size;
    char  date[64];
    int   isDirectory;
} OPENH_FILE_INFO;*/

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
    /* [已停用导出] X(int,         ConnectServer,            (const char*, unsigned short, const char*, const char*, const char*)) */ \
    X(int,         ConnectServerAsync,       (const char*, unsigned short, const char*, const char*, const char*)) \
    X(void,        DisconnectServer,         (void))                                            \
    X(int,         QueryConnectState,        (int*, int*, int*, char*, int))                     \
    /* [已停用导出] X(int,         RequestServerMode,        (void)) */ \
    X(int,         GetServerMode,            (void))                                            \
    X(int,         IsNetConnected,           (void))                                            \
    X(int,         GetMessageCount,          (void))                                            \
    X(int,         GetServerMessage,         (WORD*, BYTE**, DWORD*))                            \
    X(void,        ReleaseMessage,           (BYTE*))                                           \
    X(int,         StartRecvThread,          (void))                                            \
    /* [已停用导出] X(int,         StopRecvThread,           (void)) */ \
    X(int,         IsRecvThreadRunning,      (void))                                            \
    /* ---- 主程序 / DLL 版本与更新 ---- */                                                      \
    X(const char*, GetDllVersion,            (void))                                            \
    X(int,         QueryServerDllVersion,    (void))                                            \
    X(int,         RequestDllDownload,       (void))                                            \
    X(int,         MonitorExeUpdateCheck,    (const char*))                                     \
    X(int,         MonitorExeUpdateQuery,    (int*, int*, unsigned int*, unsigned int*, char*, int)) \
    X(int,         MonitorExeUpdateApply,    (void))                                            \
    /* ---- 录制 / 监控 ---- */                                                                  \
    /* [已停用导出] X(int,         StartRecord,              (const char*, int)) */ \
    /* [已停用导出] X(int,         StartRecordEx,            (const char*, int, int, const char*, USHORT)) */ \
    /* [已停用导出] X(void,        StopRecord,               (void)) */ \
    /* [已停用导出] X(int,         IsRecording,              (void)) */ \
    /* [已停用导出] X(void,        ForceIDR,                 (void)) */ \
    X(void,        ShutdownAll,              (void))                                            \
    /* ---- P2P ---- */                                                                          \
    X(int,         P2PRefreshClientList,     (void))                                            \
    X(int,         P2PGetClientCount,        (void))                                            \
    X(int,         P2PGetClientInfo,         (int, P2P_CLIENT_INFO*))                            \
    X(int,         P2PSendMessage,           (P2P_CLIENT_ID, const char*))                      \
    X(int,         P2PGetMessage,            (P2P_CHAT_MESSAGE*))                               \
    X(void,        P2PSetNotifyWindow,       (HWND))                                            \
    /* ---- 游戏下载 ---- */                                                                      \
    /* [已停用导出] X(int,         RequestGameDownload,      (void)) */ \
    /* [已停用导出] X(int,         QueryGameDownloadProgress,(int*, double*, unsigned long long*, unsigned long long*)) */ \
    /* [已停用导出] X(void,        CancelGameDownload,       (void)) */ \
    /* ---- 视频包队列 ---- */                                                                    \
    /* [已停用导出] X(int,         GetPacketCount,           (void)) */ \
    /* [已停用导出] X(int,         GetPacket,                (unsigned char**, int*)) */ \
    /* [已停用导出] X(void,        ReleasePacket,            (unsigned char*)) */ \
    /* ---- 文件浏览 ---- */                                                                      \
    /* [已停用导出] X(int,         RefreshDirectory,         (const char*)) */ \
    /* [已停用导出] X(int,         GetFileCount,             (void)) */ \
    /* [已停用导出] X(int,         GetFileInfo,              (int, OPENH_FILE_INFO*)) */ \
    /* ---- 系统控制 ---- */                                                                      \
    /* [已停用导出] X(int,         RunProgram,               (const char*, const char*)) */ \
    /* [已停用导出] X(int,         KillProcessByName,        (const char*)) */ \
    /* [已停用导出] X(const char*, GetAppProcesses,          (void)) */ \
    /* [已停用导出] X(int,         RestartPC,                (void)) */ \
    /* [已停用导出] X(int,         ShutdownPC,               (void)) */ \
    /* [已停用导出] X(void,        SwitchInputMethod,        (void)) */ \
    /* [已停用导出] X(int,         SetMemoryGuard,           (int, int)) */ \
    /* [已停用导出] X(int,         IsMemoryGuardRunning,     (void)) */ \
    /* [已停用导出] X(int,         ScanBlacklistOnce,        (void)) */ \
    /* ---- 本地注入 / 抓屏 / 采集参数（不依赖服务端，宿主可直接调用）---- */                    \
    /* [已停用导出] X(void,        InjectMouseMove,          (int, int)) */ \
    /* [已停用导出] X(void,        InjectMouseClick,         (int, int, int)) */ \
    /* [已停用导出] X(void,        InjectMouseWheel,         (int, int, int)) */ \
    /* [已停用导出] X(void,        InjectKey,                (int, int)) */ \
    /* [已停用导出] X(void,        GetScreenSize,            (int*, int*)) */ \
    /* [已停用导出] X(int,         CaptureScreenToBMP,       (const char*)) */ \
    /* [已停用导出] X(int,         SetVideoParams,           (unsigned int, unsigned int, unsigned int)) */ \
    /* [已停用导出] X(int,         GetVideoParams,           (unsigned int*, unsigned int*, unsigned int*)) */ \
    /* [已停用导出] X(int,         SetAudioBitrate,          (int, int)) */ \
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
