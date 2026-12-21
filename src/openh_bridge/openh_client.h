#ifndef OPENH_CLIENT_H
#define OPENH_CLIENT_H

/*
 * openh::Client —— ggulua.dll 的能力封装（宿主侧）。
 *
 * 本次只实现三块：
 *   1) 连接服务器：DLL 内异步连接（ConnectServerAsync）+ 状态轮询（QueryConnectState），
 *      不占用调用方（游戏主线程 / UI 线程）的时间。
 *   2) 主程序版本自更新：本地 exe 版本 vs 服务端版本，不一致时由 DLL 自动下载
 *      %exe目录%\monitor_update.exe，下载完成后由本类调用 MonitorExeUpdateApply()
 *      交给 DLL 生成替换脚本、退出进程、覆盖 was_test.exe 并重启。
 *   3) DLL 自身热更新：服务端下发 ggulua_update.dll → 本类 ShutdownAll + FreeLibrary
 *      + 覆盖 ggulua.dll（旧文件留 .bak）+ 重新加载 + 自动重连。
 *      注意 DLL 不能自己 FreeLibrary 自己，所以这一步必须在宿主侧做，
 *      这也是"预留 DLL 热更新接口"的实际落点。
 *
 * 其余 45 个业务接口没有做高层封装，但 OpenhApi 里已经取到全部函数指针，
 * 调用方式：openh::Client::Get().api()->XXX(...)（扩展时不需要改加载器）。
 */

#include "openh_api.h"

#include <windows.h>
#include <deque>
#include <string>

namespace openh {

/* DLL 内部一致的连接状态码（QueryConnectState 的 *state） */
enum ConnectState
{
    CONN_IDLE       = 0,   /* 没发起过 */
    CONN_CONNECTING = 1,   /* 连接 / 认证 / 请求模式进行中 */
    CONN_CONNECTED  = 2,   /* 已连接，可以收发 */
    CONN_FAILED     = 3    /* 失败，lastError 里是原始返回码 */
};

/* DLL 内部一致的 exe 更新状态码（MonitorExeUpdateQuery 的 *state） */
enum ExeUpdateState
{
    EXE_UPD_IDLE        = 0,
    EXE_UPD_CHECKING    = 1,
    EXE_UPD_DOWNLOADING = 2,
    EXE_UPD_READY       = 3,
    EXE_UPD_FAILED      = 4
};

/* 服务端 GM 管理指令操作码（与 服务端 CMD_GM_OP 的 payload[0] 一致） */
enum GmOp
{
    GM_OP_ADD_XIANYU = 1,   /* value = int64 仙玉增量 */
    GM_OP_ADD_ITEM   = 2,   /* 预留：value = 数量, text = 物品名 */
    GM_OP_ADD_EQUIP  = 3,   /* 预留：text = 装备名 */
    GM_OP_SET_AUTH   = 4,   /* value = int32 授权位：1=已授权 0=未授权 */
    GM_OP_SET_OFFLINE_AUTH = 5 /* text = 离线授权码：客户端验签后写入 data/offline_auth.dat */
};

struct GmCommand
{
    int       op;
    long long value;
    char      text[1024];
};

struct BridgeConfig
{
    std::string  dllPath;          /* 空 = 自动搜索 */
    std::string  host;
    unsigned short port;
    std::string  account;
    std::string  password;
    std::string  yzm;
    std::string  exeVersion;       /* 本地主程序版本，用于和服务端比对 */

    bool         autoConnect;
    bool         autoUpdateExe;
    bool         autoUpdateDll;

    unsigned     connectRetryMs;   /* 连接失败后的重试间隔 */
    unsigned     versionCheckMs;   /* 版本复查间隔 */
};

struct Status
{
    bool  ready;                   /* DLL 加载成功 */
    bool  connected;               /* 网络已连接 */
    int   connectState;            /* ConnectState */
    int   lastError;               /* 原始错误码 */
    int   serverMode;              /* 服务端模式 */
    char  text[128];               /* 连接状态文本 */

