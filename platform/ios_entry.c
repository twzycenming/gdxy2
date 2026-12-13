// ===========================================================================
//  ios_entry.c -- iOS 侧的启动前准备（工作目录 + assets 软链 + 启动日志）
//
//  ---- 入口在哪（这里以前踩过坑，记一下） ----
//  iOS 的进程入口不能是 main.cpp 那个 main()：UIKit 后端要求先跑
//  UIApplicationMain，否则 SDL_Init(SDL_INIT_VIDEO) 时拿不到
//  [UIApplication sharedApplication]，装上去就是黑屏/秒退。
//  正确链路是 SDL 自己的 main：
//      src/main/uikit/SDL_uikit_main.c 的 main()
//        → SDL_UIKitRunApp(argc, argv, SDL_main)
//        → UIApplicationMain(...)
//        → didFinishLaunching
//        → SDL_main   ← 也就是 main.cpp 里那个 main（被 SDL_main.h 改名后的）
//  所以 main.cpp 在 iOS 上不定义 SDL_MAIN_HANDLED，CMake 里链 SDL2::SDL2main；
//  本文件不再定义 SDL_main（会和 main.cpp 撞名字），只提供一个普通函数
//  gdxy2_ios_prepare()，由 main.cpp 的 main() 第一行调用。
//
//  ---- 工作目录怎么安排（iOS 能不能跑起来的关键） ----
//  整个工程里读资源全是 "assets/..." 这种相对路径，写文件（debug.txt、存档、
//  sqlite）也是相对路径。安卓上靠 cwd = 私有目录（可写）解决，而 iOS 上：
//    cwd = Documents/gdxy2/            （SDL_GetPrefPath，可写）
//    Documents/gdxy2/assets -> .app/assets   （软链，只读资源照旧能相对访问）
//  第一版只认 SDL_GetPrefPath 一条路，一旦它返回的目录没能真正 chdir 成功，
//  就会静默回退到 .app（只读）—— 于是第一个 mkdir("data") 抛 filesystem_error，
//  而工程是 -fno-exceptions，异常直接 terminate，表现就是"点开闪退"。
//  （真机崩溃栈：InitGameDatabase → filesystem::create_directories → abort）
//  现在改成：候选目录逐个试 → 必须"能 chdir 且真能写"才接受，
//  全失败才回退 .app；每一步都写进 Documents/gdxy2_boot.log（文件 App 里能看到）。
// ===========================================================================
#define SDL_MAIN_HANDLED          // 只是用 SDL 的文件系统函数，别让 SDL 改 main
#include <SDL2/SDL.h>
#include <unistd.h>
#include <sys/stat.h>
#include <dirent.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define IOS_PATH_MAX 2048

static FILE* g_bootlog = NULL;

// ---------------------------------------------------------------- 启动日志
// 落盘在 Documents/gdxy2_boot.log：plist 里 UIFileSharingEnabled = true，
// 手机「文件」App → 我的 iPhone → gdxy2 → 就能直接翻到，不需要 Mac / Xcode。
static double g_proc_t0 = 0.0;

static double gdxy2_mono_ms(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0.0;
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1000000.0;
}

// 优先级 101 的构造器：比 C++ 全局对象（默认 65535）先跑，
//   也就是在 34 张加密表构造之前，用来量「main 之前到底花了多久」。
__attribute__((constructor(101)))
static void gdxy2_mark_process_start(void)
{
    g_proc_t0 = gdxy2_mono_ms();
}

static void boot_log_open(void)
{
    char p[IOS_PATH_MAX];
    const char* home = getenv("HOME");
    if (!home || !*home) return;

    snprintf(p, sizeof(p), "%s/Documents", home);
    mkdir(p, 0755);
    snprintf(p, sizeof(p), "%s/Documents/gdxy2_boot.log", home);
    g_bootlog = fopen(p, "w");
}

void gdxy2_ios_log(const char* fmt, ...)
{
    va_list ap;
    if (!g_bootlog) boot_log_open();
    if (!g_bootlog) return;
    va_start(ap, fmt);
    vfprintf(g_bootlog, fmt, ap);
    va_end(ap);
    fflush(g_bootlog);
}

