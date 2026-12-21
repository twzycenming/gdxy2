#include "openh_client.h"

#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>

namespace openh {

/* 服务端协议号（与 DLL / 服务端约定一致） */
static const WORD CMD_CLIENT_VERSION_DATA = 1011;  /* 服务端 DLL 版本 */
static const WORD CMD_DLL_DOWNLOAD_END     = 1013;  /* ggulua_update.dll 落盘完成 */
static const WORD CMD_GM_OP                = 3200;  /* 服务端 GM 管理指令（payload[0]=GmOp） */

/* DLL 内部错误码：本进程不是主实例（Global\OpenH264_Client_Singleton 已被别的进程持有） */
static const int ERR_NOT_MASTER = -100;

/* 服务端下发的 DLL 文件名（DLL 内部固定用这个名字落盘） */
static const char* DLL_UPD_FILE = "ggulua_update.dll";

/* 服务端下发的新 exe 文件名（DLL 内部 EXE_UPD_FILE 硬编码为这个名字） */
static const char* EXE_UPD_FILE_NAME = "monitor_update.exe";

static volatile LONG g_lockInit = 0;
static CRITICAL_SECTION g_logSec;
static const int OPENH_LOG_MAX = 512 * 1024;

static void LogLine(const char* fmt, ...)
{
#ifdef GDXY2_RELEASE
    /* 发行版：不生成 openh_bridge.log（参数保持调用点不变） */
    (void)fmt;
    return;
#else
    if (InterlockedCompareExchange(&g_lockInit, 1, 0) == 0)
        InitializeCriticalSection(&g_logSec);

    char path[MAX_PATH] = { 0 };
    OpenhGetExeDir(path, MAX_PATH);
    strncat(path, "openh_bridge.log", sizeof(path) - strlen(path) - 1);

    /* 简单限容：超过 512KB 就重来，避免长期挂着把盘写满 */
    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (GetFileAttributesExA(path, GetFileExInfoStandard, &fad))
    {
        if (fad.nFileSizeHigh == 0 && fad.nFileSizeLow > (DWORD)OPENH_LOG_MAX)
            DeleteFileA(path);
    }

    EnterCriticalSection(&g_logSec);
    FILE* fp = fopen(path, "a");
    if (fp)
    {
        SYSTEMTIME st;
        GetLocalTime(&st);
        fprintf(fp, "[%04d-%02d-%02d %02d:%02d:%02d.%03d] ",
                st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
        va_list ap;
        va_start(ap, fmt);
        vfprintf(fp, fmt, ap);
        va_end(ap);
        fputc('\n', fp);
        fclose(fp);
    }
    LeaveCriticalSection(&g_logSec);
#endif
}

static DWORD TickAfter(DWORD ms) { return GetTickCount() + ms; }
static bool  TickReached(DWORD t) { return (LONG)(GetTickCount() - t) >= 0; }

/* 裸指针子串查找（不用 memmem，避免依赖 GNU 扩展） */
static bool MemFind(const unsigned char* hay, int hayLen, const char* needle, int needleLen)
{
    if (!hay || !needle || needleLen <= 0 || hayLen < needleLen) return false;
    for (int i = 0; i <= hayLen - needleLen; i++)
    {
        if (hay[i] == (unsigned char)needle[0] && memcmp(hay + i, needle, needleLen) == 0)
            return true;
    }
    return false;
}

/* 分块扫描文件里有没有指定明文标记 */
static bool FileContainsMagic(const char* path, const char* magic)
{
    FILE* fp = fopen(path, "rb");
    if (!fp) return false;

    const int CHUNK = 1 << 20;
    const int magicLen = (int)strlen(magic);
    unsigned char* buf = (unsigned char*)malloc(CHUNK + 256);
    if (!buf) { fclose(fp); return false; }

    bool found = false;
    int  keep  = 0;
    while (!found)
    {
        int n = (int)fread(buf + keep, 1, CHUNK, fp);
        if (n <= 0) break;
        int total = keep + n;
        if (MemFind(buf, total, magic, magicLen)) { found = true; break; }

        /* 尾部留 magicLen-1 字节，保证跨块也能匹配 */
        int tail = (magicLen > 1) ? magicLen - 1 : 0;
        if (tail > 0 && total >= tail)
        {
            memcpy(buf, buf + total - tail, tail);
            keep = tail;
        }
        else
            keep = 0;
    }

    free(buf);
    fclose(fp);
    return found;
}

static void CopyStr(char* dst, int cap, const char* src)
{
    if (!dst || cap <= 0) return;
    if (!src) { dst[0] = 0; return; }
    int n = (int)strlen(src);
    if (n > cap - 1) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = 0;
}

Client& Client::Get()
{
    static Client inst;
    return inst;
}

Client::Client()
{
    memset(&m_sec, 0, sizeof(m_sec));
    memset(&m_api, 0, sizeof(m_api));
    m_secReady      = false;
    m_ready         = false;
    m_connState     = CONN_IDLE;
    m_connErr       = 0;
    m_serverMode    = 0;
    m_connText[0]   = 0;
    m_nextConnectTick  = 0;
    m_nextVersionTick  = 0;
    m_versionProbed    = false;
    m_dllVersion[0]    = 0;
    m_serverDllVersion[0] = 0;
    m_dllDownloadDeadline = 0;
    m_exeUpdState   = EXE_UPD_IDLE;
    m_exeUpdPercent = 0;
    m_exeUpdLocal[0] = 0;
    m_exeUpdRemote[0] = 0;
    m_exeUpdText[0] = 0;
    CopyStr(m_exeUpdText, sizeof(m_exeUpdText), "尚未检查");
    m_dllUpdating   = false;
    CopyStr(m_dllText, sizeof(m_dllText), "空闲");

    m_exeVerified = false;
    m_exeVerifyDone = false;

    m_cfg.port            = 9527;
    m_cfg.autoConnect     = true;
    m_cfg.autoUpdateExe   = true;
    m_cfg.autoUpdateDll   = true;
    m_cfg.connectRetryMs  = 5000;
    m_cfg.versionCheckMs  = 60000;
}

Client::~Client()
{
    // 不在静态析构阶段再调 Shutdown：H264_Shutdown 已在进程退出主路径显式收尾，
    // 若后台线程超时未退出再次并发 Shutdown 反而会崩；进程结束由系统回收。
}

void Client::SetText(char* dst, int cap, const char* fmt, ...)
{
    if (!dst || cap <= 0) return;
    va_list ap;
    va_start(ap, fmt);
    _vsnprintf(dst, cap, fmt, ap);
    va_end(ap);
    dst[cap - 1] = 0;
}

bool Client::Init(const BridgeConfig& cfg, std::string* errText)
{
    if (m_secReady)
        return m_ready;

    InitializeCriticalSection(&m_sec);
    m_secReady = true;
    m_cfg = cfg;
    if (m_cfg.connectRetryMs == 0) m_cfg.connectRetryMs = 5000;
    if (m_cfg.versionCheckMs == 0) m_cfg.versionCheckMs = 60000;

    /* cwd 固定到 exe 目录：DLL 下载文件用相对名落盘，MonitorExeUpdateApply 又按
       exe 目录去找 monitor_update.exe，两边必须对齐，否则下载完了也替换不了。 */
    char exeDir[MAX_PATH] = { 0 };
    OpenhGetExeDir(exeDir, sizeof(exeDir));
    SetCurrentDirectoryA(exeDir);

    char err[512] = { 0 };
    if (!OpenhLoad(m_cfg.dllPath.empty() ? NULL : m_cfg.dllPath.c_str(), &m_api, err, sizeof(err)))
    {
        m_ready = false;
        if (errText) *errText = err;
        LogLine("[init] %s", err);
        return false;
    }

    /* 关键接口齐不齐 */
    if (!m_api.ConnectServerAsync || !m_api.QueryConnectState || !m_api.IsNetConnected)
    {
        char msg[256];
        _snprintf(msg, sizeof(msg), "ggulua.dll 缺少连接相关导出（ConnectServerAsync/QueryConnectState/IsNetConnected）: %s", m_api.path);
        OpenhUnload(&m_api);
        m_ready = false;
        if (errText) *errText = msg;
        LogLine("[init] %s", msg);
        return false;
    }

    if (m_api.GetDllVersion)
        CopyStr(m_dllVersion, sizeof(m_dllVersion), m_api.GetDllVersion());
    CopyStr(m_exeUpdLocal, sizeof(m_exeUpdLocal), m_cfg.exeVersion.c_str());
    if (m_api.SetClientVersion)
        m_api.SetClientVersion(m_cfg.exeVersion.c_str());

    m_ready = true;
    m_connState = CONN_IDLE;
    m_nextConnectTick = GetTickCount();

    LogLine("[init] DLL=%s 本地DLL版本=%s 本地exe版本=%s 目标=%s:%u autoConnect=%d autoUpdExe=%d autoUpdDll=%d 导出缺失=%d",
            m_api.path, m_dllVersion, m_exeUpdLocal, m_cfg.host.c_str(), m_cfg.port,
            (int)m_cfg.autoConnect, (int)m_cfg.autoUpdateExe, (int)m_cfg.autoUpdateDll, m_api.missing);

    if (m_cfg.autoConnect)
        ConnectNow();

    return true;
}

void Client::Shutdown()
{
    if (!m_secReady)
        return;

    if (m_api.module)
    {
        if (m_api.DisconnectServer) m_api.DisconnectServer();
        if (m_api.ShutdownAll)      m_api.ShutdownAll();
        /* 退出阶段故意不 FreeLibrary：ggulua.dll 内部有异步连接/下载/P2P/收包等
           后台线程，超时退出时若卸载模块，线程回到已卸载地址会触发 0xC0000005。
           进程退出由系统统一回收模块；热更新仍走 ApplyDllUpdateNow 的显式卸载。 */
        LogLine("[shutdown] 已停止 ggulua.dll 后台线程（模块随进程退出回收）");
    }
    memset(&m_api, 0, sizeof(m_api));
    m_ready = false;
    DeleteCriticalSection(&m_sec);
    m_secReady = false;
}

bool Client::Ready() const { return m_ready; }

const OpenhApi* Client::api() const { return m_api.module ? &m_api : NULL; }

bool Client::IsConnected() const
{
    return m_ready && m_connState == CONN_CONNECTED;
}

bool Client::ConnectNow()
{
    if (!m_ready || !m_api.module || !m_api.ConnectServerAsync)
        return false;

    int r = m_api.ConnectServerAsync(m_cfg.host.c_str(), m_cfg.port,
                                     m_cfg.account.c_str(),
                                     m_cfg.password.c_str(),
                                     m_cfg.yzm.c_str());

    EnterCriticalSection(&m_sec);
    if (r == 1 || r == 4)
    {
        m_connState = CONN_CONNECTING;
        m_connErr   = 0;
        SetText(m_connText, sizeof(m_connText), "正在连接 %s:%u ...", m_cfg.host.c_str(), m_cfg.port);
    }
    else
    {
        m_connState = CONN_FAILED;
        m_connErr   = r;
        if (r == ERR_NOT_MASTER)
            SetText(m_connText, sizeof(m_connText),
                    "本机已有其它 openh 客户端占用连接（code=-100，单机模式）");
        else
            SetText(m_connText, sizeof(m_connText), "发起连接失败 code=%d", r);
    }
    LeaveCriticalSection(&m_sec);

    m_nextConnectTick = TickAfter(m_cfg.connectRetryMs);
    LogLine("[conn] ConnectServerAsync 返回 %d（1=已发起 4=已有任务）", r);
    return (r == 1 || r == 4);
}

void Client::DisconnectNow()
{
    if (!m_ready || !m_api.module) return;
    if (m_api.DisconnectServer) m_api.DisconnectServer();

    EnterCriticalSection(&m_sec);
    m_connState = CONN_IDLE;
    SetText(m_connText, sizeof(m_connText), "已断开");
    LeaveCriticalSection(&m_sec);
    m_versionProbed = false;
    LogLine("[conn] 主动断开");
}

void Client::StartVersionProbe()
{
    if (!m_ready || !m_api.module) return;

    m_nextVersionTick = TickAfter(m_cfg.versionCheckMs);

    if (m_api.GetDllVersion)
        CopyStr(m_dllVersion, sizeof(m_dllVersion), m_api.GetDllVersion());

    if (m_cfg.autoUpdateDll && m_api.QueryServerDllVersion)
    {
        int r = m_api.QueryServerDllVersion();
        LogLine("[ver] 查询服务端 DLL 版本，本地=%s 发送结果=%d", m_dllVersion, r);
    }

    if (m_cfg.autoUpdateExe && m_api.MonitorExeUpdateCheck)
    {
        int r = m_api.MonitorExeUpdateCheck(m_cfg.exeVersion.c_str());
        LogLine("[ver] 查询服务端 exe 版本，本地=%s 发送结果=%d", m_cfg.exeVersion.c_str(), r);
    }

    m_versionProbed = true;
}

void Client::HandleMessage(WORD cmd, const BYTE* data, DWORD size)
{
    if (cmd == CMD_CLIENT_VERSION_DATA)
    {
        char ver[64] = { 0 };
        DWORD n = size;
        if (n > sizeof(ver) - 1) n = sizeof(ver) - 1;
        if (data && n > 0) memcpy(ver, data, n);
        /* 去掉尾部空白 */
        int len = (int)strlen(ver);
        while (len > 0 && (ver[len - 1] == '\r' || ver[len - 1] == '\n' || ver[len - 1] == ' ' || ver[len - 1] == '\t'))
            ver[--len] = 0;

        EnterCriticalSection(&m_sec);
        CopyStr(m_serverDllVersion, sizeof(m_serverDllVersion), ver);
        LeaveCriticalSection(&m_sec);

        const char* local = m_api.GetDllVersion ? m_api.GetDllVersion() : "";
        LogLine("[ver] 服务端 DLL 版本=%s 本地 DLL 版本=%s", ver, local);

        if (!m_cfg.autoUpdateDll || !m_api.RequestDllDownload)
            return;

        if (ver[0] && local[0] && _stricmp(local, ver) != 0)
        {
            int r = m_api.RequestDllDownload();
            m_dllDownloadDeadline = TickAfter(30000);
            EnterCriticalSection(&m_sec);
            SetText(m_dllText, sizeof(m_dllText), "发现新 DLL v%s，正在下载...", ver);
            LeaveCriticalSection(&m_sec);
            LogLine("[dll] 版本不一致，请求下载 ggulua_update.dll，结果=%d", r);
        }
        else
        {
            EnterCriticalSection(&m_sec);
            SetText(m_dllText, sizeof(m_dllText), "DLL 已是最新 (v%s)", local);
            LeaveCriticalSection(&m_sec);
        }
    }
    else if (cmd == CMD_DLL_DOWNLOAD_END)
    {
        /* 真正的热替换放到 PumpMessages 里、ReleaseMessage 之后做，
           因为替换要 FreeLibrary，此时手里不能还握着 DLL 堆上的消息内存。 */
        LogLine("[dll] 收到 1013：ggulua_update.dll 已落盘");
    }
    else if (cmd == CMD_GM_OP)
    {
        /* 服务端 GM 管理窗口下发：payload = [1字节 op][op 专属数据]
             先由后台线程入队，游戏主线程每帧 PollGmCommand 取出后写存档 */
        GmCommand gc;
        memset(&gc, 0, sizeof(gc));
        if (!data || size < 1)
        {
            LogLine("[gm] 收到空 GM 指令包，丢弃");
            return;
        }
        gc.op = (int)data[0];
        if (gc.op == GM_OP_ADD_XIANYU)
        {
            if (size < 1 + sizeof(long long))
            {
                LogLine("[gm] GM 仙玉指令长度不足 size=%u", (unsigned)size);
                return;
            }
            memcpy(&gc.value, data + 1, sizeof(long long));
        }
        else if (gc.op == GM_OP_ADD_ITEM)
        {
            if (size < 1 + 4 + 1)
            {
                LogLine("[gm] GM 道具指令长度不足 size=%u", (unsigned)size);
                return;
            }
            int cnt = 0;
            memcpy(&cnt, data + 1, 4);
            gc.value = cnt;
            DWORD n = size - 1 - 4;
            if (n > sizeof(gc.text) - 1) n = sizeof(gc.text) - 1;
            memcpy(gc.text, data + 5, n);
            gc.text[sizeof(gc.text) - 1] = 0;
        }
        else if (gc.op == GM_OP_ADD_EQUIP)
        {
            if (size < 2)
            {
                LogLine("[gm] GM 装备指令长度不足 size=%u", (unsigned)size);
                return;
            }
            DWORD n = size - 1;
            if (n > sizeof(gc.text) - 1) n = sizeof(gc.text) - 1;
            memcpy(gc.text, data + 1, n);
            gc.text[sizeof(gc.text) - 1] = 0;
        }
        else if (gc.op == GM_OP_SET_AUTH)
        {
            /* 授权位：1=已授权（放开 F12 GM 面板 / 左上角商城按钮）0=未授权 */
            if (size < 1 + 4)
            {
                LogLine("[auth] 授权指令长度不足 size=%u", (unsigned)size);
                return;
            }
            int v = 0;
            memcpy(&v, data + 1, 4);
            gc.value = (v != 0) ? 1 : 0;
        }
        else if (gc.op == GM_OP_SET_OFFLINE_AUTH)
        {
            /* 离线授权码：payload[1..] 为 ASCII 授权码字符串（去掉结尾 NUL） */
            if (size < 2)
            {
                LogLine("[auth] 离线授权指令为空，丢弃");
                return;
            }
            DWORD n = size - 1;
            if (n > sizeof(gc.text) - 1) n = sizeof(gc.text) - 1;
            memcpy(gc.text, data + 1, n);
            gc.text[n] = 0;
            /* 有些发送端会带结尾 NUL，按 C 字符串裁剪 */
            gc.text[strnlen(gc.text, sizeof(gc.text))] = 0;
        }
        else
        {
            LogLine("[gm] 收到未知 GM 指令 op=%d size=%u，丢弃", gc.op, (unsigned)size);
            return;
        }

        EnterCriticalSection(&m_sec);
        if (m_gmQueue.size() >= 64) m_gmQueue.pop_front();
        m_gmQueue.push_back(gc);
        LeaveCriticalSection(&m_sec);
        LogLine("[gm] 收到服务端 GM 指令 op=%d value=%lld text=%s", gc.op, gc.value, gc.text);
    }
    else
    {
        /* 其余消息本次不处理，预留 */
    }
}

bool Client::PollGmCommand(GmCommand* out)
{
    if (!out || !m_secReady) return false;
    bool got = false;
    EnterCriticalSection(&m_sec);
    if (!m_gmQueue.empty())
    {
        *out = m_gmQueue.front();
        m_gmQueue.pop_front();
        got = true;
    }
    LeaveCriticalSection(&m_sec);
    return got;
}

void Client::PumpMessages()
{
    if (!m_ready || !m_api.module || !m_api.GetMessageCount || !m_api.GetServerMessage)
        return;

    for (int guard = 0; guard < 8; guard++)
    {
        int n = m_api.GetMessageCount();
        if (n <= 0) break;

        WORD  cmd  = 0;
        BYTE* body = NULL;
        DWORD size = 0;
        if (!m_api.GetServerMessage(&cmd, &body, &size))
            break;

        bool needHotReload = (cmd == CMD_DLL_DOWNLOAD_END);

        /* 调试开关：GDXY2_H264MSG=1 时把每条服务端消息的 cmd/长度打到日志，
           用来排查"服务端发了但客户端没反应"（例如 exe 版本 1015 被谁吃掉了） */
        static const bool s_logMsg = (getenv("GDXY2_H264MSG") != NULL);
        if (s_logMsg)
            LogLine("[msg] 收到 cmd=%u size=%u", (unsigned)cmd, (unsigned)size);

        HandleMessage(cmd, body, size);

        if (m_api.ReleaseMessage)
            m_api.ReleaseMessage(body);

        if (needHotReload)
        {
            if (m_cfg.autoUpdateDll)
                ApplyDllUpdateNow();
            else
            {
                EnterCriticalSection(&m_sec);
                SetText(m_dllText, sizeof(m_dllText), "新 DLL 已下载，等待手动应用");
                LeaveCriticalSection(&m_sec);
            }
            break;  /* 可能已经重载了 DLL，本轮到此为止 */
        }
    }
}

void Client::ReloadFrom(const char* dllPath, bool* ok)
{
    if (ok) *ok = false;

    char err[256] = { 0 };
    if (!OpenhLoad(dllPath, &m_api, err, sizeof(err)))
    {
        LogLine("[dll] 重新加载失败: %s", err);
        return;
    }
    if (!m_api.ConnectServerAsync || !m_api.QueryConnectState)
    {
        LogLine("[dll] 重新加载成功但缺关键接口: %s", err);
        OpenhUnload(&m_api);
        memset(&m_api, 0, sizeof(m_api));
        return;
    }
    if (ok) *ok = true;
}

bool Client::ApplyDllUpdateNow()
{
    if (!m_ready || !m_api.module)
        return false;

    char exeDir[MAX_PATH] = { 0 };
    OpenhGetExeDir(exeDir, sizeof(exeDir));
    char newPath[MAX_PATH * 2] = { 0 };
    _snprintf(newPath, sizeof(newPath), "%s%s", exeDir, DLL_UPD_FILE);
    newPath[sizeof(newPath) - 1] = 0;

    if (GetFileAttributesA(newPath) == INVALID_FILE_ATTRIBUTES)
    {
        EnterCriticalSection(&m_sec);
        SetText(m_dllText, sizeof(m_dllText), "未找到 %s，热更新中止", DLL_UPD_FILE);
        LeaveCriticalSection(&m_sec);
        LogLine("[dll] 未找到 %s，热更新中止", newPath);
        return false;
    }

    char dllPath[MAX_PATH * 2] = { 0 };
    CopyStr(dllPath, sizeof(dllPath), m_api.path);
    char bakPath[MAX_PATH * 2 + 8] = { 0 };
    _snprintf(bakPath, sizeof(bakPath), "%s.bak", dllPath);
    bakPath[sizeof(bakPath) - 1] = 0;

    m_dllUpdating = true;
    EnterCriticalSection(&m_sec);
    SetText(m_dllText, sizeof(m_dllText), "正在热更新 DLL：卸载 -> 替换 -> 重新加载");
    LeaveCriticalSection(&m_sec);
    LogLine("[dll] 开始热更新：目标=%s 新文件=%s", dllPath, newPath);

    /* 1) 停掉 DLL 内部线程（收包/心跳/录制/内存守护等），否则卸载会崩 */
    if (m_api.ShutdownAll)
        m_api.ShutdownAll();

    /* 2) 卸载。先把函数表清空，防止后续误用已失效的指针 */
    HMODULE oldModule = m_api.module;
    memset(&m_api, 0, sizeof(m_api));
    m_ready = false;
    if (!FreeLibrary(oldModule))
        LogLine("[dll] FreeLibrary 返回失败（可能有其它引用），继续尝试替换");

    /* 3) 备份 + 替换 */
    DeleteFileA(bakPath);
    if (!CopyFileA(dllPath, bakPath, FALSE))
        LogLine("[dll] 备份失败，继续（回滚能力受限）");

    if (!DeleteFileA(dllPath))
    {
        /* 删不掉就试着改名 */
        if (!MoveFileExA(dllPath, bakPath, MOVEFILE_REPLACE_EXISTING))
            LogLine("[dll] 删除旧 DLL 失败 错误码=%lu", GetLastError());
    }

    BOOL moved = MoveFileExA(newPath, dllPath, MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED);
    if (!moved)
    {
        DWORD e = GetLastError();
        LogLine("[dll] 覆盖失败 错误码=%lu，开始回滚", e);
        if (GetFileAttributesA(dllPath) == INVALID_FILE_ATTRIBUTES)
            CopyFileA(bakPath, dllPath, FALSE);

        bool ok = false;
        ReloadFrom(dllPath, &ok);
        m_ready = ok;
        m_dllUpdating = false;
        EnterCriticalSection(&m_sec);
        SetText(m_dllText, sizeof(m_dllText), "热更新失败(错误码=%lu)，已回滚旧 DLL", e);
        LeaveCriticalSection(&m_sec);
        return false;
    }

    /* 4) 重新加载 */
    bool ok = false;
    ReloadFrom(dllPath, &ok);
    if (!ok)
    {
        LogLine("[dll] 新 DLL 加载失败，回滚旧文件");
        DeleteFileA(dllPath);
        CopyFileA(bakPath, dllPath, FALSE);
        ReloadFrom(dllPath, &ok);
        m_ready = ok;
        m_dllUpdating = false;
        EnterCriticalSection(&m_sec);
        SetText(m_dllText, sizeof(m_dllText), ok ? "新 DLL 不可用，已回滚旧 DLL" : "DLL 已损坏，需重启程序");
        LeaveCriticalSection(&m_sec);
        return false;
    }

    m_ready = true;
    m_dllUpdating = false;
    m_versionProbed = false;
    m_connState = CONN_IDLE;
    m_nextConnectTick = TickAfter(1000);
    m_serverDllVersion[0] = 0;
    if (m_api.GetDllVersion)
        CopyStr(m_dllVersion, sizeof(m_dllVersion), m_api.GetDllVersion());

    EnterCriticalSection(&m_sec);
    SetText(m_dllText, sizeof(m_dllText), "热更新完成，新版本 v%s，正在重连", m_dllVersion);
    LeaveCriticalSection(&m_sec);
    LogLine("[dll] 热更新完成，新版本=%s，1 秒后重连", m_dllVersion);

    if (m_cfg.autoConnect)
        m_nextConnectTick = TickAfter(1000);   /* Tick 会自己发起连接 */

    return true;
}

bool Client::CheckExeUpdate()
{
    if (!m_ready || !m_api.module) return false;
    if (!m_api.MonitorExeUpdateCheck) return false;
    if (!IsConnected())
    {
        LogLine("[exe] 未连接服务器，无法检查版本");
        return false;
    }
    EnterCriticalSection(&m_sec);
    CopyStr(m_exeUpdLocal, sizeof(m_exeUpdLocal), m_cfg.exeVersion.c_str());
    LeaveCriticalSection(&m_sec);
    int r = m_api.MonitorExeUpdateCheck(m_cfg.exeVersion.c_str());
    LogLine("[exe] 手动检查版本=%s 结果=%d", m_cfg.exeVersion.c_str(), r);
    return r != 0;
}

bool Client::CheckDllUpdate()
{
    if (!m_ready || !m_api.module || !m_api.QueryServerDllVersion) return false;
    if (!IsConnected())
    {
        LogLine("[dll] 未连接服务器，无法检查 DLL 版本");
        return false;
    }
    int r = m_api.QueryServerDllVersion();
    LogLine("[dll] 手动查询服务端 DLL 版本，结果=%d", r);
    return r != 0;
}

bool Client::IsExeUpdateReady()
{
    if (!m_ready || !m_api.module || !m_api.MonitorExeUpdateQuery)
        return false;

    int st = 0, pct = 0;
    unsigned r = 0, t = 0;
    char txt[128] = { 0 };
    m_api.MonitorExeUpdateQuery(&st, &pct, &r, &t, txt, sizeof(txt));
    if (st != EXE_UPD_READY)
        return false;

    if (m_exeVerifyDone)
        return m_exeVerified;
    m_exeVerifyDone = true;

    /* 身份校验：服务端 SERVER_EXE_FILE 现在指向 monitor_client.exe，
       没有这层校验就会把游戏本体换成监控客户端，这里只认带本程序标记的文件。 */
    char exeDir[MAX_PATH] = { 0 };
    OpenhGetExeDir(exeDir, sizeof(exeDir));
    char updPath[MAX_PATH * 2] = { 0 };
    _snprintf(updPath, sizeof(updPath), "%s%s", exeDir, EXE_UPD_FILE_NAME);
    updPath[sizeof(updPath) - 1] = 0;

    if (FileContainsMagic(updPath, OPENH_EXE_MAGIC))
    {
        m_exeVerified = true;
        EnterCriticalSection(&m_sec);
        SetText(m_exeUpdText, sizeof(m_exeUpdText), "新版本已下载并通过校验，等待安全时机重启");
        LeaveCriticalSection(&m_sec);
        LogLine("[exe] 身份校验通过：%s", updPath);
        return true;
    }

    /* 校验失败：删掉下载文件，避免被别的东西误用 */
    DeleteFileA(updPath);
    EnterCriticalSection(&m_sec);
    SetText(m_exeUpdText, sizeof(m_exeUpdText),
            "服务端下发的是其它程序，已拒绝更新（把服务端 SERVER_EXE_FILE 改成 was_test.exe）");
    LeaveCriticalSection(&m_sec);
    LogLine("[exe] 身份校验失败：%s 里没有 %s，拒绝替换 was_test.exe", updPath, OPENH_EXE_MAGIC);
    return false;
}

bool Client::ApplyExeUpdateWhenReady()
{
    if (!IsExeUpdateReady())
        return false;
    if (!m_api.MonitorExeUpdateApply)
        return false;

    LogLine("[exe] 校验通过，调用 MonitorExeUpdateApply 替换并重启");
    /* 内部会写替换脚本、Sleep(150)、ExitProcess(0)，正常不返回 */
    int ret = m_api.MonitorExeUpdateApply();
    LogLine("[exe] MonitorExeUpdateApply 返回 %d（正常不该走到这里）", ret);
    return ret != 0;
}

void Client::Tick()
{
    if (!m_ready || !m_api.module) return;

    DWORD now = GetTickCount();

    /* 注意：取消息（PumpMessages）挪到本函数最后。
       ggulua.dll 的 exe 更新状态机是"由服务端下发 1015 版本消息 → DLL 内部比较 → 请求下载"，
       而 DLL 只有在自己的查询接口（MonitorExeUpdateQuery）被调用时才去消费这条消息；
       如果我们在 Tick 开头就 GetServerMessage 把它抽走，HandleMessage 里没有 1015 分支，
       消息就被静默丢弃，表现为"服务端日志已下发 1.0.1，客户端却一直停在 IDLE"。
       先调 Query 让它自己吃掉 1015，剩下的消息（1011/1013）再交给本层处理。 */

    /* --- 2. 连接状态机 --- */
    /* 注意：IsNetConnected() 在"非主实例"时返回 -100（ERR_NOT_MASTER），不是 0。
       早先写成 !=0 判定，会把 -100 误判成"已连接"，这里必须只认 1。 */
    int netRaw = m_api.IsNetConnected ? m_api.IsNetConnected() : 0;
    bool net = (netRaw == 1);

    if (net)
    {
        if (m_connState != CONN_CONNECTED)
        {
            int mode = m_api.GetServerMode ? m_api.GetServerMode() : 0;
            EnterCriticalSection(&m_sec);
            m_connState  = CONN_CONNECTED;
            m_connErr    = 0;
            m_serverMode = mode;
            SetText(m_connText, sizeof(m_connText), "已连接 %s:%u 模式=%d",
                    m_cfg.host.c_str(), m_cfg.port, mode);
            LeaveCriticalSection(&m_sec);
            LogLine("[conn] 连接成功 模式=%d", mode);
            m_nextVersionTick = now;   /* 连接后立刻做一次版本探测 */

            /* 关键：ggulua.dll 的异步收包线程默认是"不启动"的。
               ConnectServer/ConnectServerAsync 只做 TCP 连接 + 认证 + 模式请求，
               握手时那几条应答是同步读的；之后的 1011(DLL版本)/1013/1015(exe版本)…
               全部由 RecvThread 分发。谁不调 StartRecvThread，谁就永远收不到任何服务端推送，
               表现就是"服务端日志写了已下发 1.0.1，客户端 15 秒后打印版本查询超时"。 */
            if (m_api.StartRecvThread && (!m_api.IsRecvThreadRunning || !m_api.IsRecvThreadRunning()))
            {
                int rr = m_api.StartRecvThread();
                LogLine("[conn] StartRecvThread 返回 %d", rr);
            }
        }

        if ((m_cfg.autoUpdateExe || m_cfg.autoUpdateDll) && TickReached(m_nextVersionTick))
            StartVersionProbe();
    }
    else
    {
        /* -100 = ERR_NOT_MASTER：ggulua.dll 用 Global\OpenH264_Client_Singleton 全局互斥
           选主实例，先加载 DLL 的进程独占连接能力，其它进程（比如同机的
           monitor_client.exe）一调连接接口就直接返回 -100。
           这种情况不是"网络没连上"，重试也永远连不上，所以长间隔复查、只提示一次。 */
        if (netRaw == ERR_NOT_MASTER)
        {
            bool firstTime = (m_connState != CONN_FAILED || m_connErr != ERR_NOT_MASTER);
            EnterCriticalSection(&m_sec);
            m_connState = CONN_FAILED;
            m_connErr   = ERR_NOT_MASTER;
            SetText(m_connText, sizeof(m_connText),
                    "本机已有其它 openh 客户端占用连接（code=-100）");
            LeaveCriticalSection(&m_sec);
            if (firstTime)
                LogLine("[conn] 非主实例(-100)：本机已有其它进程(monitor_client?)持有 openh 连接，本次以单机模式运行");
            m_nextConnectTick = TickAfter(60000);   /* 1 分钟复查一次，避免刷屏 */
        }
        else
        {
            int  st = CONN_IDLE, err = 0, mode = 0;
            char txt[128] = { 0 };
            if (m_api.QueryConnectState)
                m_api.QueryConnectState(&st, &err, &mode, txt, sizeof(txt));

            if (st == CONN_CONNECTING)
            {
                EnterCriticalSection(&m_sec);
                m_connState = CONN_CONNECTING;
                SetText(m_connText, sizeof(m_connText), "正在连接 %s:%u ...", m_cfg.host.c_str(), m_cfg.port);
                LeaveCriticalSection(&m_sec);
            }
            else if (st == CONN_FAILED)
            {
                bool firstFail = (m_connState != CONN_FAILED || m_connErr != err);
                EnterCriticalSection(&m_sec);
                m_connState = CONN_FAILED;
                m_connErr   = err;
                SetText(m_connText, sizeof(m_connText), "连接失败 code=%d（%ds 后重试）",
                        err, (int)(m_cfg.connectRetryMs / 1000));
                LeaveCriticalSection(&m_sec);
                if (firstFail)
                    LogLine("[conn] 连接失败 code=%d", err);
            }
            else
            {
                /* IDLE：从没连过，或者主动断开过 */
                if (m_connState == CONN_CONNECTED)
                {
                    EnterCriticalSection(&m_sec);
                    m_connState = CONN_IDLE;
                    SetText(m_connText, sizeof(m_connText), "连接已断开");
                    LeaveCriticalSection(&m_sec);
                    m_versionProbed = false;
                    LogLine("[conn] 连接断开");
                }
            }

            if (m_cfg.autoConnect && st != CONN_CONNECTING && TickReached(m_nextConnectTick))
                ConnectNow();
        }
    }

    /* --- 3. 主程序 exe 更新轮询 --- */
    if (m_api.MonitorExeUpdateQuery)
    {
        int  st = 0, pct = 0;
        unsigned r = 0, t = 0;
        char txt[128] = { 0 };
        m_api.MonitorExeUpdateQuery(&st, &pct, &r, &t, txt, sizeof(txt));

        if (st != (int)m_exeUpdState || pct != (int)m_exeUpdPercent)
        {
            EnterCriticalSection(&m_sec);
            m_exeUpdState   = st;
            m_exeUpdPercent = pct;
            CopyStr(m_exeUpdRemote, sizeof(m_exeUpdRemote), "");
            if (txt[0]) CopyStr(m_exeUpdText, sizeof(m_exeUpdText), txt);
            LeaveCriticalSection(&m_sec);

            if (st == EXE_UPD_DOWNLOADING)
                LogLine("[exe] 下载中 %d%% (%u/%u)", pct, r, t);
            else if (st == EXE_UPD_READY)
                LogLine("[exe] 下载完成 (%u/%u)", r, t);
            else if (st == EXE_UPD_FAILED)
                LogLine("[exe] 更新失败: %s", txt);
            else if (st == EXE_UPD_IDLE)
                LogLine("[exe] 状态: %s", txt);
        }

        if (st != EXE_UPD_READY)
        {
            /* 离开 READY（重新检查 / 重新下载）就清掉校验缓存，下一轮重新验 */
            m_exeVerified = false;
            m_exeVerifyDone = false;
        }
        else
        {
            /* 只提示，不在这里重启：Apply 内部是 ExitProcess(0)，会跳过 main 退出段里的
               SecretVault / ArchiveGuard 落盘，存档签名会落后。真正的替换交给主循环的
               安全点（登录页）调用 ApplyExeUpdateWhenReady()。 */
            EnterCriticalSection(&m_sec);
            SetText(m_exeUpdText, sizeof(m_exeUpdText),
                    m_cfg.autoUpdateExe ? "新版本已下载，等待安全时机重启更新"
                                        : "新版本已下载，等待手动重启应用");
            LeaveCriticalSection(&m_sec);
        }
    }

    /* --- 4. DLL 下载超时提示 --- */
    if (m_dllDownloadDeadline && TickReached(m_dllDownloadDeadline))
    {
        m_dllDownloadDeadline = 0;
        EnterCriticalSection(&m_sec);
        if (m_dllUpdating == false && m_serverDllVersion[0])
            SetText(m_dllText, sizeof(m_dllText), "等待 ggulua_update.dll 超时（服务端未下发?）");
        LeaveCriticalSection(&m_sec);
        LogLine("[dll] 等待下载超时");
    }

    /* --- 5. 最后再抽消息：DLL 更新那段在 Query 消费之后仍需要的 1011/1013 由本层处理 --- */
    if (m_ready && m_api.module)
        PumpMessages();
}

Status Client::GetStatus() const
{
    Status s;
    memset(&s, 0, sizeof(s));
    s.ready = m_ready;
    if (!m_secReady)
        return s;

    EnterCriticalSection(&m_sec);
    s.ready         = m_ready;
    s.connected     = (m_connState == CONN_CONNECTED);
    s.connectState  = m_connState;
    s.lastError     = m_connErr;
    s.serverMode    = m_serverMode;
    CopyStr(s.text, sizeof(s.text), m_connText);
    CopyStr(s.dllVersion, sizeof(s.dllVersion), m_dllVersion);
    CopyStr(s.serverDllVersion, sizeof(s.serverDllVersion), m_serverDllVersion);
    s.exeUpdateState   = m_exeUpdState;
    s.exeUpdatePercent = m_exeUpdPercent;
    CopyStr(s.exeUpdateLocal, sizeof(s.exeUpdateLocal), m_exeUpdLocal);
    CopyStr(s.exeUpdateRemote, sizeof(s.exeUpdateRemote), m_exeUpdRemote);
    CopyStr(s.exeUpdateText, sizeof(s.exeUpdateText), m_exeUpdText);
    s.dllUpdating = m_dllUpdating;
    CopyStr(s.dllUpdateText, sizeof(s.dllUpdateText), m_dllText);
    LeaveCriticalSection(&m_sec);
    return s;
}

} /* namespace openh */
