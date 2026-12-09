// ===========================================================================
//  platform/android_dk_stub.cpp
//  ---------------------------------------------------------------------------
//  安卓侧对两个"只在 PC 上有意义"的模块给空实现：
//
//    1) src/dk.cpp       多开启动器外壳（Win32 窗口 + SetParent 嵌入 + 标签页）
//       -> 安卓一个进程一个 Activity，没有"外壳窗口"这回事，全部返回
//          "没在跑外壳"，main.cpp 里就会走单开分支（SDL 自己管窗口）。
//
//    2) src/PlayerNet.cpp 同机多客户端共享内存（PlayerWorld）
//       -> 安卓不允许多开同一包名同时跑，共享区没有意义，全部返回"没有别人"。
//
//  只在 __ANDROID__ 下参与编译；PC 版仍然链 src/dk.cpp 与 src/PlayerNet.cpp。
// ===========================================================================
#if defined(__ANDROID__) || defined(GDXY2_IOS)

#include <windows.h>
#include "DkLauncher.h"
#include "PlayerNet.h"

// ---------------------------------------------------------------------------
//  多开外壳
// ---------------------------------------------------------------------------
extern "C" {

int StartJc(const char*, HWND)              { return 0; }   // 0 = 没建外壳
int SetName(const char*, const char*)       { return 0; }
int Setbq(int)                              { return 0; }
void Sethd(Bqhd)                            {}
void SetAutoLoginCallback(AutoLoginCallback){}

int JcResizeGameWindow(int, int)            { return 0; }   // 0 = 没跑外壳，调用方自己 SDL_SetWindowSize
int JcResizeGameWindowEx(HWND, int, int)    { return 0; }
int JcLauncherAlive(void)                   { return 0; }
int JcRevealLauncher(void)                  { return 0; }
int JcGetBaseGameSize(int*, int*)           { return 0; }
int JcRunShellLoop(void)                    { return 0; }

} // extern "C"

// ---------------------------------------------------------------------------
//  同机多客户端世界（共享内存）
// ---------------------------------------------------------------------------
namespace PlayerWorld {

bool Attach()                        { return false; }
void Detach()                        {}
void Publish(const NetAvatar&)       {}
int  Peers(NetAvatar*, int)          { return 0; }
int  SlotCount()                     { return 0; }

} // namespace PlayerWorld

#endif // __ANDROID__