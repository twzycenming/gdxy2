#pragma once
// ============================================================================
//  DkLauncher -- 多开启动器外壳（原 src/dk.c，已改成 C++ 源码 src/dk.cpp）
//
//  这套东西是客户端原来的 Jcxy 多开外壳：
//    · 第一个调用 StartJc 的进程建出外壳窗口（标题栏 + 标签页 + 加号/菜单按钮），
//      并把自己的游戏窗口塞进第一个标签页（去掉边框、SetParent 成子窗口）；
//    · 外壳的「+」按钮会用 ShellExecute 再拉一份游戏进程，找到它的主窗口后同样塞进新标签页
//      （最多 5 个，见 dk.cpp 的 MAX_GAMES）。
//    · SetName 改当前标签页标题/图标，Setbq 改标签底色，Sethd 注册标签关闭回调，
//      SetAutoLoginCallback 注册「自动登录」回调。
//
//  工程里按「直接链进 exe」的方式使用（Makefile 已把 src/dk.cpp 收进编译）；
//  如果以后要单独打成 dk.dll，这里的 5 个符号在 dk.cpp 里都是 __declspec(dllexport)。
//  调用约定保持 C（extern "C"），避免 C++ 名字修饰，GetProcAddress 也能直接找。
// ============================================================================

#include <windows.h>

// 标签关闭 / 状态回调：index 是标签序号（0 起），processId 是该游戏进程 pid
typedef void (__stdcall *Bqhd)(int index, DWORD processId, const char* gameTitle, const char* message);

// 自动登录回调（外壳点「自动登录」时按标签逐个回调）
typedef void (__stdcall *AutoLoginCallback)(int index, DWORD processId, const char* gameTitle);

extern "C" {

// 建立/加入多开外壳。
//   gameDir : 游戏目录（可传 NULL；NULL 时用本进程 exe 所在目录，外壳「+」按钮靠它拉新进程）
//   hGameWnd: 本进程的游戏主窗口（Win32 HWND）；NULL 时只建外壳，不塞第一个标签
//   返回 1 成功，0 失败（例如已经有别的外壳在处理）
int StartJc(const char* gameDir, HWND hGameWnd);

// 设置当前标签页标题 + 图标。
//   iconPath 支持普通文件路径，也支持：
//     "MEM:<指针>:<宽>:<高>"  内存里的 BGRA 像素（本进程直接拷，其它进程走临时文件+WM_COPYDATA）
//     "NONE"                 清空图标（没有主角头像的登录页/创建角色页用，标签前面不显示图）
//   多开时每个游戏进程各自调用，外壳按「调用方 pid」找对应标签，各标签互不串图。
int SetName(const char* title, const char* iconPath);

// 设置标签底色方案（dk.cpp GetColorByType）
int Setbq(int colorType);

// 注册标签关闭回调
void Sethd(Bqhd callback);

// 注册自动登录回调
void SetAutoLoginCallback(AutoLoginCallback callback);

// 在外壳里改游戏窗口（客户区）尺寸：多开外壳把游戏窗口 SetParent 成了
// WS_CHILD 子窗口，SDL_SetWindowSize 在这种窗口上改不动 HWND，必须由外壳
// 把「外壳窗口尺寸 + 子窗口尺寸」一起改；子窗口收到 WM_SIZE 后 SDL/main
// 自己会重排 UI 并抛 SDL_WINDOWEVENT_SIZE_CHANGED。
//   w,h : 目标客户区尺寸（游戏分辨率）
//   返回 1 = 已由外壳处理（多开时其它标签的窗口会被统一改成同一个尺寸）；
//   返回 0 = 当前没在跑外壳（单开模式），调用方继续走 SDL_SetWindowSize。
//   任意标签都可以改分辨率：改完之后所有标签的窗口都会被统一成这个尺寸。
int JcResizeGameWindow(int w, int h);

// 任意标签进程用：gameWnd 是本进程的游戏窗口 HWND（SDL 里通过
// SDL_GetWindowWMInfo 取）。多开时这个窗口被嵌成了外壳的子窗口，
// 本进程不是外壳的话会把请求转发给外壳进程处理（外壳负责连壳带
// 其它标签一起改成同一尺寸）。
//   返回 1 = 外壳已处理；0 = 没跑外壳 / 窗口没嵌入外壳。
int JcResizeGameWindowEx(HWND gameWnd, int w, int h);

// 是否已经有别的进程建好了多开外壳（只查类名 Jcxy 的顶层窗口）。
//   返回 1 = 有；0 = 没有。第 2 个及以后的游戏进程靠它决定「先别自己显示窗口」。
int JcLauncherAlive(void);

// 游戏画出第一帧之后调用：把外壳（连带里面的游戏窗口）显示出来。
//   外壳和游戏窗口都是隐藏创建的，这样启动时不会先看到一块外壳蓝底、再看到画面跳进去。
//   返回 1 = 本进程就是外壳，已显示；0 = 不是外壳（窗口由外壳进程负责显示）。
int JcRevealLauncher(void);

// 取基准分辨率（第 1 个标签的游戏窗口客户区尺寸），用于把系统的分辨率单选
// 按钮退回基准那一档（配合 JcResizeGameWindow 的 -1 返回值）。
//   返回 1 = 拿到，w/h 有值；0 = 没跑外壳或第 1 个标签还没有游戏窗口。
int JcGetBaseGameSize(int* w, int* h);

// 宿主进程自己的游戏已经退出（存档/世界同步都做完）之后调用：
//   继续跑外壳的消息循环，让外壳里剩下的标签照常用，直到用户关掉外壳。
//   返回 0 = 外壳已关闭（调用方可以正常 return 退出进程，不会带回别的标签）。
int JcRunShellLoop(void);

} // extern "C"
