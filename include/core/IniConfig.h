#pragma once
// IniConfig：极简 ini 读写（只做「读一个 int / 一个字符串」和「不存在就建模板」两件事）
//   · 位置：优先 exe 同目录（GetModuleFileName 反推），找不到再试当前工作目录；
//   · 语法：; 或 # 开头是注释，[节] 起一行，键 = 值；节名/键名大小写不敏感；
//   · 写入：UTF-8 无 BOM，换行 LF（Windows 记事本也能正常打开）。
//   游戏里现在用到的是 gdxy2.ini 的 [Launcher] Enable（1=多开标签启用，0=不启用）。
#include <string>

namespace IniConfig {

// 解析配置文件的真实路径（exe 同目录优先）；found=false 表示文件不存在
std::string ResolvePath(const char* fileName, bool* found = nullptr);

// 读 [section] key 的整数值，成功返回 true（找不到文件/节/键/不是数字 → false）
bool ReadInt(const char* fileName, const char* section, const char* key, int* out);

// 读 [section] key 的字符串值（去掉首尾空白），成功返回 true
bool ReadString(const char* fileName, const char* section, const char* key, std::string* out);

// 写 [section] key = value（整数）：原地改这一行，找不到键就插在节标题下一行，
// 找不到整个节就追加到文件末尾；其余行（含注释、顺序、换行风格）原样保留。
// 成功返回 true（文件写不进去也返回 false，不抛异常）
bool SetInt(const char* fileName, const char* section, const char* key, int value);

// 文件不存在时按 content 创建（返回写出的路径；已存在则原样返回、不覆盖用户配置）
// 成功返回 true，outPath 可选
bool WriteIfMissing(const char* fileName, const std::string& content, std::string* outPath = nullptr);

} // namespace IniConfig
