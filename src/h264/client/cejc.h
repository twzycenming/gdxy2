//cejc.h

#ifndef CEJC_H
#define CEJC_H

// 切换输入法 (模拟 Ctrl+Space)
void qhsrf();

// 结束指定名称的进程，返回成功终止的进程数量
int jsjc(const char* processName);

// 重启电脑，成功返回1，失败返回0
int restartPC();

// 关闭电脑，成功返回1，失败返回0
int shutdownPC();

// 执行程序
// filePath: 程序或脚本路径
// progType: 类型标识 ("exe", "bat", "cmd", "vbs", "vbe", "ps1", "py")，为空则默认按exe处理
// 成功返回1，失败返回0
int runProgram(const char* filePath, const char* progType);

// 获取当前所有可见窗口进程信息
// 返回格式: "PID|进程名|窗口标题\n"
// 注意: 返回的是内部静态字符串指针，非线程安全，请勿在多线程中并发调用或长期持有
const char* getAppProcesses();

// 启动/停止内存保护(黑名单查杀)线程
// enable: 1=启动, 0=停止
// intervalMs: 检查间隔(毫秒)，仅在启动时有效，<=0则使用默认值
// 返回: 1=操作成功, 0=创建失败, -1=状态冲突(重复启动/停止)
int startMemoryGuard(int enable, int intervalMs);

// 查询内存保护线程是否正在运行
// 返回: 1=运行中, 0=未运行
int isMemoryGuardRunning();

// 手动执行一次黑名单进程查杀
// 返回成功终止的进程数量
int scanOnce();

// 初始化模块 (异步启动监控线程，带500ms延迟以确保全局变量就绪)
void cejc_init();

// 清理模块资源 (停止监控线程并释放句柄，程序退出前必须调用)
void cejc_cleanup();

#endif // CEJC_H