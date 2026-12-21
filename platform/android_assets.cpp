// ===========================================================================
//  platform/android_assets.cpp
//  ---------------------------------------------------------------------------
//  安卓侧资源/数据的起步动作。
//
//  关键约束（实测得来）：libmain.so 里有全局对象（GameData 的静态表），它们在
//  linker 的 call_constructors 阶段就要 fopen 数据表并解密。那时：
//    · SDL_AndroidGetJNIEnv() 返回空（SDL2 的 JNI_OnLoad 还没跑）
//    · JNI_GetCreatedJavaVMs 在 NDK 里不是公开导出符号（链接期就报未定义）
//  所以 JNI / AAssetManager 这条路在最早期是走不通的。
//
//  改走纯 native：从 /proc/self/maps 找到本进程的 base.apk，按 zip 结构
//  （platform/android_apk_reader.cpp）把 assets/data/tables/*.dat 读出来落盘到
//  /data/data/<包名>/files/data/tables/ —— 之后 GameData 用普通 fopen 就能读。
//
//  只拷表（1.2 MB，毫秒级）。2 GB 素材走后续的独立流程，不塞进构造函数。
//  只在 __ANDROID__ 下参与编译。
// ===========================================================================
#if defined(__ANDROID__)

#include "android_apk_reader.h"
#include "core/GameData.hpp"

#include <android/log.h>

#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <string>
#include <map>
#include <vector>
#include <unistd.h>
#include <pthread.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <atomic>
#include <thread>
#include <ctime>

// boot 日志：logcat + 外部存储同一份 gdxy2_log.txt（真机没 root 也能拷出来）
// 注意：这个文件会被 src/core/utils.cpp 的 Log() 继续追加，所以整条启动/运行日志在一份里。
static FILE* g_bootLogFile = nullptr;
static bool  g_bootLogTried = false;

