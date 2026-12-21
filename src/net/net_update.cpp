// ===========================================================================
//  src/net/net_update.cpp
//  ---------------------------------------------------------------------------
//  移动端资源增量更新：POSIX socket 实现的 openh 9527 协议子集。
//
//  控制通道协议（与 PC 端 ggulua.dll 保持一致，Layer 2 加密）：
//    握手：X25519 临时密钥交换 + Ed25519 服务端身份验签（客户端内置固定公钥）
//    帧 = [u32 大端 sealedLen][XSalsa20-Poly1305(cmd_be16 + payload)]
//    sealedLen = 2 + payloadLen + 16（认证标签）
//    1003 CMD_AUTH         payload=验证码            → 1004 认证通过 / 1005 失败
//    1006 CMD_LOGIN        payload="key=value\n..."  （服务端只记录，不回包）
//    1001 CMD_GET_MODE     payload 空                → 1002 + 1 字节 ASCII 模式
//    8100 CMD_GAME_DOWNLOAD_REQ  payload=GAME_DL_REQ → 8101 开始
//    8101 CMD_GAME_DOWNLOAD_BEGIN payload=FILE_BEGIN_INFO
//    8102 CMD_GAME_DOWNLOAD_DATA  payload=FILE_DATA_HEADER + 数据
//    8103 CMD_GAME_DOWNLOAD_END
//    2001 CMD_HEARTBEAT    每 30 秒发一次；收到就回 2005
//
//  服务端行为（2026-12-08 实测于真机/本机直连）：
//    请求的文件存在  → 8101 带 fileSize，随后 8102 分片推流（每片 32 KB 数据）
//    请求的文件不存在 → 8101 带 fileSize=0，不会断连
//    连上后不发 1001/1014 直接 8100 也认，但按真实时序发更稳
//
//  只在安卓 / iOS 下编译。PC 端这套是关的（PC 走 ggulua.dll），
//  所以 PC 编译时整个文件只有一个 Supported()=false 的空壳。
// ===========================================================================

#include "net/net_update.h"

// 编译期注入的版本串（Android.mk 里 -DGDXY2_APP_VERSION=\"1.0.0\"）。
// 服务端 server.ini [Version] ApkVersion 通过协议下发，跟它比不一样就下新包。
#ifndef GDXY2_APP_VERSION
#define GDXY2_APP_VERSION "1.0.0"
#endif

#if defined(__ANDROID__) || defined(GDXY2_IOS)

#include <sys/types.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdarg>
#include <cstdint>
#include <string>
#include <vector>
#include <atomic>
#include <pthread.h>

#include "core/wire_crypto.h"

#if defined(__ANDROID__)
#include <android/log.h>
#include <sys/system_properties.h>
#include <jni.h>
#include <SDL2/SDL_system.h>        // SDL_AndroidGetJNIEnv / SDL_AndroidGetActivity
#include <zlib.h>                   // Android.mk 已链接 -lz，用于校验下载到的 APK 内 AndroidManifest.xml
#define UPD_LOG(...) __android_log_print(ANDROID_LOG_INFO, "gdxy2upd", __VA_ARGS__)
#else
#define UPD_LOG(...) do { fprintf(stderr, "[gdxy2upd] "); fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); } while (0)
#endif

