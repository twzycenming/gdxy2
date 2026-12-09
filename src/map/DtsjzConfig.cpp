#include "DtsjzConfig.h"

#include <stdio.h>
#include <cstdlib>
#include <cstring>
#include <cctype>

// 格子 -> 世界像素 的换算，必须和 main.cpp 里 heroWorldX/Y 的格子口径一致
// （左上角坐标显示 = heroWorldX / 20, heroWorldY / 20）
const int DTSJZ_TILE_W = 20;
const int DTSJZ_TILE_H = 20;

namespace {

std::string Trim(const std::string& s)
{
    size_t b = 0, e = s.size();
    while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r' || s[b] == '\n')) ++b;
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n')) --e;
    return s.substr(b, e - b);
}

// 从 "dtsjz.名称=\"化生寺\"" 里取出引号中的内容
std::string FirstQuoted(const std::string& text, size_t from)
{
    size_t q1 = text.find('"', from);
    if (q1 == std::string::npos) return std::string();
    size_t q2 = text.find('"', q1 + 1);
    if (q2 == std::string::npos) return std::string();
    return text.substr(q1 + 1, q2 - q1 - 1);
}

} // namespace

std::string DtsjzMapId(const std::string& mapFile)
{
    std::string id = mapFile;
    size_t slash = id.find_last_of("\\/");
    if (slash != std::string::npos) id = id.substr(slash + 1);
    size_t dot = id.find_last_of('.');
    if (dot != std::string::npos) id = id.substr(0, dot);
    return id;
}

bool DtsjzConfig::Load(const std::string& path)
{
    name.clear();
    music.clear();
    circles.clear();

    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;

    std::string text;
    char buf[4096];
    size_t n = 0;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) text.append(buf, n);
    fclose(f);

    // 删掉行注释，避免注释里的示例条目被当成配置
    {
        std::string clean;
        size_t p = 0;
        while (p < text.size()) {
            size_t e = text.find('\n', p);
            if (e == std::string::npos) e = text.size();
            std::string line = text.substr(p, e - p);
            size_t sl = line.find("--");        // Lua 行注释
            size_t sh = line.find("//");        // 也兼容 C++ 注释
            size_t cut = std::string::npos;
            if (sl != std::string::npos) cut = sl;
            if (sh != std::string::npos && (cut == std::string::npos || sh < cut)) cut = sh;
            if (cut != std::string::npos) line = line.substr(0, cut);
            clean += line;
            clean += '\n';
            p = e + 1;
        }
        text.swap(clean);
    }

    // 名称 / 音乐：按 "dtsjz." 之后的第一个引号串取
    {
        size_t p = 0;
        while ((p = text.find("dtsjz.", p)) != std::string::npos) {
            size_t lineEnd = text.find('\n', p);
            if (lineEnd == std::string::npos) lineEnd = text.size();
            std::string line = text.substr(p, lineEnd - p);
            if (line.find("=\"") != std::string::npos || line.find("= \"") != std::string::npos) {
                // 名称行有引号、音乐行也有引号；用出现顺序区分：先名称后音乐
                if (name.empty())      name  = FirstQuoted(line, 0);
                else if (music.empty()) music = FirstQuoted(line, 0);
            }
            p = lineEnd;
        }
    }

    // 传送圈：凡是 "]= {" 形式（"[n]= {" / "[n]= {")都当成一条配置
    size_t p = 0;
    while (true) {
        size_t rb = text.find(']', p);
        if (rb == std::string::npos) break;
        size_t lb = rb + 1;
        while (lb < text.size() && (text[lb] == ' ' || text[lb] == '\t' || text[lb] == '=')) ++lb;
        if (lb >= text.size() || text[lb] != '{') { p = rb + 1; continue; }

        size_t re = text.find('}', lb);
        if (re == std::string::npos) break;
        std::string body = text.substr(lb + 1, re - lb - 1);

        size_t pos = 0;
        std::vector<std::string> parts;
        while (pos <= body.size()) {
            size_t comma = body.find(',', pos);
            if (comma == std::string::npos) comma = body.size();
            parts.push_back(Trim(body.substr(pos, comma - pos)));
            pos = comma + 1;
            if (comma == body.size()) break;
        }

        DtsjzCircle c;
        c.tileX = 0; c.tileY = 0;
        c.targetMap = 0;
        c.targetX = -1; c.targetY = -1;
        c.show = true;
        c.param = 0;

        std::vector<int> nums;
        for (const auto& raw : parts) {
            if (raw.empty()) continue;
            size_t eq = raw.find('=');
            if (eq == std::string::npos) {
                nums.push_back(atoi(raw.c_str()));     // 位置参数：x, y, 目标地图, 目标x, 目标y
                continue;
            }
            std::string val = Trim(raw.substr(eq + 1));
            if (val == "true")       c.show = true;      // 显示=true
            else if (val == "false") c.show = false;     // 显示=false
            else if (!val.empty() && (isdigit((unsigned char)val[0]) || val[0] == '-'))
                c.param = atoi(val.c_str());             // 参数=0
        }
        if (nums.size() > 0) c.tileX     = nums[0];
        if (nums.size() > 1) c.tileY     = nums[1];
        if (nums.size() > 2) c.targetMap = nums[2];
        if (nums.size() > 3) c.targetX   = nums[3];
        if (nums.size() > 4) c.targetY   = nums[4];

        circles.push_back(c);
        p = re + 1;
    }
    return true;
}