static void boot_log(const char* fmt, ...)
{
    char buf[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    __android_log_print(ANDROID_LOG_INFO, "gdxy2", "%s", buf);

    if (!g_bootLogTried) {
        g_bootLogTried = true;
        std::string pkg;
        FILE* f = ::fopen("/proc/self/cmdline", "rb");
        if (f) {
            char cb[256] = {0};
            const size_t n = ::fread(cb, 1, sizeof(cb) - 1, f);
            ::fclose(f);
            for (size_t i = 0; i < n; ++i) {
                if (cb[i] == ':' || cb[i] == 0) break;
                pkg.push_back(cb[i]);
            }
        }
        if (!pkg.empty() && pkg[0] != '/') {
            const std::string dir = "/sdcard/Android/data/" + pkg + "/files";
            ::mkdir(dir.c_str(), 0775);
            g_bootLogFile = ::fopen((dir + "/gdxy2_log.txt").c_str(), "a");
        }
    }
    if (g_bootLogFile) {
        ::fwrite(buf, 1, ::strlen(buf), g_bootLogFile);
        ::fwrite("\n", 1, 1, g_bootLogFile);
        ::fflush(g_bootLogFile);
    }
}

#define BOOT_LOG(...) boot_log(__VA_ARGS__)

namespace {

// ---- 进程私有目录（与 android_win32_stub.cpp 的 HomeDir 口径一致）----
std::string PrivateDir()
{
    std::string pkg;
    FILE* f = ::fopen("/proc/self/cmdline", "rb");
    if (f) {
        char buf[256] = {0};
        const size_t n = ::fread(buf, 1, sizeof(buf) - 1, f);
        ::fclose(f);
        if (n > 0) {
            buf[n] = 0;
            for (size_t i = 0; i < n; ++i) {
                if (buf[i] == ':' || buf[i] == 0) break;
                pkg.push_back(buf[i]);
            }
        }
    }
    if (!pkg.empty() && pkg[0] != '/') return "/data/data/" + pkg + "/files";
    const char* home = ::getenv("HOME");
    return home ? std::string(home) : std::string("/data/local/tmp/gdxy2");
}

void Mkdirs(const std::string& path)
{
    std::string cur;
    for (size_t i = 0; i < path.size(); ++i) {
        cur.push_back(path[i]);
        if (path[i] == '/' && i > 0) ::mkdir(cur.c_str(), 0775);
    }
    ::mkdir(path.c_str(), 0775);
}

// 把 apk 里某个 assets 子目录下的文件全部解到 destDir
int ExtractAssetDir(const std::string& apk, const std::string& assetDir, const std::string& destDir)
{
    std::vector<std::string> names;
    if (!apkfs::ListDir(apk, assetDir, names)) return -1;

    Mkdirs(destDir);
    int copied = 0;

    for (const auto& entry : names) {
        std::vector<uint8_t> data;
        if (!apkfs::ReadEntry(apk, entry, data)) continue;

        const size_t slash = entry.find_last_of('/');
        const std::string base = (slash == std::string::npos) ? entry : entry.substr(slash + 1);
        const std::string outPath = destDir + "/" + base;

        FILE* out = ::fopen(outPath.c_str(), "wb");
        if (!out) continue;
        if (!data.empty()) ::fwrite(data.data(), 1, data.size(), out);
        ::fclose(out);
        ++copied;
    }
    return copied;
}

// 2GB 素材抽取的进度（给 main 里的进度画面读）
std::atomic<int> g_extractDone{0};
std::atomic<int> g_extractTotal{0};
std::atomic<int> g_extractRunning{0};

// 递归抽取 apk 里 assetPrefix 下的全部文件，按相对路径落到 destRoot 下
int ExtractAssetTree(const std::string& apk, const std::string& assetPrefix, const std::string& destRoot)
{
    std::vector<std::string> names;
    if (!apkfs::ListTree(apk, assetPrefix, names)) return 0;

    g_extractTotal.store((int)names.size());
    g_extractDone.store(0);

    int copied = 0;
    size_t bytes = 0;
    const time_t t0 = ::time(nullptr);

    for (const auto& entry : names) {
        const std::string rel = entry.substr(assetPrefix.size() + (assetPrefix.back() == '/' ? 0 : 1));
        const std::string outPath = destRoot + "/" + rel;
        if (::access(outPath.c_str(), F_OK) == 0) {              // 已抽过就跳过
            g_extractDone.fetch_add(1);
            continue;
        }

        const size_t slash = outPath.find_last_of('/');
        if (slash != std::string::npos) Mkdirs(outPath.substr(0, slash));

        std::vector<uint8_t> data;
        if (!apkfs::ReadEntry(apk, entry, data)) {
            BOOT_LOG("[boot] 抽取失败 %s", entry.c_str());
            g_extractDone.fetch_add(1);
            continue;
        }
        bytes += data.size();

        FILE* out = ::fopen(outPath.c_str(), "wb");
        if (!out) {
            BOOT_LOG("[boot] 写不进 %s（空间不足？）", outPath.c_str());
            g_extractDone.fetch_add(1);
            continue;
        }
        if (!data.empty()) ::fwrite(data.data(), 1, data.size(), out);
        ::fclose(out);
        ++copied;
        g_extractDone.fetch_add(1);

        if ((copied % 500) == 0)
            BOOT_LOG("[boot] 素材抽取中… %d/%d 个, %.0f MB, 已用 %ld 秒",
                     copied, (int)names.size(), bytes / 1048576.0, (long)(::time(nullptr) - t0));
    }
    return copied;
}

} // namespace

// ===========================================================================
//  后台解压线程
//  构造函数（priority 101）跑得比 libc++ 的静态初始化还早，那里用 std::thread
//  有踩未初始化全局的风险，所以这里直接用 pthread_create。
// ===========================================================================
namespace {
struct BootExtractJob {
    std::string apk;
    std::string root;
};

void* BootExtractThread(void* arg)
{
    BootExtractJob* job = (BootExtractJob*)arg;
    const time_t t0 = ::time(nullptr);
    const int total = ExtractAssetTree(job->apk, "assets/data", job->root);
    BOOT_LOG("[boot] 素材落地 %d 个 -> %s （耗时 %ld 秒）", total, job->root.c_str(),
             (long)(::time(nullptr) - t0));
    g_extractRunning.store(0);
    delete job;
    return nullptr;
}
} // namespace

// ===========================================================================
//  给 main 的进度画面用：还在解压就返回 1，并把 done/total 带回来
// ===========================================================================
extern "C" int gdxy2_assets_busy(int* done, int* total)
{
    if (done)  *done  = g_extractDone.load();
    if (total) *total = g_extractTotal.load();
    return g_extractRunning.load() ? 1 : 0;
}

// ===========================================================================
//  最高优先级构造函数：必须早于 GameData 的静态表（那些是默认优先级 65535）
// ===========================================================================
__attribute__((constructor(101)))
static void gdxy2_boot_prepare_assets(void)
{
    const std::string apk = apkfs::FindApkPath();
    if (apk.empty()) {
        BOOT_LOG("[boot] 没从 /proc/self/maps 找到 base.apk");
        return;
    }

    const std::string dir = PrivateDir();
    Mkdirs(dir + "/data");

    const int n = ExtractAssetDir(apk, "assets/data/tables", dir + "/data/tables");
    // assets 根下的散文件（如 UI 花边 20029D76.was）：它们不在 assets/data 树里，
    //   ExtractAssetTree 抽不到；打包时用 assets\*.was 单独塞进 apk，这里单独补一层。
    const int nroot = ExtractAssetDir(apk, "assets", dir + "/assets");
    BOOT_LOG("[boot] assets 根级文件落地 %d 个 -> %s/assets", nroot, dir.c_str());
    // 地图装饰索引和 npk 已统一放在 assets/data/npk，随后台 assets/data 整树解压一起落到
    // <私有目录>/assets/data/npk，不需要再单独同步抽一遍。
    BOOT_LOG("[boot] apk=%s  数据表落地 %d 个 -> %s/data/tables", apk.c_str(), n, dir.c_str());

    // 先报一次可用空间：手机上解压要额外 2 GB，空间不够会一路「写不进」，
    // 现象就是进游戏全是白块甚至直接退出。
    {
        struct statvfs vfs;
        if (::statvfs("/data", &vfs) == 0)
            BOOT_LOG("[boot] /data 可用 %.2f GB（需约 2.1 GB）",
                     (double)vfs.f_bavail * (double)vfs.f_frsize / 1073741824.0);
    }

    // 素材：整棵 assets/data 抽到 <私有目录>/assets/data。
    // 目录结构与 apk 内一致；游戏里的 g_dataRoot 是相对 cwd 的 "assets/data"，
    // 而 cwd = 私有目录，正好命中。幂等：已存在的文件直接跳过，重复启动不重抽。
    //
    // 【关键】不能在构造函数里同步干这件事。构造函数跑在 main 之前，此时一个
    //   窗口/一帧都没有：手机上解压 2 GB 要几十秒到几分钟，主线程完全不响应，
    //   系统直接判 ANR 杀掉进程 —— 表现就是「点开图标黑一下就闪退」。
    //   模拟器闪存快（58 秒）才侥幸活下来。
    //   改成后台线程解压，main 里画进度条、保持消息循环（见 main.cpp 的
    //   WaitAssetExtract）。解压期间游戏还没开始加载任何素材，不存在竞争。
    {
        BootExtractJob* job = new BootExtractJob();
        job->apk  = apk;
        job->root = dir + "/assets/data";
        g_extractRunning.store(1);
        pthread_t th;
        if (::pthread_create(&th, nullptr, BootExtractThread, job) == 0) {
            ::pthread_detach(th);
        } else {
            // 线程起不来就退回同步（慢，但至少能跑完）
            BOOT_LOG("[boot] 后台解压线程起不来，退回同步解压");
            BootExtractThread(job);
        }
    }

#if defined(GDXY2_BOOT_PROBE)
    // 临时自检：直接用游戏自己的加载器读一张表，确认解密+解析在设备上成立
    {
        // 自检 1：STL 本身是否可用（libc++ 静态库 + 无异常模式下）
        {
            std::map<std::string, std::string> m;
            m["k"] = "v";
            BOOT_LOG("[boot][stl] map ok, k=%s", m["k"].c_str());
        }
        const char* dn = "DaliQuizData.dat";
        BOOT_LOG("[boot][stl] 字面量地址=%p 内容=%s", (const void*)dn, dn);
        const GameData::Node* probe = GameData::Table("DaliQuizData.dat", "kDaliQuizItems");
        BOOT_LOG("[boot][probe] Table=%p err=%s", (const void*)probe, GameData::LastError());
        if (probe) BOOT_LOG("[boot][probe] 行数=%d", (int)probe->arr.size());
    }
#endif
}

// ===========================================================================
//  给后续模块用的查询接口
// ===========================================================================
extern "C" int gdxy2_apk_read(const char* entryName, unsigned char** outData, unsigned int* outLen)
{
    if (!entryName || !outData || !outLen) return 0;
    const std::string apk = apkfs::FindApkPath();
    if (apk.empty()) return 0;

    std::vector<uint8_t> data;
    if (!apkfs::ReadEntry(apk, entryName, data)) {
        // 调用方可能传的是 "data/xxx" 这种不带 assets/ 前缀的名字，补一次
        if (!apkfs::ReadEntry(apk, std::string("assets/") + entryName, data)) return 0;
    }

    unsigned char* buf = (unsigned char*)::malloc(data.size() ? data.size() : 1);
    if (!buf) return 0;
    if (!data.empty()) std::memcpy(buf, data.data(), data.size());
    *outData = buf;
    *outLen  = (unsigned int)data.size();
    return 1;
}

extern "C" const char* gdxy2_apk_path(void)
{
    static std::string cached;
    if (cached.empty()) cached = apkfs::FindApkPath();
    return cached.c_str();
}

#endif // __ANDROID__