    char  dllVersion[64];          /* 本地 DLL 版本 */
    char  serverDllVersion[64];    /* 服务端 DLL 版本（空 = 还没收到） */

    int   exeUpdateState;          /* ExeUpdateState */
    int   exeUpdatePercent;
    char  exeUpdateLocal[64];
    char  exeUpdateRemote[64];
    char  exeUpdateText[128];

    bool  dllUpdating;
    char  dllUpdateText[128];
};

class Client
{
public:
    static Client& Get();

    /* 初始化：加载 DLL、准备锁。失败时 errText 给出原因。 */
    bool Init(const BridgeConfig& cfg, std::string* errText);
    void Shutdown();

    bool Ready() const;
    void Tick();                   /* 后台线程每秒调用一次 */

    /* ---- ① 连接 ---- */
    bool ConnectNow();             /* 发起异步连接（不阻塞） */
    void DisconnectNow();
    bool IsConnected() const;

    /* ---- ② 主程序 exe 更新 ---- */
    bool CheckExeUpdate();         /* 让 DLL 去查服务端版本（会自动开始下载） */
    bool IsExeUpdateReady();       /* 新 exe 已下载完、校验通过、可以重启应用 */
    bool ApplyExeUpdateWhenReady();/* 校验下载文件身份后替换并重启；返回 true 表示已接管 */

    /* ---- ③ DLL 热更新 ---- */
    bool CheckDllUpdate();         /* 让 DLL 去查服务端 DLL 版本 */
    bool ApplyDllUpdateNow();      /* 用已落盘的 ggulua_update.dll 热替换当前 DLL */

    /* ---- ④ 服务端 GM 管理指令（由游戏主线程每帧轮询）---- */
    bool PollGmCommand(GmCommand* out);   /* 取一条待处理指令；没有返回 false */

    /* ---- 预留：其它 DLL 接口 ---- */
    const OpenhApi* api() const;
    Status GetStatus() const;      /* 线程安全快照，给 UI / 日志用 */

    /* 兼容旧接口名 */
    bool UpdateExe() { return CheckExeUpdate(); }
    bool UpdateDll() { return CheckDllUpdate(); }

private:
    Client();
    ~Client();
    Client(const Client&);
    Client& operator=(const Client&);

    void PumpMessages();
    void HandleMessage(WORD cmd, const BYTE* data, DWORD size);
    void StartVersionProbe();
    void SetText(char* dst, int cap, const char* fmt, ...);
    void ReloadFrom(const char* dllPath, bool* ok);

private:
    mutable CRITICAL_SECTION m_sec;
    bool            m_secReady;
    OpenhApi        m_api;
    BridgeConfig    m_cfg;

    bool            m_ready;
    volatile LONG   m_connState;
    volatile LONG   m_connErr;
    volatile LONG   m_serverMode;
    char            m_connText[128];

    DWORD           m_nextConnectTick;
    DWORD           m_nextVersionTick;
    bool            m_versionProbed;

    char            m_dllVersion[64];
    char            m_serverDllVersion[64];
    DWORD           m_dllDownloadDeadline;   /* 请求下载后等 1013 的截止时间 */

    volatile LONG   m_exeUpdState;
    volatile LONG   m_exeUpdPercent;
    char            m_exeUpdLocal[64];
    char            m_exeUpdRemote[64];
    char            m_exeUpdText[128];

    bool            m_dllUpdating;
    char            m_dllText[128];

    bool            m_exeVerified;          /* 下载文件已通过身份校验 */
    bool            m_exeVerifyDone;        /* 已校验过（避免每秒重复扫描几 MB 的 exe） */

    std::deque<GmCommand> m_gmQueue;        /* 后台线程收、主线程取（m_sec 保护） */
};

} /* namespace openh */

#endif /* OPENH_CLIENT_H */
