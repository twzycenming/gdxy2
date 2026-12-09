// IniConfig.cpp —— 极简 ini 读取（游戏配置用，不依赖第三方库）
#include "core/IniConfig.h"

#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cctype>
#include <fstream>
#include <vector>

namespace {

constexpr int kMaxReadBytes = 512 * 1024;   // 配置文件不该这么大，超过就只看前 512KB

std::string Trim(const std::string& s)
{
    size_t b = 0, e = s.size();
    while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) ++b;
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) --e;
    return s.substr(b, e - b);
}

std::string Lower(std::string s)
{
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

// exe 同目录下的 fileName；取不到 exe 路径时退化成相对路径
std::string ExeDirPath(const char* fileName)
{
    char buf[MAX_PATH * 2] = {0};
    if (GetModuleFileNameA(nullptr, buf, (DWORD)(sizeof(buf) / sizeof(buf[0]))) <= 0)
        return std::string(fileName);
    std::string p(buf);
    size_t slash = p.find_last_of("\\/");
    if (slash == std::string::npos) return std::string(fileName);
    return p.substr(0, slash + 1) + fileName;
}

bool FileExists(const std::string& p)
{
    FILE* fp = fopen(p.c_str(), "rb");
    if (!fp) return false;
    fclose(fp);
    return true;
}

bool ReadAll(const std::string& path, std::string* out)
{
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::string s((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (s.size() > (size_t)kMaxReadBytes) s.resize(kMaxReadBytes);
    *out = s;
    return true;
}

// 在文本里找 [section] key 的值（返回 false = 没找到）
bool Lookup(const std::string& text, const char* section, const char* key, std::string* value)
{
    const std::string wantSec = Lower(Trim(section ? section : ""));
    const std::string wantKey = Lower(Trim(key ? key : ""));
    std::string curSec;
    size_t pos = 0;
    while (pos <= text.size())
    {
        size_t nl = text.find('\n', pos);
        std::string line = text.substr(pos, (nl == std::string::npos) ? std::string::npos : nl - pos);
        pos = (nl == std::string::npos) ? text.size() + 1 : nl + 1;

        std::string t = Trim(line);
        if (t.empty() || t[0] == ';' || t[0] == '#') continue;

        if (t.front() == '[' && t.back() == ']')
        {
            curSec = Lower(Trim(t.substr(1, t.size() - 2)));
            continue;
        }
        size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = Lower(Trim(t.substr(0, eq)));
        if (curSec != wantSec || k != wantKey) continue;
        std::string v = Trim(t.substr(eq + 1));
        // 行尾注释：值后面跟 " ;" / "\t;" 才当注释，避免把路径里的分号也切掉
        for (size_t i = 0; i < v.size(); ++i)
            if (v[i] == ';' && (i == 0 || v[i - 1] == ' ' || v[i - 1] == '\t'))
            { v = Trim(v.substr(0, i)); break; }
        if (v.size() >= 2 && ((v.front() == '"' && v.back() == '"') || (v.front() == '\'' && v.back() == '\'')))
            v = v.substr(1, v.size() - 2);
        *value = v;
        return true;
    }
    return false;
}

} // namespace

namespace IniConfig {

std::string ResolvePath(const char* fileName, bool* found)
{
    const std::string exePath = ExeDirPath(fileName);
    if (FileExists(exePath)) { if (found) *found = true;  return exePath; }
    const std::string cwdPath(fileName);
    if (FileExists(cwdPath)) { if (found) *found = true;  return cwdPath; }
    if (found) *found = false;
    return exePath;      // 不存在时以 exe 同目录为准（新建也用这个路径）
}

bool ReadInt(const char* fileName, const char* section, const char* key, int* out)
{
    std::string v;
    if (!ReadString(fileName, section, key, &v)) return false;
    if (v.empty()) return false;
    // 允许 "1" / "0" / "on" / "off" / "true" / "false"
    const std::string low = Lower(v);
    if (low == "on"  || low == "true"  || low == "yes") { if (out) *out = 1; return true; }
    if (low == "off" || low == "false" || low == "no")  { if (out) *out = 0; return true; }
    char* end = nullptr;
    const long n = strtol(v.c_str(), &end, 10);
    if (end == v.c_str()) return false;
    if (out) *out = (int)n;
    return true;
}

bool ReadString(const char* fileName, const char* section, const char* key, std::string* out)
{
    bool found = false;
    const std::string path = ResolvePath(fileName, &found);
    if (!found) return false;
    std::string text;
    if (!ReadAll(path, &text)) return false;
    std::string v;
    if (!Lookup(text, section, key, &v)) return false;
    if (out) *out = v;
    return true;
}

bool WriteIfMissing(const char* fileName, const std::string& content, std::string* outPath)
{
    bool found = false;
    const std::string path = ResolvePath(fileName, &found);
    if (outPath) *outPath = path;
    if (found) return true;
    std::ofstream o(path, std::ios::binary);
    if (!o) return false;
    o << content;
    o.close();
    return o.good() || FileExists(path);
}

bool SetInt(const char* fileName, const char* section, const char* key, int value)
{
    const std::string path = ResolvePath(fileName);
    std::string text;
    ReadAll(path, &text);          // 文件不存在/读不出来就当空文件

    // 按 '\n' 切行，行尾的 '\r' 原样保留 → 写回时换行风格（LF/CRLF）不变
    std::vector<std::string> lines;
    {
        size_t pos = 0;
        while (pos < text.size())
        {
            size_t nl = text.find('\n', pos);
            if (nl == std::string::npos) { lines.push_back(text.substr(pos)); break; }
            lines.push_back(text.substr(pos, nl - pos));
            pos = nl + 1;
        }
        if (!text.empty() && text.back() == '\n') lines.push_back(std::string());  // 末尾空行
    }

    const std::string wantSec = Lower(Trim(section ? section : ""));
    const std::string wantKey = Lower(Trim(key ? key : ""));
    const std::string newLine = std::string(key ? key : "") + " = " + std::to_string(value);

    auto isHeader = [](const std::string& t) {
        return t.size() >= 2 && t.front() == '[' && t.back() == ']';
    };

    size_t secIdx = lines.size();
    for (size_t i = 0; i < lines.size(); ++i)
    {
        const std::string t = Trim(lines[i]);
        if (t.empty() || t[0] == ';' || t[0] == '#') continue;
        if (isHeader(t) && Lower(Trim(t.substr(1, t.size() - 2))) == wantSec)
        {
            secIdx = i;
            break;
        }
    }

    if (secIdx == lines.size())
    {
        // 整个节都没有：追加 [节] + 键
        if (!lines.empty() && !Trim(lines.back()).empty()) lines.push_back(std::string());
        lines.push_back("[" + std::string(section ? section : "") + "]");
        lines.push_back(newLine);
    }
    else
    {
        // 在节区间内找这个键
        size_t endIdx = lines.size();
        size_t keyIdx = lines.size();
        for (size_t i = secIdx + 1; i < lines.size(); ++i)
        {
            const std::string t = Trim(lines[i]);
            if (!t.empty() && !(t[0] == ';' || t[0] == '#') && isHeader(t)) { endIdx = i; break; }
            if (keyIdx != lines.size()) continue;
            if (t.empty() || t[0] == ';' || t[0] == '#') continue;
            const size_t eq = t.find('=');
            if (eq == std::string::npos) continue;
            if (Lower(Trim(t.substr(0, eq))) == wantKey) keyIdx = i;
        }
        if (keyIdx != lines.size())
        {
            lines[keyIdx] = newLine;                    // 原地改值
        }
        else
        {
            lines.insert(lines.begin() + (long long)(secIdx + 1), newLine);   // 插在节标题下一行
        }
    }

    // 拼回去；原文件末尾有空行就保持，没有就补一个换行
    std::string out;
    for (size_t i = 0; i < lines.size(); ++i)
    {
        if (i) out += "\n";
        out += lines[i];
    }
    if (out.empty() || out.back() != '\n') out += "\n";

    std::ofstream o(path, std::ios::binary);
    if (!o) return false;
    o << out;
    o.close();
    return FileExists(path);
}

} // namespace IniConfig