// ---------------------------------------------------------------- 目录工具
static int mkdir_p(const char* path)
{
    char tmp[IOS_PATH_MAX];
    size_t len;
    char* p;

    if (!path || !*path) return -1;
    len = strlen(path);
    if (len >= sizeof(tmp)) return -1;
    memcpy(tmp, path, len + 1);

    for (p = tmp + 1; *p; ++p)
    {
        if (*p == '/')
        {
            *p = '\0';
            if (mkdir(tmp, 0755) != 0 && errno != EEXIST) { *p = '/'; return -1; }
            *p = '/';
        }
    }
    if (mkdir(tmp, 0755) != 0 && errno != EEXIST) return -1;
    return 0;
}

// "能 chdir 进去" 还不算，"真能建文件" 才算可写（只读卷上 access(W_OK) 也可能骗人）
static int dir_is_writable(void)
{
    FILE* f = fopen(".gdxy2_write_test", "w");
    if (!f) return 0;
    fclose(f);
    unlink(".gdxy2_write_test");
    return 1;
}

static int try_cwd(const char* what, const char* dir)
{
    if (!dir || !*dir)
    {
        gdxy2_ios_log("[cwd] %s: (空)\n", what);
        return 0;
    }

    mkdir_p(dir);

    if (chdir(dir) != 0)
    {
        gdxy2_ios_log("[cwd] %s: chdir 失败 errno=%d (%s)  dir=%s\n",
                      what, errno, strerror(errno), dir);
        return 0;
    }
    if (!dir_is_writable())
    {
        gdxy2_ios_log("[cwd] %s: 目录不可写  dir=%s\n", what, dir);
        return 0;
    }
    gdxy2_ios_log("[cwd] %s: OK  dir=%s\n", what, dir);
    return 1;
}

// ---------------------------------------------------------------- assets 检查
// 引擎读资源全是 "assets/data/..." 这种相对路径，所以 cwd 下面必须有一个可用的 assets。
// 真机上踩过的坑：cwd 里先出现了一个空的 assets 目录（别的阶段 mkdir 出来的），
// 于是"已存在就跳过软链"的分支把它当成了资源目录 —— 结果所有贴图/模型都读不到，
// 只剩几行文字，看上去就是"黑屏但顶部有提示"。这里改成按内容抽查，抽查不过就重建。
static int tree_remove(const char* path)
{
    DIR* d = opendir(path);
    if (!d) return unlink(path);
    struct dirent* e;
    char child[IOS_PATH_MAX];
    while ((e = readdir(d)) != NULL)
    {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        snprintf(child, sizeof(child), "%s/%s", path, e->d_name);
        struct stat st;
        if (lstat(child, &st) == 0 && S_ISDIR(st.st_mode)) tree_remove(child);
        else unlink(child);
    }
    closedir(d);
    return rmdir(path);
}

// 资源是否真的读得到：抽查 assets/loge.ico + assets/data 目录项数
static int assets_probe_ok(int* dataEntries)
{
    struct stat st;
    FILE* f;
    DIR* d;
    int n = 0;

    if (dataEntries) *dataEntries = -1;
    if (stat("assets", &st) != 0 || !S_ISDIR(st.st_mode)) return 0;

    f = fopen("assets/loge.ico", "rb");
    if (!f) return 0;
    fclose(f);

    d = opendir("assets/data");
    if (d)
    {
        struct dirent* e;
        while ((e = readdir(d)) != NULL)
            if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) ++n;
        closedir(d);
    }
    if (dataEntries) *dataEntries = n;
    return n > 0;
}

