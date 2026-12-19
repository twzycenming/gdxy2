#ifndef H264_BRIDGE_H
#define H264_BRIDGE_H

/*
 * 给 was_test.exe（游戏本体）用的最薄 C 接口。
 *
 * 设计原则：游戏只调 3 个函数，其它全在后台线程里做，绝对不碰游戏主循环：
 *   main() 开头   : H264_Init("gdxy2.ini");   // 读配置 + 加载 DLL + 起后台线程
 *   main() 退出前 : H264_Shutdown();
 *   （可选）菜单  : H264_UpdateExe() / H264_UpdateDll() 手动触发检查
 *
 * 后台线程每秒 Tick 一次，负责：异步连接、断线重连、版本比对、
 * openh_update.dll 热替换、monitor_update.exe 下载完成后重启更新。
 */

#ifdef __cplusplus
#include "openh_api.h"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* 返回 1=就绪，0=失败（用 H264_LastError 取原因） */
int         H264_Init(const char* iniPath);
void        H264_Shutdown(void);

int         H264_Ready(void);          /* DLL 是否加载成功 */
int         H264_Connected(void);      /* 是否已连上服务端 */
int         H264_ConnectState(void);   /* 0 空闲 / 1 连接中 / 2 已连接 / 3 失败 */

/* 手动触发（可在菜单/热键里调，不阻塞主线程太久，只是发个包） */
int         H264_UpdateExe(void);      /* 查服务端主程序版本，不一致会自动下载并重启 */
int         H264_UpdateDll(void);      /* 查服务端 DLL 版本，不一致会自动热更新 */

/*
 * 主程序替换只能在"安全点"做（Apply 内部 ExitProcess，会跳过退出存档落盘）。
 * 用法：主循环里（登录页这类安全点）每帧调一次 H264_ExeUpdateReady()，
 *       返回 1 时先 FlushNow 存档，再调 H264_ApplyExeUpdate() 让它替换并重启。
 */
int         H264_ExeUpdateReady(void);  /* 新版 exe 已下载且身份校验通过 */
int         H264_ApplyExeUpdate(void); /* 替换并重启，正常不返回 */

/*
 * 启动即强制升级（防"玩家不点确定、直接杀进程"绕过更新）。
 *
 * 场景：后台已经把新版下成 exe 同目录的 monitor_update.exe，但玩家没点弹窗里的
 * 「确定」继续玩，甚至直接结束进程 —— 那次 ExitProcess 前的替换就没发生。
 * 下次启动时，在本进程还什么都没占（窗口/存档/网络都没起）的时候调一次本函数：
 *   0 = 没有待替换的新版（或残留文件不合法/比本 exe 旧），正常继续启动；
 *   1 = 发现合法新版，已拉起替换脚本；本函数随后 ExitProcess(0)，不会再返回，
 *       脚本等本进程退出 → 覆盖 was_test.exe → 重新启动 was_test.exe（即最新版）。
 * 注意：必须在 main 最前面、任何窗口/日志/存档初始化之前调用。
 */
int         H264_ForceApplyPendingUpdate(void);
/* exe 更新状态：0=空闲 1=正在查版本 2=正在下载 3=已下载待重启 4=失败 */
int         H264_ExeUpdateState(void);

const char* H264_StatusText(void);     /* 连接状态一行文本 */
const char* H264_LastError(void);      /* Init 失败原因 */
const char* H264_DllVersion(void);
const char* H264_ServerDllVersion(void);
const char* H264_ExeUpdateText(void);
int         H264_ExeUpdatePercent(void);
const char* H264_DllUpdateText(void);

/*
 * 服务端 GM 管理指令（服务端界面【GM管理】按钮下发，主循环里每帧调一次轮询）。
 *   op = H264_GM_OP_ADD_XIANYU : value = 要增加的仙玉数量
 *   op = H264_GM_OP_ADD_ITEM   : value = 数量，text = 物品名（预留，暂未实现）
 *   op = H264_GM_OP_ADD_EQUIP  : text = 装备名（预留，暂未实现）
 * 返回 1 = 取到一条指令（已填入 out），0 = 当前没有。
 */
enum {
    H264_GM_OP_ADD_XIANYU = 1,
    H264_GM_OP_ADD_ITEM   = 2,
    H264_GM_OP_ADD_EQUIP  = 3,
    H264_GM_OP_SET_AUTH   = 4,  /* value = 授权位：1=已授权 0=未授权 */
    H264_GM_OP_SET_OFFLINE_AUTH = 5 /* text = 离线授权码（服务端 GM 窗口【离线授权】下发） */
};
typedef struct H264_GmCommand
{
    int       op;
    long long value;
    char      text[1024];
} H264_GmCommand;
int         H264_PollGmCommand(H264_GmCommand* out);

/*
 * 服务端授权位（服务端 GM管理窗口【授权】/【取消授权】下发，登录握手结束时自动同步一次）。
 *   1 = 已授权：F12 可打开 GM 面板、左上角商城按钮可点
 *   0 = 未授权（默认）：两者都被拦住；与服务端断开连接后自动回到 0
 * 调试用途：进程环境变量 GDXY2_NOAUTH=1 可跳过门禁（只在本地验证时用）。
 */
int         H264_GmAuthorized(void);
void        H264_SetGmAuthorized(int on);

/* 本机唯一硬盘标识（转发自 openh.dll 的 GetDiskUniqueId，离线授权按它绑定机器） */
int         H264_GetDiskUniqueId(char* out, int size);

/* 向服务端回报本机离线授权状态：valid=1 有效 / 0 无或已过期，days=剩余天数 */
int         H264_SetOfflineAuthStatus(int valid, int days);

/*
 * 全量接口表：openh.dll 的 51 个业务导出已经按名字全部 GetProcAddress 到这张表上，
 * 返回 NULL 表示 DLL 还没加载成功。除本文件已封装的三块（连接/主程序更新/DLL 热更新）之外，
 * 其余接口直接按需调用即可，例如：
 *      H264_Api()->StartRecord("D:\\a.mp4", 0);
 *      H264_Api()->P2PSendMessage(id, "hi");
 *      H264_Api()->RestartPC();
 * 注意：这些调用都要求当前进程是 openh.dll 的主实例（否则返回 -100）。
 */
const OpenhApi* H264_Api(void);

#ifdef __cplusplus
}
#endif

#endif /* H264_BRIDGE_H */
