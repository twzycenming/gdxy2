#pragma once
// ===========================================================================
//  include/net/net_update.h
//  ---------------------------------------------------------------------------
//  移动端（安卓 / iOS）资源增量更新。
//
//  为什么单独做一套：PC 端的自动更新是 openh.dll 里的自研 TCP 协议
//  （连 9527，命令 1014/1016 更新 exe、8100 系列下发文件），那个 DLL 是
//  Windows 专用的，安卓/iOS 加载不了。这里用 POSIX socket 把同一套协议里
//  「认证 + 登录 + 按文件名下文件」这一小段重写了一遍，所以：
//    · 服务端一行不用改（还是那台机器的 9527 端口）
//    · 已接入第 2 层控制通道加密：先 X25519 + Ed25519 验签握手，
//      再走 XSalsa20-Poly1305 加密帧；不再兼容旧版明文/XOR 服务端
//
//  更新流程：
//    1. 连服务端 → 1003 认证 → 1006 登录
//    2. 请求 res_manifest.txt（服务端上放在 xy2.rar 同一个目录）
//    3. 逐条比对本地文件大小，只下缺的/变了的
//    4. 落盘到 <私有目录>/assets/...，写完更新版本号
//
//  落盘位置和 platform/android_assets.cpp 的解包目录是同一个：
//    /data/data/<包名>/files/assets/...
//  那边解压逻辑是「本地已存在就跳过」，所以这里写进去的新文件不会被
//  apk 里的旧文件覆盖，游戏按相对路径 assets/... 直接读到。
//
//  PC 端这个模块是空实现（返回 supported=false），不影响原有 openh 链路。
// ===========================================================================

#include <string>

namespace netupd {

enum State
{
    ST_IDLE = 0,   // 还没启动
    ST_CHECK,      // 正在取清单 / 比对
    ST_UPDATE,     // 正在下载
    ST_OK,         // 有更新且已全部下完
    ST_NONE,       // 已是最新，无事可做
    ST_FAIL,       // 连不上 / 认证失败 / 清单坏了
    ST_INSTALL     // 新版 apk 已下好，等主线程拉起系统安装器
};

struct Status
{
    int  state;
    int  percent;       // 0..100，整体进度
    int  doneFiles;     // 已完成文件数
    int  totalFiles;    // 需要下载的文件总数
    char text[160];     // 给登录页顶部显示的一行文案（UTF-8）
    char apkPath[256];  // ST_INSTALL 时有效：下好的 apk 绝对路径
};

// 是否编译进了实现（PC 端 = false）
bool Supported();

// 启动后台更新线程。幂等：重复调用直接返回。
// 连不上服务端时会很快进入 ST_FAIL，不会卡住游戏。
void Start();

// 关掉线程（退出前调一次即可，不调也能正常退出）
void Stop();

// 主线程每帧轮询，拿当前状态
Status Poll();

// 用系统安装器打开一个 apk（安卓走 JNI 起 ACTION_VIEW，iOS/PC 返回 false）
bool InstallApk(const char* utf8Path);

// 当前进程的版本串（编译期 -DGDXY2_APP_VERSION 注入）
const char* AppVersion();

}  // namespace netupd