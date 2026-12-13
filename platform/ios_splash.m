// ============================================================================
//  ios_splash.m -- 原生启动遮罩（UIKit）
//
//  为什么需要它：
//    34 张加密表是 C++ 全局对象，在 main() 之前就构造完了。那段时间进程还没有
//    任何窗口，游戏自己画不了东西；系统贴的 UILaunchScreen 只在大约
//    didFinishLaunching 返回时就被撤掉，于是真机上会看到
//    「启动图 → 一小段纯黑 → SDL 进度条」。
//
//  做法：
//    自己在 UIKit 层造一个独立的 UIWindow（windowLevel 高于普通窗口），
//    背景色和启动图一样、中间贴同一张 LaunchImage.png、下面一行文字。
//    这个窗口在 main() 一开始就挂上去，一路盖住 SDL 的黑窗口，
//    等登录界面第一帧真正画出来之后再隐藏，中间的文字可以随时更新
//    （gdxy2_ios_splash_show("正在加载数据表…")）。
//
//  线程注意：
//    SDL 的 main 跑在非主线程，UIKit 只能在主线程动，所以这里所有 UIKit 操作
//    都 dispatch 到主队列，调用方随便哪个线程都能调。
// ============================================================================

#import <UIKit/UIKit.h>
#import <dispatch/dispatch.h>

#include <stddef.h>

// 直接借用 ios_entry.c 里的启动日志（写在 Documents/gdxy2_boot.log）。
// 注意这边不能 include 那个头，签名对得上就行。
void gdxy2_ios_log(const char* fmt, ...);

static UIWindow*  g_splashWindow = nil;
static UILabel*   g_splashLabel  = nil;
static UIImageView* g_splashImage = nil;
static int        g_splashShown  = 0;

// 深色底 + 金字的配色，和 LaunchImage.png / SDL 进度条保持一致
static UIColor* SplashBg(void)
{
    return [UIColor colorWithRed:(12.0 / 255.0) green:(10.0 / 255.0) blue:(8.0 / 255.0) alpha:1.0];
}
static UIColor* SplashGold(void)
{
    return [UIColor colorWithRed:(214.0 / 255.0) green:(182.0 / 255.0) blue:(110.0 / 255.0) alpha:1.0];
}

// 启动图：先按名字找（.app 根目录里的 LaunchImage.png），
//   找不到再按路径直读（imageNamed 对散装 png 偶尔会失手）。
static UIImage* SplashImage(void)
{
    UIImage* img = [UIImage imageNamed:@"LaunchImage"];
    if (img) return img;
    NSString* p = [[NSBundle mainBundle] pathForResource:@"LaunchImage" ofType:@"png"];
    if (p) return [UIImage imageWithContentsOfFile:p];
    return nil;
}

