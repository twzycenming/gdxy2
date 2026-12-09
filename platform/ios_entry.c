// ===========================================================================
//  ios_entry.c -- iOS 侧的启动前准备（工作目录 + assets 软链）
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
//    · .app 包是只读的，chdir 进去资源能读、日志写不了；
//    · Documents 可写，但里面没有资源。
//  所以这里这么干：
//    cwd = Documents/gdxy2/            （SDL_GetPrefPath，可写）
//    Documents/gdxy2/assets -> .app/assets   （软链，只读资源照旧能相对访问）
//  第一次启动只是建一个软链，不做任何拷贝，秒开；读写两条路都不冲突。
//  软链建不出来（极少见）时回退成 chdir 到 bundle —— 游戏能跑，只是写不了日志。
// ===========================================================================
#define SDL_MAIN_HANDLED          // 只是用 SDL 的文件系统函数，别让 SDL 改 main
#include <SDL2/SDL.h>
#include <unistd.h>
#include <sys/stat.h>
#include <stdio.h>

void gdxy2_ios_prepare(void)
{
    char* base = SDL_GetBasePath();                  // /var/containers/Bundle/Application/<uuid>/gdxy2.app/
    char* pref = SDL_GetPrefPath("gdxy2", "gdxy2");  // .../Documents/gdxy2/  （末尾带 /）

    if (base && pref) {
        if (chdir(pref) == 0) {
            struct stat st;
            if (lstat("assets", &st) != 0) {
                char target[4096];
                snprintf(target, sizeof(target), "%sassets", base);
                if (symlink(target, "assets") != 0) {
                    fprintf(stderr, "[gdxy2] symlink(assets) 失败，回退到 bundle 目录（只读）\n");
                    chdir(base);
                }
            }
        } else {
            fprintf(stderr, "[gdxy2] chdir(PrefPath) 失败，回退到 bundle 目录（只读）\n");
            chdir(base);
        }
    } else {
        if (base) chdir(base);
    }

    if (pref) SDL_free(pref);
    if (base) SDL_free(base);
}