// ---------------------------------------------------------------- 入口
void gdxy2_ios_prepare(void)
{
    char* base = NULL;
    char* pref = NULL;
    const char* home = NULL;
    char home_dir[IOS_PATH_MAX];
    char cwd[IOS_PATH_MAX];
    int ok = 0;

    boot_log_open();
    gdxy2_ios_log("========= gdxy2 iOS boot =========\n");
    if (g_proc_t0 > 0.0)
        gdxy2_ios_log("[boot] main 之前（dyld + 34 张加密表静态构造）= %.0f ms\n",
                      gdxy2_mono_ms() - g_proc_t0);

    // 游戏自己的日志（debug.txt）默认落在 cwd = Library/Application Support/...，
    // 手机上翻不到。这里改指到 Documents/gdxy2_debug.txt：文件 App → 我的 iPhone → gdxy2
    // 里就能直接拿到完整日志（含 [miss] 资源打开失败、[MAP]、[RESUME] 等）。
    {
        const char* h0 = getenv("HOME");
        if (h0 && *h0)
        {
            char logPath[IOS_PATH_MAX];
            snprintf(logPath, sizeof(logPath), "%s/Documents", h0);
            mkdir(logPath, 0755);
            snprintf(logPath, sizeof(logPath), "%s/Documents/gdxy2_debug.txt", h0);
            setenv("GDXY2_LOG_FILE", logPath, 1);
            gdxy2_ios_log("[log] GDXY2_LOG_FILE = %s\n", logPath);
        }
    }

    base = SDL_GetBasePath();                  // /var/containers/Bundle/Application/<uuid>/gdxy2.app/
    pref = SDL_GetPrefPath("gdxy2", "gdxy2");  // .../Documents/gdxy2/  （末尾带 /）
    home = getenv("HOME");

    gdxy2_ios_log("[env] base = %s\n", base ? base : "(null)");
    gdxy2_ios_log("[env] pref = %s\n", pref ? pref : "(null)");
    gdxy2_ios_log("[env] home = %s\n", home ? home : "(null)");

    // 候选 1：SDL 的推荐目录
    if (pref && *pref) ok = try_cwd("PrefPath", pref);

    // 候选 2：自己拼 $HOME/Documents/gdxy2（SDL 那条路出问题时兜底，沙箱里一定可写）
    if (!ok && home && *home)
    {
        snprintf(home_dir, sizeof(home_dir), "%s/Documents/gdxy2", home);
        ok = try_cwd("HOME/Documents", home_dir);
    }

    // 候选 3：包内（只读，最后兜底：能玩，但存不了档、写不了日志）
    if (!ok && base)
    {
        if (chdir(base) == 0)
        {
            gdxy2_ios_log("[cwd] Bundle: OK（只读兜底）\n");
            ok = 1;
        }
        else
        {
            gdxy2_ios_log("[cwd] Bundle: chdir 失败 errno=%d\n", errno);
        }
    }

    if (!ok) gdxy2_ios_log("[cwd] 没有任何可用工作目录，资源大概率读不到\n");

    // ---- assets 软链：包内资源照旧用 "assets/..." 相对路径访问 ----
    if (base)
    {
        struct stat st;
        int entries = -1;
        int okAssets = assets_probe_ok(&entries);

        if (lstat("assets", &st) == 0)
        {
            gdxy2_ios_log("[assets] 已存在 类型=%c 抽查=%s assets/data 条目=%d\n",
                          S_ISLNK(st.st_mode) ? 'L' : (S_ISDIR(st.st_mode) ? 'D' : 'F'),
                          okAssets ? "可用" : "不可用", entries);
        }
        else
        {
            gdxy2_ios_log("[assets] 不存在（待建软链）\n");
        }

        if (!okAssets)
        {
            // 有残留（常是空目录或半截解包目录）：清掉再建软链，否则一路黑屏
            if (lstat("assets", &st) == 0)
            {
                int r = tree_remove("assets");
                gdxy2_ios_log("[assets] 清理残留 %s rc=%d\n", r == 0 ? "成功" : "失败", r);
            }

            char target[IOS_PATH_MAX];
            snprintf(target, sizeof(target), "%sassets", base);
            if (symlink(target, "assets") == 0)
            {
                gdxy2_ios_log("[assets] 软链建立 OK -> %s\n", target);
            }
            else
            {
                gdxy2_ios_log("[assets] symlink 失败 errno=%d (%s) -> %s\n",
                              errno, strerror(errno), target);
                // 软链失败且当前目录里确实没有 assets：退回包内（能玩，写不了档）
                if (access("assets", R_OK) != 0)
                {
                    if (chdir(base) == 0) gdxy2_ios_log("[assets] 回退到包内目录\n");
                }
            }

            entries = -1;
            gdxy2_ios_log("[assets] 重建后抽查=%s assets/data 条目=%d\n",
                          assets_probe_ok(&entries) ? "可用" : "不可用", entries);
        }
    }

    // ---- data/tables 软链：游戏的数据表（地图名 / 地图音乐 / 地图 NPC 表…） ----
    //  GameData 找表的顺序是 ExeDir() + "/data/tables/<x>.dat"，其次 "data/tables/<x>.dat"；
    //  而 ExeDir() 在 iOS 上就是家目录 Documents/gdxy2，正好等于 cwd。
    //  这些 .dat 在 PC 上放在 exe 旁边的 data\tables 里，打包时被放进了 .app/data/tables，
    //  手机上那份目录里没有 —— 结果就是"地图名空白、进地图没音乐、地图上的 NPC 全部不出现"。
    //  注意不能把整个 data 目录软链过去：存档库就是 cwd 下的 data/game.db，必须可写。
    //  所以只把 tables 这一层软链到包内。
    if (base)
    {
        struct stat st;
        int okTables = 0;
        char tblTarget[IOS_PATH_MAX];
        int nTables = 0;

        if (stat("data/tables", &st) == 0 && S_ISDIR(st.st_mode) && access("data/tables", R_OK) == 0)
            okTables = 1;

        snprintf(tblTarget, sizeof(tblTarget), "%sdata/tables", base);

        if (okTables)
        {
            gdxy2_ios_log("[tables] 已存在，跳过软链\n");
        }
        else
        {
            mkdir("data", 0755);
            if (lstat("data/tables", &st) == 0)
            {
                int r = tree_remove("data/tables");
                gdxy2_ios_log("[tables] 清理残留 rc=%d\n", r);
            }
            if (symlink(tblTarget, "data/tables") == 0)
                gdxy2_ios_log("[tables] 软链建立 OK -> %s\n", tblTarget);
            else
                gdxy2_ios_log("[tables] symlink 失败 errno=%d (%s) -> %s\n",
                              errno, strerror(errno), tblTarget);
        }

        // 抽查：数一数能不能列出来（能列出就说明软链目标存在）
        {
            DIR* d = opendir("data/tables");
            if (d)
            {
                struct dirent* e;
                while ((e = readdir(d)) != NULL)
                    if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) ++nTables;
                closedir(d);
            }
        }
        gdxy2_ios_log("[tables] data/tables 条目=%d（0 表示包里没带表，地图名/音乐/NPC 会异常）\n", nTables);
    }

    if (getcwd(cwd, sizeof(cwd))) gdxy2_ios_log("[cwd] 最终 cwd = %s\n", cwd);
    gdxy2_ios_log("==================================\n");

    if (pref) SDL_free(pref);
    if (base) SDL_free(base);
}