static void SplashBuild(NSString* text)
{
    CGRect screen = [UIScreen mainScreen].bounds;

    UIWindow* win = [[UIWindow alloc] initWithFrame:screen];
    win.windowLevel = UIWindowLevelAlert + 1;      // 盖在 SDL 窗口之上
    win.backgroundColor = SplashBg();

    UIViewController* vc = [[UIViewController alloc] init];
    vc.view.backgroundColor = SplashBg();
    vc.view.frame = screen;

    // 启动图（就是 Info.plist 里 UILaunchScreen 指向的那张）：
    //   必须铺满整屏。以前是按图片原始尺寸居中（contentMode=Center），
    //   在 2.16:1 的横屏上就是中间一小块 + 四周底色，看着像"没加载完"。
    //   现在 frame 直接给整屏、contentMode 用 ScaleAspectFill（等同系统启动屏的
    //   填充方式：按短边铺满、多出来的长边裁掉），横屏/刘海机型都是满屏。
    UIImage* img = SplashImage();
    if (img)
    {
        UIImageView* iv = [[UIImageView alloc] initWithImage:img];
        iv.frame = screen;
        iv.contentMode = UIViewContentModeScaleAspectFill;
        iv.clipsToBounds = YES;
        iv.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
        iv.userInteractionEnabled = NO;
        [vc.view addSubview:iv];
        g_splashImage = iv;
    }
    gdxy2_ios_log("[splash] 建遮罩 屏幕=%.0fx%.0f 启动图=%s\n",
                  screen.size.width, screen.size.height, img ? "OK" : "缺失");

    // 下面一行状态文字（启动图里已经画了「正在启动…」，这里换成实时的阶段说明）
    CGRect labelRect = CGRectMake(0, screen.size.height - 34.0, screen.size.width, 22.0);
    UILabel* lb = [[UILabel alloc] initWithFrame:labelRect];
    lb.backgroundColor = [UIColor clearColor];
    lb.textColor = SplashGold();
    lb.textAlignment = NSTextAlignmentCenter;
    lb.font = [UIFont systemFontOfSize:14.0];
    lb.text = text;
    lb.userInteractionEnabled = NO;
    [vc.view addSubview:lb];

    win.rootViewController = vc;
    win.userInteractionEnabled = NO;   // 只做遮罩，不吃触摸
    win.hidden = NO;
    [win makeKeyAndVisible];

    g_splashWindow = win;
    g_splashLabel = lb;
    gdxy2_ios_log("[splash] 窗口已挂上 hidden=%d 层级=%.0f\n",
                  (int)win.hidden, (double)win.windowLevel);
}

// 显示 / 更新文字。重复调用只改文字，不会重复建窗口。
void gdxy2_ios_splash_show(const char* textUtf8)
{
    // 注意：这个工程没开 ARC，block 捕获 ObjC 对象不会 retain，
    //   而字符串是在调用线程（SDL 的 main 线程）上造的、block 在主队列执行，
    //   所以这里必须用 alloc/init 拿一个 +1 的强引用，别用 autorelease 的便捷构造。
    NSString* t = textUtf8 ? [[NSString alloc] initWithUTF8String:textUtf8] : nil;
    if (!t) t = @"正在启动…";

    dispatch_async(dispatch_get_main_queue(), ^{
        if (g_splashWindow)
        {
            if (g_splashLabel) g_splashLabel.text = t;
            // 有些时点 makeKeyAndVisible 会被后来的窗口顶掉 / 被系统忽略，
            //   每次更新文字时顺手确认一次"还在显示、还在最上层"。
            if (g_splashWindow.hidden || !g_splashWindow.isKeyWindow)
            {
                g_splashWindow.hidden = NO;
                [g_splashWindow makeKeyAndVisible];
                if (++g_splashShown <= 3)
                    gdxy2_ios_log("[splash] 重新置顶（hidden=%d key=%d）\n",
                                  (int)g_splashWindow.hidden, (int)g_splashWindow.isKeyWindow);
            }
            return;
        }
        SplashBuild(t);
    });
}

// 隐藏（登录界面已经能画了再调）
void gdxy2_ios_splash_hide(void)
{
    dispatch_async(dispatch_get_main_queue(), ^{
        UIWindow* win = g_splashWindow;
        if (!win) return;
        g_splashWindow = nil;
        g_splashLabel = nil;
        g_splashImage = nil;
        win.hidden = YES;
        win.rootViewController = nil;
        gdxy2_ios_log("[splash] 已撤掉遮罩\n");

        // 遮罩窗口之前是 keyWindow，撤掉之后把 key 还给剩下那个（SDL 的窗口），
        //   否则输入框/输入法可能收不到键盘焦点。
        NSArray* wins = [UIApplication sharedApplication].windows;
        for (UIWindow* w in wins)
        {
            if (w != win && !w.hidden)
            {
                [w makeKeyAndVisible];
                gdxy2_ios_log("[splash] key 交还给 boot 窗口 %p\n", (void*)w);
                break;
            }
        }
    });
}
