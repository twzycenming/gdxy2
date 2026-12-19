// ===========================================================================
//  platform/android_openh_stub.cpp
//  ---------------------------------------------------------------------------
//  openh 桥接层（src/openh_bridge/*.cpp）的安卓空实现。
//
//  原来那三个 .cpp 干的是：LoadLibraryA("openh.dll") + GetProcAddress + 后台线程
//  做网络连接 / 主程序自更新 / DLL 热更新 —— 全是 Windows + 外挂 DLL 的玩法，
//  安卓上既没有 DLL 也没有这条升级链，编进来只会带来一堆线程与文件时间 API。
//
//  所以安卓构建**不编** src/openh_bridge/*.cpp，改由本文件实现 h264_bridge.h
//  对外的那组 C 接口：一律返回"不可用"，main.cpp 里的调用点自然全部走"没连上
//  服务器"的分支，游戏照常单机运行。
// ===========================================================================
#if defined(__ANDROID__) || defined(GDXY2_IOS)

#include "../../src/openh_bridge/h264_bridge.h"

extern "C" {

int  H264_Init(const char*)            { return 0; }   // 0 = 没就绪，H264_LastError 给原因
void H264_Shutdown(void)               {}

int  H264_Ready(void)                  { return 0; }
int  H264_Connected(void)              { return 0; }
int  H264_ConnectState(void)           { return 0; }   // 0 空闲

int  H264_UpdateExe(void)              { return 0; }
int  H264_UpdateDll(void)              { return 0; }

int  H264_ExeUpdateReady(void)         { return 0; }
int  H264_ApplyExeUpdate(void)         { return 0; }
int  H264_ForceApplyPendingUpdate(void){ return 0; }
int  H264_ExeUpdateState(void)         { return 0; }

const char* H264_StatusText(void)      { return "单机版（安卓不带 openh 网络桥）"; }
const char* H264_LastError(void)       { return "openh 桥接层在安卓构建中被排除"; }
const char* H264_DllVersion(void)      { return ""; }
const char* H264_ServerDllVersion(void){ return ""; }
const char* H264_ExeUpdateText(void)   { return ""; }
int         H264_ExeUpdatePercent(void){ return 0; }
const char* H264_DllUpdateText(void)   { return ""; }

const OpenhApi* H264_Api(void)         { return nullptr; }   // 调用方都会判空

/* ---- 服务端 GM / 授权接口：移动端单机版没有服务端下发能力，统一空实现 ---- */
int  H264_PollGmCommand(H264_GmCommand*) { return 0; }
int  H264_GmAuthorized(void)             { return 0; }
void H264_SetGmAuthorized(int)           {}
int  H264_GetDiskUniqueId(char* out, int size)
{
    if (out && size > 0) out[0] = '\0';
    return 0;
}
int  H264_SetOfflineAuthStatus(int, int) { return 0; }

} // extern "C"

#endif // __ANDROID__