// ---------------------------------------------------------------- 视图尺寸自愈
//  iOS 弹出软键盘时，UIKit 会把根视图压小/上移并让 SDL 发一次 RESIZED。
//  老做法（第 8 版）用 SDL_SetWindowSize 把窗口尺寸改回去，结果 SDL 内部窗口
//  和真实视图尺寸对不上（393 vs 368），坐标空间错位 → 右下角按钮、登录页输入框
//  "看得见点不到"。
//  第 9 版改成每帧把视图框掰到 window.bounds，又踩了一个坑：启动时 UIKit/SDL
//  给的视图框本来就是"对的"，我们每帧重新设 frame 反而把整幅画面上移了一截
//  （顶栏被遮掉一块）。
//  现在：**启动时把当时的视图框记成基线**，之后只在偏离基线时才还原
//  （键盘导致的压小/上移），启动状态一根手指都不碰。
//  用 objc 运行时（C 接口）实现，本文件仍是 .c，不引入 Objective-C 语法。
#if defined(__APPLE__)
#include <objc/objc.h>
#include <objc/runtime.h>
#include <objc/message.h>

// 与 64 位 iOS 上的 CGRect 内存布局一致：origin.x, origin.y, size.width, size.height
typedef struct { double x, y, w, h; } gdxy_cgrect;

static id gdxy_uicall0(id obj, const char* sel)
{
    if (!obj) return NULL;
    return ((id (*)(id, SEL))objc_msgSend)(obj, sel_registerName(sel));
}

static int gdxy_cgequal(gdxy_cgrect a, gdxy_cgrect b)
{
    return a.x > b.x - 1.0 && a.x < b.x + 1.0 &&
           a.y > b.y - 1.0 && a.y < b.y + 1.0 &&
           a.w > b.w - 1.0 && a.w < b.w + 1.0 &&
           a.h > b.h - 1.0 && a.h < b.h + 1.0;
}