namespace netupd {
namespace {

// ---------------------------------------------------------------------------
//  服务端连接参数
//  和 src/openh_bridge/h264_bridge.cpp 一样按字节 XOR 0x5B 混淆存放，
//  避免用记事本打开 .so / strings 就能搜到明文地址和口令。
//  换服务器时把这里两组字节一起换掉（两个文件都要改）。
// ---------------------------------------------------------------------------
const unsigned char kSealKey = 0x5B;

// 更新服务地址
// 正式服：106.53.119.88｜端口 9527（XOR 0x5B 编码，解码后为 106.53.119.88）
const unsigned char kEncHost[]    = { 0x6A, 0x6B, 0x6D, 0x75, 0x6E, 0x68, 0x75, 0x6A, 0x6A, 0x62, 0x75, 0x63, 0x63, 0x00 };
// 本地联调备用（保留）：127.0.0.1，配合 adb reverse tcp:9527 tcp:9527 使用；
// 切回本地测试时注释上面的正式服这一行，启用下面这行即可：
// const unsigned char kEncHost[] = { 0x6A, 0x69, 0x6C, 0x75, 0x6B, 0x75, 0x6B, 0x75, 0x6A, 0x00 };   // XOR 0x5B 解码 = 127.0.0.1
const unsigned char kEncPort[]    = { 0x6C, 0x7E };   // XOR 0x5B 后小端为 0x2537 = 9527
const unsigned char kEncAccount[] = { 0x21, 0x33, 0x3A, 0x35, 0x3C, 0x28, 0x3A, 0x35, 0x00 };   // zhangsan
const unsigned char kEncPassword[]= { 0x6A, 0x69, 0x68, 0x6F, 0x6E, 0x6D, 0x00 };   // 123456
const unsigned char kEncYzm[]     = { 0x38, 0x3E, 0x35, 0x21, 0x2E, 0x34, 0x36, 0x32, 0x35, 0x3C, 0x1B, 0x69, 0x6B, 0x69, 0x6D, 0x00 };   // cenzuoming@2026

template <size_t N>
std::string Unseal(const unsigned char (&enc)[N])
{
    std::string s;
    for (size_t i = 0; i + 1 < N; ++i) s.push_back((char)(enc[i] ^ kSealKey));
    return s;
}

// 调试用：临时改写服务器地址（生产环境不设这两个属性时走内置值）
//    adb shell setprop debug.gdxy2.updhost 127.0.0.1
//    adb shell setprop debug.gdxy2.updport 9527
//    adb reverse tcp:9527 tcp:9527
// 这样手机可以直接连电脑上跑的假服务端，验证下载流程而不用动正式服务器。
std::string PropStr(const char* name)
{
#if defined(__ANDROID__)
    char buf[PROP_VALUE_MAX];
    memset(buf, 0, sizeof(buf));
    if (__system_property_get(name, buf) > 0) return std::string(buf);
#endif
    return std::string();
}

// 清单和版本号文件的名字
const char* const kManifestName = "res_manifest.txt";
const char* const kVersionName  = "assets_res_ver.txt";

// 代码（apk）更新：服务端只放 gdxy2_lean.apk，版本号由协议从 server.ini [Version] ApkVersion 查询
const char* const kApkFileName = "gdxy2_lean.apk";
const char* const kApkDoneName = "apk_done.txt";   // 记下已经下好并拉起过安装的版本，别每次启动都弹

// 协议命令
const uint16_t CMD_AUTH          = 1003;
const uint16_t CMD_AUTH_OK       = 1004;
const uint16_t CMD_LOGIN         = 1006;
const uint16_t CMD_GET_MODE      = 1001;
const uint16_t CMD_MODE_RESULT   = 1002;
const uint16_t CMD_GET_APK_VERSION  = 1018;
const uint16_t CMD_APK_VERSION_DATA = 1019;
const uint16_t CMD_HEARTBEAT     = 2001;
const uint16_t CMD_HEARTBEAT_ACK = 2005;
const uint16_t CMD_DL_REQ        = 8100;
const uint16_t CMD_DL_BEGIN      = 8101;
const uint16_t CMD_DL_DATA       = 8102;
const uint16_t CMD_DL_END        = 8103;

#pragma pack(push, 1)
struct GameDlReq
{
    uint64_t resumeOffset;
    char     fileName[260];
};
struct FileBeginInfo
{
    int32_t  taskId;
    int32_t  partIndex;
    uint64_t fileSize;
    uint64_t startOffset;
    uint64_t endOffset;
    uint64_t offset;
    char     fileName[260];
};
struct FileDataHeader
{
    int32_t  taskId;
    uint64_t fileOffset;
};
#pragma pack(pop)

// ---------------------------------------------------------------------------
//  状态
// ---------------------------------------------------------------------------
std::atomic<int>  g_state{ST_IDLE};
std::atomic<int>  g_percent{0};
std::atomic<int>  g_doneFiles{0};
std::atomic<int>  g_totalFiles{0};
std::atomic<bool> g_started{false};
std::atomic<bool> g_stop{false};

pthread_mutex_t g_textMutex = PTHREAD_MUTEX_INITIALIZER;
char g_text[160] = {0};

// apk 更新：下好之后把路径交给主线程，由主线程拉起系统安装器
std::atomic<bool> g_apkReady{false};
pthread_mutex_t   g_apkMutex = PTHREAD_MUTEX_INITIALIZER;
char              g_apkPath[256] = {0};

std::string TrimStr(const std::string& s)
{
    size_t b = 0, e = s.size();
    while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n'))
        ++b;
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n'))
        --e;
    return s.substr(b, e - b);
}

void SetText(const char* fmt, ...)
{
    char buf[160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    pthread_mutex_lock(&g_textMutex);
    memcpy(g_text, buf, sizeof(g_text));
    g_text[sizeof(g_text) - 1] = 0;
    pthread_mutex_unlock(&g_textMutex);
    UPD_LOG("%s", buf);
}

// ---------------------------------------------------------------------------
//  路径工具
// ---------------------------------------------------------------------------
std::string PrivateDir()
{
    // 和 platform/android_assets.cpp 的 PrivateDir() 同一套算法：
    // 从 /proc/self/cmdline 拿包名，拼 /data/data/<包名>/files
    std::string pkg;
    FILE* f = ::fopen("/proc/self/cmdline", "rb");
    if (f)
    {
        char buf[256] = {0};
        size_t n = ::fread(buf, 1, sizeof(buf) - 1, f);
        ::fclose(f);
        for (size_t i = 0; i < n; ++i)
        {
            if (buf[i] == ':' || buf[i] == 0) break;
            pkg.push_back(buf[i]);
        }
    }
    if (!pkg.empty() && pkg[0] != '/')
        return "/data/data/" + pkg + "/files";

    const char* home = ::getenv("HOME");
    return home ? std::string(home) : std::string("/data/local/tmp/gdxy2");
}

void Mkdirs(const std::string& path)
{
    std::string cur;
    for (size_t i = 0; i < path.size(); ++i)
    {
        cur.push_back(path[i]);
        if (path[i] == '/' && i > 0) ::mkdir(cur.c_str(), 0775);
    }
    ::mkdir(path.c_str(), 0775);
}

// 清单里的 local 是相对 assets 的路径，但落盘根并不都是 files/assets：
//   data/tables/*  →  <私有目录>/data/tables/*   （android_assets.cpp 单独把表抽到私有目录根下，
//                                                 GameData.cpp:183 也按 "data/tables/xxx" 打开）
//   其它           →  <私有目录>/assets/*
std::string DestPathOf(const std::string& root, const std::string& local)
{
    if (local.rfind("data/tables/", 0) == 0) return root + "/" + local;
    return root + "/assets/" + local;
}

uint64_t FileSizeOf(const std::string& path)
{
    struct stat st;
    if (::stat(path.c_str(), &st) != 0) return UINT64_MAX;   // 不存在
    return (uint64_t)st.st_size;
}

bool ReadWholeFile(const std::string& path, std::string& out)
{
    FILE* f = ::fopen(path.c_str(), "rb");
    if (!f) return false;
    out.clear();
    char buf[8192];
    size_t n;
    while ((n = ::fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
    ::fclose(f);
    return true;
}

bool WriteWholeFile(const std::string& path, const std::string& data)
{
    FILE* f = ::fopen(path.c_str(), "wb");
    if (!f) return false;
    if (!data.empty()) ::fwrite(data.data(), 1, data.size(), f);
    ::fclose(f);
    return true;
}

// ---------------------------------------------------------------------------
//  socket 工具
// ---------------------------------------------------------------------------
int ConnectTo(const std::string& host, unsigned short port, int timeoutMs)
{
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port   = htons(port);

    if (::inet_pton(AF_INET, host.c_str(), &sa.sin_addr) != 1)
    {
        struct addrinfo hints;
        memset(&hints, 0, sizeof(hints));
        hints.ai_family   = AF_INET;
        hints.ai_socktype = SOCK_STREAM;
        struct addrinfo* res = nullptr;
        if (::getaddrinfo(host.c_str(), nullptr, &hints, &res) != 0 || !res)
            return -1;
        sa.sin_addr = ((struct sockaddr_in*)res->ai_addr)->sin_addr;
        ::freeaddrinfo(res);
    }

    int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;

    // 非阻塞 connect + select：手机上没网时不要卡住主流程
    int flags = ::fcntl(fd, F_GETFL, 0);
    ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);

    int r = ::connect(fd, (struct sockaddr*)&sa, sizeof(sa));
    if (r != 0 && errno != EINPROGRESS)
    {
        ::close(fd);
        return -1;
    }
    if (r != 0)
    {
        fd_set wset;
        FD_ZERO(&wset);
        FD_SET(fd, &wset);
        struct timeval tv;
        tv.tv_sec  = timeoutMs / 1000;
        tv.tv_usec = (timeoutMs % 1000) * 1000;
        r = ::select(fd + 1, nullptr, &wset, nullptr, &tv);
        if (r <= 0)
        {
            ::close(fd);
            return -1;
        }
        int err = 0;
        socklen_t len = sizeof(err);
        if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) != 0 || err != 0)
        {
            ::close(fd);
            return -1;
        }
    }

    ::fcntl(fd, F_SETFL, flags);   // 恢复阻塞
    int one = 1;
    ::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    return fd;
}

bool SendAll(int fd, const void* data, size_t len)
{
    const char* p = (const char*)data;
    size_t sent = 0;
    while (sent < len)
    {
        ssize_t n = ::send(fd, p + sent, len - sent, MSG_NOSIGNAL);
        if (n <= 0)
        {
            if (n < 0 && errno == EINTR) continue;
            return false;
        }
        sent += (size_t)n;
    }
    return true;
}

bool RecvAll(int fd, void* data, size_t len, int timeoutMs)
{
    char* p = (char*)data;
    size_t got = 0;
    while (got < len)
    {
        if (timeoutMs > 0)
        {
            struct timeval tv;
            tv.tv_sec  = timeoutMs / 1000;
            tv.tv_usec = (timeoutMs % 1000) * 1000;
            ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        }
        ssize_t n = ::recv(fd, p + got, len - got, 0);
        if (n <= 0)
        {
            if (n < 0 && errno == EINTR) continue;
            return false;
        }
        got += (size_t)n;
    }
    return true;
}

class Session;

bool SendPkt(Session& s, uint16_t cmd, const void* payload, uint32_t payloadLen);
bool RecvPkt(Session& s, uint16_t* cmd, std::vector<unsigned char>* payload, int idleMs);

// ---------------------------------------------------------------------------
//  会话：连上 → 加密握手 → 认证 → 登录
// ---------------------------------------------------------------------------
class Session
{
public:
    Session() : fd_(-1) { memset(&wire_, 0, sizeof(wire_)); }
    ~Session() { Close(); }

