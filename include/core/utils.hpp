#ifndef UTILS_HPP
#define UTILS_HPP

#include <vector>
#include <cstdint>
#include <string>

extern bool g_logEnabled;
#ifdef GDXY2_RELEASE
// 发行版（Makefile RELEASE=1 定义）：日志一律不开。
//   LOG_ON 无效 → ClearLog() 第一行就 return → 不建 debug.txt.raw / debug.txt，
//   也不装 atexit 归一化和 1.5s 看门狗线程；Log() 全是空调用。
#define LOG_ON()        (g_logEnabled = false)
#define LOG_OFF()       (g_logEnabled = false)
#else
#define LOG_ON()        (g_logEnabled = true)
#define LOG_OFF()       (g_logEnabled = false)
#endif


enum class FileFormat {
    Unknown,
    AudioWav,
    AudioMp3ID3,
    AudioMp3Frame,
    AudioOgg,
    AudioFlac,
    ImagePng,
    ImageJpeg,
    ImageBmp,
    ImageTga,
    ImageGif,
    ImageWebp,
    ImagePsd
};

FileFormat DetectFormat(const uint8_t* data, size_t size);
FileFormat DetectFormat(const std::vector<uint8_t>& data);
const char* FormatName(FileFormat f);
bool IsAudioFormat(FileFormat f);
bool IsImageFormat(FileFormat f);
void ClearLog();
void InstallCrashHandler();   // SDL_Init 等库会覆盖 UnhandledExceptionFilter，关键退出路径前重新挂上
void Log(const char* fmt, ...);
std::string GbkToUtf8(const char* gbk);
std::string Utf8ToGbk(const std::string& utf8);
std::vector<uint8_t> ReadFile(const char* filename);
void DumpMemory();


// ==================== 资源路径（全项目唯一登记处）====================
//   换盘符 / 换目录 / 打包发行：只改 utils.cpp 里这几个常量，
//   或用环境变量覆盖（GDXY_DATA=解包data目录，GDXY_DB=存档库路径）。
//   其它文件一律不准再写 "D:/..." 或 "assets\\..." 这样的字面量。
const char* ResDataRoot();       // 解包后的客户端 data 目录（UTF-8）
const char* ResDataRootGbk();    // 同上，GBK 版（fopen / ifstream 用）
const char* ResWdfDir();         // WDF 数据目录（主）
const char* ResWdfDirAlt();
const char* ResWdfDirGbk();   // 同上，GBK 版（FindFirstFileA / fopen 用）      // WDF 数据目录（备用）
const char* ResAssetsDir();      // 工程自带素材目录（相对 exe 工作目录）
const char* ResDbFile();         // 单机存档库
const char* ResLuaClientDir();   // lua 客户端源码目录

std::string ResDataPath(const char* rel);      // data 根 + rel（'/' 分隔）
std::string ResDataPathGbk(const char* rel);   // 同上，返回 GBK 串
std::string ResAssetsPath(const char* rel);    // assets 根 + rel（'\\' 分隔）
std::string ResFindPath(const char* name);     // 只给文件名：自动在 assets / data / data/dbq / 任意子目录里找（PC 与安卓同一套素材）
std::string ResDbPath();                       // 存档库完整相对路径
std::string ResLuaClientPath(const char* rel); // lua 客户端源码 + rel


// 编码自适应：已是合法 UTF-8 就原样返回，否则按 GBK 转换（库里存的键/列名都是 UTF-8，老 GBK 字面量也能过）
bool IsValidUtf8(const char* s);
std::string ToUtf8Auto(const char* s);

bool ResSetDataRoot(const char* dir);          // 运行时覆盖 data 根（目录不存在返回 false）
bool ResSetDbFile(const char* file);           // 运行时覆盖存档库路径

// SDL2_mixer 初始化：可重复调用（已开就不再开）。登录页的音效/角色音效都靠它，
// 必须在建 LoginScene 之前调一次，否则登录阶段 mixer 没起、音效全被判失败。
bool EnsureAudioInit();

#endif // UTILS_HPP