// 返回 1 表示做了修正
int gdxy2_ios_keep_view_fullscreen(void)
{
    static int logs = 0;
    static gdxy_cgrect baseline;
    static int hasBaseline = 0;

    id app = gdxy_uicall0((id)objc_getClass("UIApplication"), "sharedApplication");
    if (!app) return 0;
    id win = gdxy_uicall0(app, "keyWindow");
    if (!win)
    {
        id arr = gdxy_uicall0(app, "windows");
        if (arr)
            win = ((id (*)(id, SEL, unsigned long))objc_msgSend)(arr, sel_registerName("objectAtIndex:"), 0);
    }
    if (!win) return 0;

    gdxy_cgrect b = ((gdxy_cgrect (*)(id, SEL))objc_msgSend)(win, sel_registerName("bounds"));
    id vc = gdxy_uicall0(win, "rootViewController");
    id v  = vc ? gdxy_uicall0(vc, "view") : NULL;
    if (!v) return 0;
    gdxy_cgrect f = ((gdxy_cgrect (*)(id, SEL))objc_msgSend)(v, sel_registerName("frame"));

    // 第一次调用 = 启动时的正常状态，原样记成基线，绝不动它
    if (!hasBaseline)
    {
        baseline = f;
        hasBaseline = 1;
        if (logs < 12)
        {
            gdxy2_ios_log("[view] 基线 视图 %.0fx%.0f@%.0f,%.0f（窗口 %.0fx%.0f@%.0f,%.0f）\n",
                          f.w, f.h, f.x, f.y, b.w, b.h, b.x, b.y);
            ++logs;
        }
        return 0;
    }

    if (gdxy_cgequal(f, baseline))
        return 0;                       // 和基线一致：什么都不做（键盘没影响、也没人来改视图）

    if (logs < 12)
    {
        gdxy2_ios_log("[view] 视图变成 %.0fx%.0f@%.0f,%.0f，还原成基线 %.0fx%.0f@%.0f,%.0f\n",
                      f.w, f.h, f.x, f.y, baseline.w, baseline.h, baseline.x, baseline.y);
        ++logs;
    }
    ((void (*)(id, SEL, gdxy_cgrect))objc_msgSend)(v, sel_registerName("setFrame:"), baseline);
    return 1;
}

// ---------------------------------------------------------------- 隐藏底部小横条
//  iPhone 全面屏底部那条白色横条（home indicator）由系统画在视图之上，全屏游戏
//  一般都把它变成"自动隐藏"。UIKit 只给了一个开关：根视图控制器的
//  `prefersHomeIndicatorAutoHidden` —— 返回 YES 后系统会在一小段无触摸时间后
//  把它淡掉；手指再碰到底部才重新露出来。
//
//  2026-12 之前这里只做了一次：取 keyWindow.rootViewController 打补丁。
//  加了启动遮罩窗口（UIWindowLevelAlert+1，见 ios_splash.m）之后就不灵了 ——
//  调用那一刻 keyWindow 往往是启动遮罩那个窗口，补丁打在了它的 UIViewController
//  上，遮罩一销毁就全白费，SDL 真正的窗口 VC 从来没被改过。
//
//  现在改成：
//    1) 在所有窗口里挑"普通层级（level<=1）+ 没隐藏 + 有 rootViewController"的那个，
//       启动遮罩是 Alert+1，天然被排除；
//    2) 补丁挂在 VC 自己的类上（按原类名派生一个唯一子类），只加两个方法：
//       prefersHomeIndicatorAutoHidden → YES
//       preferredScreenEdgesDeferringSystemGestures → UIRectEdgeAll
//       后者让"从底部往上滑"的第一下只把横条唤出来，不会直接把游戏切到桌面，
//       避免点底部 UI 时误退；
//    3) 幂等：随时可以重复调用，只在 VC 的类变了的时候才真的重新挂一遍，
//       所以 main.cpp 可以在启动后一段时间内反复补打（SDL 换窗口也能跟上）。
static unsigned char gdxy_home_indicator_hidden(id self, SEL _cmd)
{
    (void)self; (void)_cmd;
    return 1;
}

static unsigned long gdxy_defer_screen_edges(id self, SEL _cmd)
{
    (void)self; (void)_cmd;
    return 15;                 // UIRectEdgeAll = 上 1 | 左 2 | 下 4 | 右 8
}

// 挑出游戏自己的窗口：普通层级、可见、有根 VC
static id gdxy_game_window(void)
{
    id app = gdxy_uicall0((id)objc_getClass("UIApplication"), "sharedApplication");
    if (!app) return NULL;

    id arr = gdxy_uicall0(app, "windows");
    if (!arr) return gdxy_uicall0(app, "keyWindow");

    const unsigned long n = ((unsigned long (*)(id, SEL))objc_msgSend)(arr, sel_registerName("count"));
    id best = NULL;
    for (unsigned long i = 0; i < n; ++i)
    {
        id w = ((id (*)(id, SEL, unsigned long))objc_msgSend)(arr, sel_registerName("objectAtIndex:"), i);
        if (!w) continue;
        const double level = ((double (*)(id, SEL))objc_msgSend)(w, sel_registerName("windowLevel"));
        if (level > 1.0) continue;                                     // 启动遮罩/键盘窗口跳过
        if (((unsigned char (*)(id, SEL))objc_msgSend)(w, sel_registerName("isHidden"))) continue;
        if (!gdxy_uicall0(w, "rootViewController")) continue;
        best = w;
    }
    return best ? best : gdxy_uicall0(app, "keyWindow");
}