    bool Open(const std::string& host, unsigned short port,
              const std::string& yzm, const std::string& account, const std::string& password)
    {
        fd_ = ConnectTo(host, port, 6000);
        if (fd_ < 0) return false;

        // Layer 2：先做 X25519 + Ed25519 验签握手，失败直接断开，不兼容旧版明文/XOR 服务端
        char hsErr[128] = {0};
        if (!wire_client_handshake(fd_, g_wire_server_public_key, &wire_, hsErr, sizeof(hsErr)))
        {
            UPD_LOG("控制通道加密握手失败：%s", hsErr);
            Close();
            return false;
        }
        UPD_LOG("控制通道加密握手成功：X25519+Ed25519 验签，XSalsa20-Poly1305");

        // 1003 认证
        if (!SendPkt(*this, CMD_AUTH, yzm.data(), (uint32_t)yzm.size())) return false;
        uint16_t cmd = 0;
        if (!RecvPkt(*this, &cmd, &buf_, 8000)) return false;
        if (cmd != CMD_AUTH_OK) return false;

        // 1006 登录（服务端只做记录，不回包）
        char info[1024];
        snprintf(info, sizeof(info),
                 "account=%s\n"
                 "password=%s\n"
                 "device=GDXY2-MOBILE\n"
                 "os=Android arm64\n"
                 "cpu=mobile\n"
                 "memory=mobile\n"
                 "disk_size=mobile\n"
                 // 服务端是 GBK/ANSI 界面，device_type 必须按 GBK 发送，不能直接发 UTF-8 的“手机”
                 "device_type=\312\326\273\372\n"
                 "camera=none\n"
                 "microphone=none\n"
                 "user_name=player\n"
                 "is_admin=no\n"
                 "exe_version=%s\n",
                 account.c_str(), password.c_str(), AppVersion());
        if (!SendPkt(*this, CMD_LOGIN, info, (uint32_t)strlen(info))) return false;

        // 1001 要一次模式：服务端处理 8100 之前按正常时序走一遍更稳
        if (SendPkt(*this, CMD_GET_MODE, nullptr, 0))
        {
            for (int i = 0; i < 8; ++i)
            {
                if (!RecvPkt(*this, &cmd, &buf_, 6000)) break;
                if (cmd == CMD_MODE_RESULT) break;
            }
        }
        lastRecv_ = NowMs();
        lastSend_ = lastRecv_;
        return true;
    }

    // 更新检查/下载结束后，保持登录连接在线，让服务端“在线客户端列表”持续显示安卓端。
    // 每 30 秒发一次心跳，并消费服务端心跳 ACK 等通知包；服务端断开时自动退出。
    void KeepAlive()
    {
        while (!g_stop.load() && fd_ >= 0)
        {
            Pump();
            fd_set rset;
            FD_ZERO(&rset);
            FD_SET(fd_, &rset);
            struct timeval tv;
            tv.tv_sec = 1;
            tv.tv_usec = 0;
            int r = ::select(fd_ + 1, &rset, nullptr, nullptr, &tv);
            if (r < 0)
            {
                if (errno == EINTR) continue;
                Close();
                break;
            }
            if (r > 0 && FD_ISSET(fd_, &rset))
            {
                uint16_t cmd = 0;
                if (!RecvPkt(*this, &cmd, &buf_, 3000))
                {
                    Close();
                    break;
                }
                lastRecv_ = NowMs();
                HandleControl(cmd);
            }
        }
    }

    void Close()
    {
        wire_session_clear(&wire_);
        if (fd_ >= 0)
        {
            ::shutdown(fd_, SHUT_RDWR);
            ::close(fd_);
            fd_ = -1;
        }
    }

    bool Alive() const { return fd_ >= 0; }

    int fd() const { return fd_; }
    WireSession* wire() { return &wire_; }
    std::vector<unsigned char>& buf() { return buf_; }
    void Touch() { lastRecv_ = NowMs(); }

    static int64_t NowMs()
    {
        struct timeval tv;
        ::gettimeofday(&tv, nullptr);
        return (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000;
    }

    // 每 30 秒发一次心跳；收到 2001 就回 2005
    void Pump()
    {
        int64_t now = NowMs();
        if (now - lastSend_ >= 30000)
        {
            SendPkt(*this, CMD_HEARTBEAT, nullptr, 0);
            lastSend_ = now;
        }
    }

    // 在一个文件传输过程中，把不相关的心跳/通知包消化掉
    bool HandleControl(uint16_t cmd)
    {
        if (cmd == CMD_HEARTBEAT)
        {
            SendPkt(*this, CMD_HEARTBEAT_ACK, nullptr, 0);
            lastRecv_ = NowMs();
            return true;
        }
        if (cmd == CMD_HEARTBEAT_ACK)
        {
            lastRecv_ = NowMs();
            return true;
        }
        return false;
    }

    bool TimedOut() const { return NowMs() - lastRecv_ > 90000; }

private:
    int fd_;
    WireSession wire_;
    std::vector<unsigned char> buf_;
    int64_t lastRecv_ = 0;
    int64_t lastSend_ = 0;
};

// ---------------------------------------------------------------------------
//  加密控制包收发（线上格式与服务端 wire_seal_packet 完全一致）
// ---------------------------------------------------------------------------
bool SendPkt(Session& s, uint16_t cmd, const void* payload, uint32_t payloadLen)
{
    if (!s.Alive()) return false;
    if (payloadLen > 0 && !payload) return false;

    const uint32_t plainLen = 2 + payloadLen;
    const uint32_t sealedLen = wire_sealed_len(plainLen);

    std::vector<unsigned char> plain(plainLen);
    plain[0] = (unsigned char)(cmd >> 8);
    plain[1] = (unsigned char)(cmd & 0xFF);
    if (payloadLen > 0)
        memcpy(plain.data() + 2, payload, payloadLen);

    std::vector<unsigned char> sealed(sealedLen);
    if (wire_seal_packet(s.wire(), plain.data(), plainLen, sealed.data(), sealedLen) != 0)
        return false;

    unsigned char head[4] = {
        (unsigned char)(sealedLen >> 24),
        (unsigned char)(sealedLen >> 16),
        (unsigned char)(sealedLen >> 8),
        (unsigned char)(sealedLen)
    };
    if (!SendAll(s.fd(), head, sizeof(head))) return false;
    return SendAll(s.fd(), sealed.data(), sealed.size());
}

// 收一个完整加密帧。任何一帧开始收以后单帧超时，避免半包把连接吊死。
bool RecvPkt(Session& s, uint16_t* cmd, std::vector<unsigned char>* payload, int idleMs)
{
    if (!s.Alive()) return false;

    unsigned char head[4];
    if (!RecvAll(s.fd(), head, 4, idleMs)) return false;

    const uint32_t sealedLen = ((uint32_t)head[0] << 24) | ((uint32_t)head[1] << 16)
                             | ((uint32_t)head[2] << 8)  | (uint32_t)head[3];
    // 最小 2 字节 cmd + 16 字节认证标签；上限与服务端单包上限一致（1 MB payload）
    if (sealedLen < (uint32_t)(WIRE_TAG_BYTES + 2) ||
        sealedLen > (1024u * 1024u + 2u + WIRE_TAG_BYTES))
        return false;

    std::vector<unsigned char> sealed(sealedLen);
    if (!RecvAll(s.fd(), sealed.data(), sealedLen, 8000)) return false;

    const uint32_t plainLen = sealedLen - WIRE_TAG_BYTES;
    std::vector<unsigned char> plain(plainLen);
    if (wire_open_packet(s.wire(), sealed.data(), sealedLen, plain.data(), plainLen) != 0)
    {
        UPD_LOG("控制包完整性/解密校验失败（数据被篡改或密钥不同步），断开连接");
        s.Close();
        return false;
    }

    if (cmd)
        *cmd = (uint16_t)(((uint16_t)plain[0] << 8) | plain[1]);
    if (payload)
    {
        payload->clear();
        if (plainLen > 2)
            payload->assign(plain.begin() + 2, plain.end());
    }
    return true;
}

// ---------------------------------------------------------------------------
//  清单
// ---------------------------------------------------------------------------
struct Entry
{
    uint64_t size = 0;
    std::string local;    // 相对 assets 根，如 data/dbq/20029D76.was
    std::string remote;   // 服务端上的文件名
};

bool ParseManifest(const std::string& text, std::string& version, std::vector<Entry>& out)
{
    version.clear();
    out.clear();

    size_t pos = 0;
    bool headerOk = false;
    while (pos < text.size())
    {
        size_t eol = text.find('\n', pos);
        if (eol == std::string::npos) eol = text.size();
        std::string line = text.substr(pos, eol - pos);
        pos = eol + 1;

        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#')
        {
            if (line.rfind("#GDXY2RES", 0) == 0) headerOk = true;
            continue;
        }

        if (line.rfind("version|", 0) == 0)
        {
            version = line.substr(8);
            continue;
        }

        if (line.rfind("file|", 0) == 0)
        {
            // file|<size>|<local>|<remote>
            std::string rest = line.substr(5);
            size_t p1 = rest.find('|');
            if (p1 == std::string::npos) continue;
            size_t p2 = rest.find('|', p1 + 1);
            if (p2 == std::string::npos) continue;

            Entry e;
            e.size   = strtoull(rest.substr(0, p1).c_str(), nullptr, 10);
            e.local  = rest.substr(p1 + 1, p2 - p1 - 1);
            e.remote = rest.substr(p2 + 1);
            while (!e.remote.empty() && (e.remote.back() == '\r' || e.remote.back() == ' '))
                e.remote.pop_back();
            if (!e.local.empty() && !e.remote.empty()) out.push_back(e);
        }
    }
    return headerOk && !version.empty();
}

// ---------------------------------------------------------------------------
//  单个文件下载
// ---------------------------------------------------------------------------
enum DlResult { DL_OK = 0, DL_MISSING, DL_IOERR, DL_NETER};

DlResult DownloadOne(Session& s, const Entry& e, const std::string& destPath,
                     uint64_t* doneBytes, uint64_t totalBytes)
{
    // 断点续传：本地已有多少就从多少开始
    uint64_t resume = FileSizeOf(destPath);
    if (resume == UINT64_MAX) resume = 0;
    if (resume > e.size) resume = 0;
    if (resume == e.size && e.size > 0) return DL_OK;

    GameDlReq req;
    memset(&req, 0, sizeof(req));
    req.resumeOffset = resume;
    strncpy(req.fileName, e.remote.c_str(), sizeof(req.fileName) - 1);

    if (!SendPkt(s, CMD_DL_REQ, &req, sizeof(req))) return DL_NETER;

    // 等 8101
    uint64_t serverSize = 0;
    uint64_t startOffset = 0;
    bool gotBegin = false;
    uint16_t cmd = 0;
    for (int guard = 0; guard < 200 && !gotBegin; ++guard)
    {
        if (!RecvPkt(s, &cmd, &s.buf(), 15000)) return DL_NETER;
        s.Touch();
        if (cmd == CMD_DL_BEGIN)
        {
            if (s.buf().size() >= sizeof(FileBeginInfo))
            {
                FileBeginInfo info;
                memcpy(&info, s.buf().data(), sizeof(info));
                serverSize  = info.fileSize;
                startOffset = info.offset;
                gotBegin = true;
            }
            else return DL_NETER;
        }
        else if (cmd == CMD_DL_END) return DL_MISSING;
        else s.HandleControl(cmd);
    }
    if (!gotBegin) return DL_NETER;
    if (serverSize == 0) return DL_MISSING;   // 服务端明确表示没这个文件

    if (startOffset > resume) startOffset = resume;   // 服务端让从头就从头

    Mkdirs(destPath.substr(0, destPath.find_last_of('/')));
    FILE* fp = ::fopen(destPath.c_str(), startOffset > 0 ? "r+b" : "wb");
    if (!fp) fp = ::fopen(destPath.c_str(), "wb");
    if (!fp) return DL_IOERR;
    if (::fseeko(fp, (off_t)startOffset, SEEK_SET) != 0)
    {
        ::fclose(fp);
        return DL_IOERR;
    }

    if (doneBytes) *doneBytes += startOffset;

    uint64_t written = startOffset;
    bool ok = false;
    for (;;)
    {
        s.Pump();
        if (s.TimedOut()) break;
        if (!RecvPkt(s, &cmd, &s.buf(), 30000)) break;
        s.Touch();

        if (cmd == CMD_DL_DATA)
        {
            if (s.buf().size() <= sizeof(FileDataHeader)) continue;
            FileDataHeader h;
            memcpy(&h, s.buf().data(), sizeof(h));
            const unsigned char* data = s.buf().data() + sizeof(FileDataHeader);
            size_t n = s.buf().size() - sizeof(FileDataHeader);

            if (::fseeko(fp, (off_t)h.fileOffset, SEEK_SET) != 0) break;
            if (::fwrite(data, 1, n, fp) != n) break;

            if (doneBytes)
            {
                *doneBytes += n;
                // 单文件下载（比如 apk）没有总字节预算时，用服务端报的 fileSize 当分母
                uint64_t denom = (totalBytes > 0) ? totalBytes : serverSize;
                if (denom > 0)
                {
                    int pct = (int)((*doneBytes) * 100 / denom);
                    if (pct < 0) pct = 0;
                    if (pct > 99) pct = 99;
                    g_percent.store(pct);
                }
            }
            written = h.fileOffset + n;
            continue;
        }
        if (cmd == CMD_DL_END)
        {
            ok = true;
            break;
        }
        s.HandleControl(cmd);
    }

    ::fflush(fp);
    ::fclose(fp);

    if (!ok) return DL_NETER;

    uint64_t finalSize = FileSizeOf(destPath);
    if (finalSize != serverSize)
    {
        UPD_LOG("大小不符 %s：本地=%llu 服务端=%llu", e.local.c_str(),
                (unsigned long long)finalSize, (unsigned long long)serverSize);
        return DL_IOERR;
    }
    return DL_OK;
}

// ---------------------------------------------------------------------------
//  主流程
// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
//  资源阶段：取清单、比对、增量下载
//  每个出口都自己把 g_state 和顶部文案设好，外面不用管。
// ---------------------------------------------------------------------------
void ResourcePhase(Session& s, const std::string& root)
{
    const std::string verPath = root + "/" + kVersionName;

    // 1) 拉清单
    Entry manifestEntry;
    manifestEntry.size   = 0;
    manifestEntry.local  = "";   // 单独处理，不参与资源列表
    manifestEntry.remote = kManifestName;

    const std::string mfPath = root + "/_res_manifest_dl.txt";
    ::remove(mfPath.c_str());

    uint64_t dummyDone = 0;
    DlResult mr = DownloadOne(s, manifestEntry, mfPath, &dummyDone, 0);
    if (mr == DL_MISSING)
    {
        // 服务端没部署清单：当作"无更新"，不影响进游戏
        SetText("资源已是最新");
        g_state.store(ST_NONE);
        return;
    }
    if (mr != DL_OK)
    {
        SetText("取资源清单失败，已跳过更新");
        g_state.store(ST_FAIL);
        return;
    }

    std::string mfText;
    if (!ReadWholeFile(mfPath, mfText))
    {
        SetText("资源清单读取失败");
        g_state.store(ST_FAIL);
        return;
    }

    std::string version;
    std::vector<Entry> list;
    if (!ParseManifest(mfText, version, list))
    {
        SetText("资源清单格式不正确");
        g_state.store(ST_FAIL);
        return;
    }
    UPD_LOG("清单版本=%s 条目=%d", version.c_str(), (int)list.size());

    // 2) 本地版本比对
    std::string localVer;
    ReadWholeFile(verPath, localVer);
    while (!localVer.empty() && (localVer.back() == '\n' || localVer.back() == '\r'))
        localVer.pop_back();

    // 3) 算出要下的文件（大小不一致或本地缺失）
    struct Job { Entry e; std::string dest; };
    std::vector<Job> jobs;
    uint64_t totalBytes = 0;
    for (size_t i = 0; i < list.size(); ++i)
    {
        if (list[i].local.empty() || list[i].local[0] == '/') continue;
        if (list[i].local.find("..") != std::string::npos) continue;   // 防目录穿越

        std::string dest = DestPathOf(root, list[i].local);
        uint64_t have = FileSizeOf(dest);
        bool need = (have == UINT64_MAX) || (have != list[i].size);
        if (need)
        {
            Job j;
            j.e = list[i];
            j.dest = dest;
            jobs.push_back(j);
            totalBytes += list[i].size;
        }
    }

    // 上线前必看这一行：首次部署时本地已有全量资源，这里应该是「需下载 0 个」，
    // 如果冒出成百上千个，说明清单里的 size 和手机上解压出来的对不上（路径或源文件变了）。
    UPD_LOG("清单 %d 条，本地版本=%s，需下载 %d 个 / %.1f MB",
            (int)list.size(), localVer.empty() ? "(无)" : localVer.c_str(),
            (int)jobs.size(), totalBytes / 1048576.0);
    for (size_t i = 0; i < jobs.size() && i < 5; ++i)
        UPD_LOG("  待下载[%d] %s (%llu 字节)", (int)i, jobs[i].e.local.c_str(),
                (unsigned long long)jobs[i].e.size);

    if (localVer == version && jobs.empty())
    {
        SetText("资源已是最新");
        g_state.store(ST_NONE);
        return;
    }
    if (jobs.empty())
    {
        // 版本号变了但文件都一样：直接记账
        WriteWholeFile(verPath, version + "\n");
        SetText("资源已是最新");
        g_state.store(ST_NONE);
        return;
    }

    UPD_LOG("需要下载 %d 个文件，共 %.1f MB", (int)jobs.size(), totalBytes / 1048576.0);
    g_totalFiles.store((int)jobs.size());
    g_doneFiles.store(0);
    g_state.store(ST_UPDATE);

    // 4) 逐个下
    uint64_t doneBytes = 0;
    int okCount = 0;
    for (size_t i = 0; i < jobs.size(); ++i)
    {
        if (g_stop.load()) break;

        SetText("正在更新资源 %d/%d：%s", (int)(i + 1), (int)jobs.size(),
                jobs[i].e.local.c_str());

        DlResult r = DownloadOne(s, jobs[i].e, jobs[i].dest, &doneBytes, totalBytes);
        if (r == DL_OK)
        {
            ++okCount;
            g_doneFiles.store(okCount);
        }
        else
        {
            UPD_LOG("下载失败(%d) %s", (int)r, jobs[i].e.local.c_str());
            // 网络断了就整体放弃；单文件缺失继续下一个
            if (r == DL_NETER) break;
        }
    }

    if (okCount == (int)jobs.size())
    {
        WriteWholeFile(verPath, version + "\n");
        g_percent.store(100);
        SetText("资源更新完成（%d 个文件）", okCount);
        g_state.store(ST_OK);
    }
    else
    {
        g_percent.store(totalBytes > 0 ? (int)(doneBytes * 100 / totalBytes) : 0);
        SetText("资源更新未完成 %d/%d，下次启动继续", okCount, (int)jobs.size());
        g_state.store(ST_FAIL);
    }
}

#if defined(__ANDROID__)
// ---------------------------------------------------------------------------
//  APK 有效性校验：防止历史遗留的坏包 / 半截包 / 旧版本包被 apk_done.txt 缓存后永久复用
//  校验三层：ZIP 结构完整 → 解出 AndroidManifest.xml → 包名和 versionName 与服务端版本一致
// ---------------------------------------------------------------------------
static uint16_t ApkLe16(const unsigned char* p)
{
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t ApkLe32(const unsigned char* p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static std::string ApkUtf16ToUtf8(const unsigned char* p, size_t chars)
{
    std::string out;
    out.reserve(chars);
    for (size_t i = 0; i < chars; ++i)
    {
        uint16_t c = ApkLe16(p + i * 2);
        if (c < 0x80) out.push_back((char)c);
        else if (c < 0x800)
        {
            out.push_back((char)(0xC0 | (c >> 6)));
            out.push_back((char)(0x80 | (c & 0x3F)));
        }
        else
        {
            out.push_back((char)(0xE0 | (c >> 12)));
            out.push_back((char)(0x80 | ((c >> 6) & 0x3F)));
            out.push_back((char)(0x80 | (c & 0x3F)));
        }
    }
    return out;
}

static bool ApkExtractManifest(const std::string& apkPath, std::string& manifest, std::string& why)
{
    std::string data;
    if (!ReadWholeFile(apkPath, data) || data.size() < 1024)
    {
        why = "文件读不到或过小";
        return false;
    }
    const unsigned char* p = (const unsigned char*)data.data();
    const size_t n = data.size();

    // 1) 找 ZIP EOCD（中央目录结束标记）
    size_t eocd = (size_t)-1;
    const size_t minPos = (n > 65557) ? (n - 65557) : 0;
    for (size_t pos = n - 22; ; --pos)
    {
        if (p[pos] == 0x50 && p[pos + 1] == 0x4B && p[pos + 2] == 0x05 && p[pos + 3] == 0x06)
        {
            eocd = pos;
            break;
        }
        if (pos == minPos) break;
    }
    if (eocd == (size_t)-1)
    {
        why = "ZIP 结束标记缺失（下载不完整或不是 APK）";
        return false;
    }
    const uint16_t commentLen = ApkLe16(p + eocd + 20);
    if (eocd + 22 + (size_t)commentLen > n)
    {
        why = "ZIP 结尾长度异常";
        return false;
    }
    const uint32_t totalEntries = ApkLe16(p + eocd + 10);
    const uint32_t cdSize = ApkLe32(p + eocd + 12);
    const uint32_t cdOff  = ApkLe32(p + eocd + 16);
    if ((uint64_t)cdOff + (uint64_t)cdSize > (uint64_t)n || totalEntries == 0)
    {
        why = "ZIP 中央目录超出文件范围";
        return false;
    }

    // 2) 在中央目录里找 AndroidManifest.xml
    bool found = false;
    uint16_t method = 0;
    uint32_t compSize = 0, uncompSize = 0, localOff = 0;
    size_t pos = cdOff;
    for (uint32_t i = 0; i < totalEntries; ++i)
    {
        if (pos + 46 > n || ApkLe32(p + pos) != 0x02014B50u)
        {
            why = "ZIP 中央目录条目损坏";
            return false;
        }
        const uint16_t nameLen    = ApkLe16(p + pos + 28);
        const uint16_t extraLen   = ApkLe16(p + pos + 30);
        const uint16_t cmtLen     = ApkLe16(p + pos + 32);
        if (pos + 46 + (size_t)nameLen + extraLen + cmtLen > n)
        {
            why = "ZIP 文件名区域越界";
            return false;
        }
        const std::string name((const char*)p + pos + 46, nameLen);
        if (name == "AndroidManifest.xml")
        {
            method     = ApkLe16(p + pos + 10);
            compSize   = ApkLe32(p + pos + 20);
            uncompSize = ApkLe32(p + pos + 24);
            localOff   = ApkLe32(p + pos + 42);
            found = true;
            break;
        }
        pos += 46 + (size_t)nameLen + extraLen + cmtLen;
    }
    if (!found)
    {
        why = "APK 内缺少 AndroidManifest.xml";
        return false;
    }

    // 3) 定位本地文件头，解压 AndroidManifest.xml
    if (localOff + 30 > n || ApkLe32(p + localOff) != 0x04034B50u)
    {
        why = "ZIP 本地文件头损坏";
        return false;
    }
    const uint16_t lNameLen  = ApkLe16(p + localOff + 26);
    const uint16_t lExtraLen = ApkLe16(p + localOff + 28);
    const size_t dataOff = (size_t)localOff + 30 + lNameLen + lExtraLen;
    if (dataOff + compSize > n || compSize == 0 || uncompSize == 0 || uncompSize > 4 * 1024 * 1024)
    {
        why = "AndroidManifest.xml 数据范围异常";
        return false;
    }

    if (method == 0)   // stored
    {
        manifest.assign((const char*)p + dataOff, compSize);
    }
    else if (method == 8)   // deflate（raw）
    {
        manifest.resize(uncompSize);
        z_stream zs;
        memset(&zs, 0, sizeof(zs));
        if (inflateInit2(&zs, -MAX_WBITS) != Z_OK)
        {
            why = "zlib 初始化失败";
            return false;
        }
        zs.next_in = (Bytef*)(p + dataOff);
        zs.avail_in = compSize;
        zs.next_out = (Bytef*)&manifest[0];
        zs.avail_out = uncompSize;
        int zr = inflate(&zs, Z_FINISH);
        const uLong total = zs.total_out;
        inflateEnd(&zs);
        if (zr != Z_STREAM_END || total != uncompSize)
        {
            why = "AndroidManifest.xml 解压失败";
            return false;
        }
    }
    else
    {
        why = "AndroidManifest.xml 压缩方式不支持";
        return false;
    }
    return true;
}

static bool ApkParseManifestXml(const std::string& xml, std::string& pkg, std::string& verName, std::string& why)
{
    if (xml.size() < 8)
    {
        why = "AndroidManifest.xml 过短";
        return false;
    }
    const unsigned char* p = (const unsigned char*)xml.data();
    const size_t n = xml.size();
    if (ApkLe16(p) != 0x0003)
    {
        why = "AndroidManifest.xml 不是二进制 XML";
        return false;
    }
    const uint16_t rootHdr = ApkLe16(p + 2);
    const uint32_t total = ApkLe32(p + 4);
    if (rootHdr < 8 || total > n)
    {
        why = "AndroidManifest.xml 头损坏";
        return false;
    }

    std::vector<std::string> pool;
    size_t pos = rootHdr;
    while (pos + 8 <= n && pos + 8 <= total)
    {
        const uint16_t type = ApkLe16(p + pos);
        const uint16_t hsz  = ApkLe16(p + pos + 2);
        const uint32_t csz  = ApkLe32(p + pos + 4);
        if (csz < 8 || hsz < 8 || hsz > csz || pos + csz > n)
        {
            why = "AndroidManifest 数据块损坏";
            return false;
        }
        if (type == 0x0001)   // RES_STRING_POOL_TYPE
        {
            if (csz < 28) { why = "字符串池过短"; return false; }
            const uint32_t strCount    = ApkLe32(p + pos + 8);
            const uint32_t flags       = ApkLe32(p + pos + 16);
            const uint32_t stringsStart= ApkLe32(p + pos + 20);
            if (strCount > 100000 || (uint64_t)hsz + (uint64_t)strCount * 4 > csz)
            {
                why = "字符串池索引越界";
                return false;
            }
            const bool utf8 = (flags & 0x100u) != 0;
            pool.clear();
            pool.reserve(strCount);
            const size_t chunkEnd = pos + csz;
            for (uint32_t i = 0; i < strCount; ++i)
            {
                const uint32_t off = ApkLe32(p + pos + hsz + (size_t)i * 4);
                size_t q = pos + stringsStart + off;
                if (q >= chunkEnd) { pool.push_back(std::string()); continue; }
                if (utf8)
                {
                    auto len8 = [&](size_t& at) -> uint32_t {
                        if (at >= chunkEnd) return 0;
                        uint8_t a = p[at++];
                        if (a & 0x80)
                        {
                            if (at >= chunkEnd) return 0;
                            return ((uint32_t)(a & 0x7F) << 8) | p[at++];
                        }
                        return a;
                    };
                    (void)len8(q);   // utf16 长度
                    uint32_t byteLen = len8(q);
                    if (q + byteLen > chunkEnd) byteLen = (uint32_t)(chunkEnd > q ? chunkEnd - q : 0);
                    pool.push_back(std::string((const char*)p + q, byteLen));
                }
                else
                {
                    auto len16 = [&](size_t& at) -> uint32_t {
                        if (at + 2 > chunkEnd) { at = chunkEnd; return 0; }
                        uint16_t a = ApkLe16(p + at); at += 2;
                        if (a & 0x8000)
                        {
                            if (at + 2 > chunkEnd) { at = chunkEnd; return 0; }
                            uint16_t b = ApkLe16(p + at); at += 2;
                            return ((uint32_t)(a & 0x7FFF) << 16) | b;
                        }
                        return a;
                    };
                    uint32_t chars = len16(q);
                    if (q + (size_t)chars * 2 > chunkEnd)
                        chars = (uint32_t)((chunkEnd > q) ? (chunkEnd - q) / 2 : 0);
                    pool.push_back(ApkUtf16ToUtf8(p + q, chars));
                }
            }
        }
        else if (type == 0x0102)   // RES_XML_START_ELEMENT_TYPE
        {
            const size_t ext = pos + hsz;
            if (ext + 20 > pos + csz)
            {
                why = "AndroidManifest 元素头越界";
                return false;
            }
            const uint32_t nameIdx = ApkLe32(p + ext + 4);
            if (nameIdx < pool.size() && pool[nameIdx] == "manifest")
            {
                const uint16_t attrStart = ApkLe16(p + ext + 8);
                uint16_t attrSize  = ApkLe16(p + ext + 10);
                const uint16_t attrCount = ApkLe16(p + ext + 12);
                if (attrSize < 20) attrSize = 20;
                const size_t attrBase = ext + attrStart;
                for (uint16_t i = 0; i < attrCount; ++i)
                {
                    const size_t a = attrBase + (size_t)i * attrSize;
                    if (a + 20 > pos + csz) break;
                    const uint32_t an  = ApkLe32(p + a + 4);
                    const uint32_t raw = ApkLe32(p + a + 8);
                    const uint8_t dtype = p[a + 15];
                    const uint32_t data = ApkLe32(p + a + 16);
                    std::string val;
                    if (raw != 0xFFFFFFFFu && raw < pool.size()) val = pool[raw];
                    else if (dtype == 0x03 && data < pool.size()) val = pool[data];
                    if (an < pool.size())
                    {
                        if (pool[an] == "package") pkg = val;
                        else if (pool[an] == "versionName") verName = val;
                    }
                }
                if (pkg.empty() || verName.empty())
                {
                    why = "AndroidManifest 缺少 package 或 versionName";
                    return false;
                }
                return true;
            }
        }
        pos += csz;
    }
    why = "AndroidManifest 里找不到 manifest 节点";
    return false;
}

static bool ValidateApkFile(const std::string& path, const std::string& expectedVer, std::string& why)
{
    std::string manifest;
    if (!ApkExtractManifest(path, manifest, why)) return false;
    std::string pkg, verName;
    if (!ApkParseManifestXml(manifest, pkg, verName, why)) return false;
    if (pkg != "com.GGELUA.game")
    {
        why = "包名不匹配(" + pkg + ")";
        return false;
    }
    if (verName != expectedVer)
    {
        why = "安装包版本(" + verName + ")与服务端版本(" + expectedVer + ")不一致";
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
//  代码阶段（仅安卓）：向服务端查询 server.ini [Version] ApkVersion，版本与本进程不一致就下 lean 包并拉起安装器。
//  lean 包 14 MB 左右、不含素材，覆盖安装不会动私有目录里那 2 GB 资源；
//  装完版本号就变了，下次启动服务端下发的版本和本进程一致，不再触发。
//  iOS 不能安装 APK，不编译该阶段，只做资源更新。
// ---------------------------------------------------------------------------
void ApkPhase(Session& s, const std::string& root)
{
    // 通过协议查询服务端配置的安卓版本号，不再下载 apk_version.txt 文件
    if (!SendPkt(s, CMD_GET_APK_VERSION, nullptr, 0))
    {
        UPD_LOG("发送安卓版本查询失败，跳过代码更新");
        return;
    }
    std::string ver;
    for (int i = 0; i < 8; ++i)
    {
        uint16_t cmd = 0;
        if (!RecvPkt(s, &cmd, &s.buf(), 6000))
        {
            UPD_LOG("查询服务端安卓版本超时，跳过代码更新");
            return;
        }
        s.Touch();
        if (s.HandleControl(cmd)) continue;
        if (cmd != CMD_APK_VERSION_DATA) continue;
        if (!s.buf().empty())
        {
            size_t n = s.buf().size();
            if (const void* z = memchr(s.buf().data(), 0, n))
                n = (size_t)((const unsigned char*)z - s.buf().data());
            ver.assign((const char*)s.buf().data(), n);
        }
        break;
    }
    ver = TrimStr(ver);
    if (ver.empty())
    {
        UPD_LOG("服务端未配置安卓版本号，跳过代码更新");
        return;
    }
    uint64_t dummy = 0;

    const char* cur = AppVersion();
    if (ver == cur)
    {
        UPD_LOG("apk 已是最新：%s", ver.c_str());
        return;
    }

    UPD_LOG("发现新版 apk：服务器=%s 本地=%s", ver.c_str(), cur);

    const std::string apkPath = root + "/update/gdxy2_new.apk";
    Mkdirs(root + "/update");

    // 已经为这个版本下好过，但复用前必须校验 APK 真的可用（ZIP 完整 + 包名/版本匹配），
    // 防止之前留下的半截包、坏包、旧包因为 apk_done.txt 命中后永远重新下载不了正常包。
    std::string haveVer;
    ReadWholeFile(root + "/" + kApkDoneName, haveVer);
    haveVer = TrimStr(haveVer);
    bool apkReady = false;
    if (haveVer == ver && FileSizeOf(apkPath) != UINT64_MAX)
    {
        std::string why;
        if (ValidateApkFile(apkPath, ver, why))
        {
            apkReady = true;
        }
        else
        {
            UPD_LOG("本地缓存 apk 校验失败（%s），删除后重新下载", why.c_str());
            ::remove(apkPath.c_str());
            ::remove((root + "/" + kApkDoneName).c_str());
        }
    }

    uint64_t sz = 0;
    if (!apkReady)
    {
        ::remove(apkPath.c_str());
        ::remove((root + "/" + kApkDoneName).c_str());

        Entry ae;
        ae.remote = kApkFileName;
        g_percent.store(0);
        g_doneFiles.store(0);
        g_totalFiles.store(1);
        g_state.store(ST_UPDATE);
        SetText("正在下载新版本 %s …", ver.c_str());

        DlResult r = DownloadOne(s, ae, apkPath, &dummy, 0);
        if (r != DL_OK)
        {
            UPD_LOG("apk 下载失败：%d", (int)r);
            SetText("新版本下载失败，下次启动再试");
            return;
        }

        sz = FileSizeOf(apkPath);
        UPD_LOG("apk 下载完成：%llu 字节", (unsigned long long)sz);
        if (sz < 1024)   // 小到不可能是正常 apk，直接丢弃
        {
            ::remove(apkPath.c_str());
            ::remove((root + "/" + kApkDoneName).c_str());
            SetText("新版本包异常，已丢弃");
            return;
        }
        std::string why;
        if (!ValidateApkFile(apkPath, ver, why))
        {
            UPD_LOG("下载的 apk 校验失败（%s），已删除，下次启动重新下载", why.c_str());
            ::remove(apkPath.c_str());
            ::remove((root + "/" + kApkDoneName).c_str());
            SetText("新版本安装包校验失败，已删除");
            return;
        }
        WriteWholeFile(root + "/" + kApkDoneName, ver + "\n");
    }
    else
    {
        sz = FileSizeOf(apkPath);
        UPD_LOG("apk %s 已在本地（%llu 字节），直接拉起安装器", ver.c_str(), (unsigned long long)sz);
    }

    pthread_mutex_lock(&g_apkMutex);
    snprintf(g_apkPath, sizeof(g_apkPath), "%s", apkPath.c_str());
    pthread_mutex_unlock(&g_apkMutex);
    g_apkReady.store(true);

    g_doneFiles.store(1);
    g_percent.store(100);
    SetText("新版本 %s 已下好，正在打开安装器…", ver.c_str());
    g_state.store(ST_INSTALL);
}

// 拉起系统安装器。
//
// 这是实测出来的唯一可行解（这台 OPPO / ColorOS）：
//   1) file:// + apk mime         -> No activity found（安装器只注册了 content://）
//   2) PackageInstaller.Session   -> commit 成功，但会话停在 mProgress=0.8，
//                                    确认框不弹（PackageInstallerActivity 未导出，系统不代拉）
//   3) content:// + 自建 Provider -> com.android.packageinstaller/.InstallStart  ✅
// 所以用 ApkProvider（shell_smali\smali\com\GGELUA\game\ApkProvider.smali）
// 把 files/update/gdxy2_new.apk 暴露成 content://com.GGELUA.game.apk/update.apk，
// 再按标准方式起 ACTION_VIEW，让玩家点一次「安装」。
bool InstallApkJni(const char* path)
{
    JNIEnv* env = (JNIEnv*)SDL_AndroidGetJNIEnv();
    jobject ctx = (jobject)SDL_AndroidGetActivity();
    if (!env || !ctx)
    {
        UPD_LOG("安装失败：拿不到 JNIEnv / Activity");
        return false;
    }

    const uint64_t fsize = FileSizeOf(path);
    if (fsize == UINT64_MAX || fsize == 0)
    {
        UPD_LOG("安装失败：文件不存在或为空 %s", path);
        return false;
    }

    jclass cCtx = env->GetObjectClass(ctx);
    jclass cUri = env->FindClass("android/net/Uri");
    jclass cInt = env->FindClass("android/content/Intent");
    if (!cUri || !cInt)
    {
        env->ExceptionClear();
        UPD_LOG("安装失败：类加载出错");
        return false;
    }

    jobject uri = env->CallStaticObjectMethod(cUri,
        env->GetStaticMethodID(cUri, "parse", "(Ljava/lang/String;)Landroid/net/Uri;"),
        env->NewStringUTF("content://com.GGELUA.game.apk/update.apk"));

    jobject it = env->NewObject(cInt,
        env->GetMethodID(cInt, "<init>", "(Ljava/lang/String;)V"),
        env->NewStringUTF("android.intent.action.VIEW"));
    env->CallObjectMethod(it, env->GetMethodID(cInt, "setDataAndType",
        "(Landroid/net/Uri;Ljava/lang/String;)Landroid/content/Intent;"),
        uri, env->NewStringUTF("application/vnd.android.package-archive"));

    // FLAG_ACTIVITY_NEW_TASK(0x10000000) | FLAG_GRANT_READ_URI_PERMISSION(0x1)
    env->CallObjectMethod(it, env->GetMethodID(cInt, "addFlags",
        "(I)Landroid/content/Intent;"), (jint)0x10000001);

    if (env->ExceptionCheck())
    {
        env->ExceptionDescribe();
        env->ExceptionClear();
        UPD_LOG("安装失败：构造 Intent 抛异常");
        return false;
    }

    env->CallVoidMethod(ctx, env->GetMethodID(cCtx, "startActivity", "(Landroid/content/Intent;)V"), it);
    bool ok = !env->ExceptionCheck();
    if (!ok)
    {
        env->ExceptionDescribe();
        env->ExceptionClear();
        UPD_LOG("拉起安装器失败：系统里没有能处理 apk 的应用");
    }
    else
    {
        UPD_LOG("已交给系统安装器（content:// 通道，%llu 字节）", (unsigned long long)fsize);
    }
    return ok;
}
#endif

void RunUpdate()
{
    const std::string root = PrivateDir();

    SetText("正在检查资源版本…");
    g_state.store(ST_CHECK);

    Session s;
    std::string host    = Unseal(kEncHost);
    unsigned short port = (unsigned short)((kEncPort[0] ^ kSealKey) | ((kEncPort[1] ^ kSealKey) << 8));
    {
        std::string oh = PropStr("debug.gdxy2.updhost");
        std::string op = PropStr("debug.gdxy2.updport");
        if (!oh.empty()) host = oh;
        if (!op.empty()) port = (unsigned short)atoi(op.c_str());
    }

    if (!s.Open(host, port, Unseal(kEncYzm), Unseal(kEncAccount), Unseal(kEncPassword)))
    {
        SetText("连不上更新服务器，已跳过更新");
        g_state.store(ST_FAIL);
        return;
    }

    ResourcePhase(s, root);
    if (g_stop.load()) return;

    #if defined(__ANDROID__)
    // 资源处理完接着看代码版本，复用同一条连接，不重新握手
    if (s.Alive()) ApkPhase(s, root);
    if (g_stop.load()) return;
#else
    // iOS 无法安装 APK：跳过代码版本查询与 gdxy2_lean.apk 下载，只保留资源更新和在线保活
    UPD_LOG("iOS 跳过 APK 代码更新，仅完成资源检查");
#endif

    // 更新流程结束后保持连接在线（服务端在线客户端列表可看到客户端）
    if (s.Alive()) s.KeepAlive();
}

void* ThreadMain(void*)
{
    RunUpdate();
    return nullptr;
}

}  // namespace

// ---------------------------------------------------------------------------
//  对外接口
// ---------------------------------------------------------------------------
bool Supported() { return true; }

bool InstallApk(const char* utf8Path)
{
#if defined(__ANDROID__)
    if (!utf8Path || !*utf8Path) return false;
    return InstallApkJni(utf8Path);
#else
    (void)utf8Path;
    return false;
#endif
}

const char* AppVersion() { return GDXY2_APP_VERSION; }

void Start()
{
    bool expect = false;
    if (!g_started.compare_exchange_strong(expect, true)) return;
    g_stop.store(false);

    pthread_t th;
    if (::pthread_create(&th, nullptr, ThreadMain, nullptr) == 0)
        ::pthread_detach(th);
    else
    {
        g_started.store(false);
        g_state.store(ST_FAIL);
        SetText("更新线程启动失败");
    }
}

void Stop()
{
    g_stop.store(true);
}

Status Poll()
{
    Status st;
    memset(&st, 0, sizeof(st));
    st.state      = g_state.load();
    st.percent    = g_percent.load();
    st.doneFiles  = g_doneFiles.load();
    st.totalFiles = g_totalFiles.load();

    pthread_mutex_lock(&g_textMutex);
    memcpy(st.text, g_text, sizeof(st.text));
    pthread_mutex_unlock(&g_textMutex);
    st.text[sizeof(st.text) - 1] = 0;

    if (g_apkReady.load())
    {
        pthread_mutex_lock(&g_apkMutex);
        memcpy(st.apkPath, g_apkPath, sizeof(st.apkPath));
        pthread_mutex_unlock(&g_apkMutex);
        st.apkPath[sizeof(st.apkPath) - 1] = 0;
    }
    return st;
}

}  // namespace netupd

#else   // ============ PC 端：空实现，走原来的 ggulua.dll 那套 ============

namespace netupd {

bool Supported() { return false; }

bool InstallApk(const char* utf8Path)
{
    (void)utf8Path;
    return false;
}

const char* AppVersion() { return GDXY2_APP_VERSION; }

void Start() {}

void Stop() {}

Status Poll()
{
    Status st;
    st.state      = ST_IDLE;
    st.percent    = 0;
    st.doneFiles  = 0;
    st.totalFiles = 0;
    st.text[0]    = 0;
    return st;
}

}  // namespace netupd

#endif