int gdxy2_ios_hide_home_indicator(void)
{
    static Class s_src = Nil;      // 原始类
    static Class s_sub = Nil;      // 我们派生出来的子类

    id win = gdxy_game_window();
    if (!win) return 0;
    id vc = gdxy_uicall0(win, "rootViewController");
    if (!vc) return 0;

    Class cur = object_getClass(vc);
    const char* curName = class_getName(cur);

    if (cur != s_sub && strncmp(curName, "GDXY", 4) != 0)   // 还没挂过（旧版补丁类名也是 GDXY 开头，直接跳过重建）
    {
        char name[192];
        snprintf(name, sizeof(name), "GDXYHomeHidden_%s", curName);
        Class sub = (Class)objc_getClass(name);
        if (!sub)
        {
            sub = objc_allocateClassPair(cur, name, 0);
            if (!sub)
            {
                gdxy2_ios_log("[home] 派生 VC 子类失败（%s）\n", curName);
                return 0;
            }
            class_addMethod(sub, sel_registerName("prefersHomeIndicatorAutoHidden"),
                            (IMP)gdxy_home_indicator_hidden, "B@:");
            class_addMethod(sub, sel_registerName("preferredScreenEdgesDeferringSystemGestures"),
                            (IMP)gdxy_defer_screen_edges, "Q@:");
            objc_registerClassPair(sub);
        }
        object_setClass(vc, sub);
        s_src = cur;
        s_sub = sub;
        gdxy2_ios_log("[home] 根 VC %s → 已挂 prefersHomeIndicatorAutoHidden=YES + 底部手势延迟\n", curName);
    }

    ((void (*)(id, SEL))objc_msgSend)(vc, sel_registerName("setNeedsUpdateOfHomeIndicatorAutoHidden"));

    SEL selEdges = sel_registerName("setNeedsUpdateOfScreenEdgesDeferringSystemGestures");
    if (((unsigned char (*)(id, SEL, SEL))objc_msgSend)(vc, sel_registerName("respondsToSelector:"), selEdges))
        ((void (*)(id, SEL))objc_msgSend)(vc, selEdges);
    return 1;
}

// ---------------------------------------------------------------- 安全区
//  刘海屏横屏时，安全区是左（或右）约 44~59pt，四角圆角约 10~20pt。
//  游戏 HUD 有些控件是死贴屏幕边缘（信息栏在 (0,0)、底部按钮行贴右下、
//  聊天面板贴左下），落在这些区域里就既看不见也点不到。
//  这里把 UIKit 的真实 safeAreaInsets 读出来（单位 pt，正好等于 SDL 窗口坐标像素，
//  因为 iOS 上 SDL_GetWindowSize 返回的是 pt），交给游戏做内缩。
typedef struct { double top, left, bottom, right; } gdxy_uiedgeinsets;

int gdxy2_ios_safe_area(double* l, double* r, double* t, double* b)
{
    if (!l || !r || !t || !b) return 0;
    id app = gdxy_uicall0((id)objc_getClass("UIApplication"), "sharedApplication");
    if (!app) return 0;
    id win = gdxy_uicall0(app, "keyWindow");
    if (!win)
    {
        id arr = gdxy_uicall0(app, "windows");
        if (arr)
            win = ((id (*)(id, SEL, unsigned long))objc_msgSend)(arr, sel_registerName("objectAtIndex:"), 0);
    }
    if (!win) return 0;
    id vc = gdxy_uicall0(win, "rootViewController");
    id v  = vc ? gdxy_uicall0(vc, "view") : NULL;
    if (!v) return 0;

    SEL selInsets = sel_registerName("safeAreaInsets");
    BOOL has = ((BOOL (*)(id, SEL, SEL))objc_msgSend)(v, sel_registerName("respondsToSelector:"), selInsets);
    if (!has) return 0;

    gdxy_uiedgeinsets ins = ((gdxy_uiedgeinsets (*)(id, SEL))objc_msgSend)(v, selInsets);
    if (ins.left < 0) ins.left = 0;
    if (ins.right < 0) ins.right = 0;
    if (ins.top < 0) ins.top = 0;
    if (ins.bottom < 0) ins.bottom = 0;
    *l = ins.left;
    *r = ins.right;
    *t = ins.top;
    *b = ins.bottom;
    return 1;
}
#endif