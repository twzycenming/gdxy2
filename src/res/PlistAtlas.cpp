// ============================================================================
//  PlistAtlas.cpp -- 详见 include/res/PlistAtlas.h 头注释
// ============================================================================
#include "res/PlistAtlas.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace Atlas
{
namespace
{
bool AllDigits(const std::string& s)
{
    if (s.empty()) return false;
    for (size_t i = 0; i < s.size(); ++i)
        if (s[i] < '0' || s[i] > '9') return false;
    return true;
}

// 从一段 <dict>...</dict> 里取某个 key 的 <string> 值
bool FindString(const std::string& block, const char* key, std::string& out)
{
    const std::string k = std::string("<key>") + key + "</key>";
    size_t p = block.find(k);
    if (p == std::string::npos) return false;
    p = block.find("<string>", p);
    if (p == std::string::npos) return false;
    const size_t e = block.find("</string>", p);
    if (e == std::string::npos) return false;
    out.assign(block, p + 8, e - (p + 8));
    return true;
}

bool FindBool(const std::string& block, const char* key, bool& out)
{
    const std::string k = std::string("<key>") + key + "</key>";
    size_t p = block.find(k);
    if (p == std::string::npos) return false;
    p += k.size();
    const size_t t = block.find("<true", p);
    const size_t f = block.find("<false", p);
    if (t != std::string::npos && (f == std::string::npos || t < f)) { out = true; return true; }
    if (f != std::string::npos) { out = false; return true; }
    return false;
}
}   // namespace

bool Parse(const std::string& xml, std::vector<Frame>& frames)
{
    frames.clear();
    size_t p = xml.find("<key>frames</key>");
    if (p == std::string::npos) return false;
    p = xml.find("<dict>", p);
    if (p == std::string::npos) return false;
    p += 6;

    while (true)
    {
        const size_t k = xml.find("<key>", p);
        if (k == std::string::npos) break;
        const size_t ke = xml.find("</key>", k);
        if (ke == std::string::npos) break;

        const std::string key = xml.substr(k + 5, ke - (k + 5));
        p = ke + 6;

        if (!AllDigits(key))
        {
            // frames 之外的键（metadata / format / size ...）直接跳过
            continue;
        }

        const size_t d = xml.find("<dict>", p);
        if (d == std::string::npos) break;
        const size_t de = xml.find("</dict>", d);
        if (de == std::string::npos) break;

        const std::string block = xml.substr(d, de - d);
        p = de + 7;

        Frame fr;
        fr.index = atoi(key.c_str());

        std::string v;
        int x = 0, y = 0, w = 0, h = 0;

        if (!FindString(block, "frame", v)) continue;
        if (sscanf(v.c_str(), "{{%d,%d},{%d,%d}}", &x, &y, &w, &h) != 4) continue;

        fr.dispW = w;
        fr.dispH = h;
        fr.srcW = w;
        fr.srcH = h;

        if (FindString(block, "sourceSize", v))
        {
            int sw = 0, sh = 0;
            if (sscanf(v.c_str(), "{%d,%d}", &sw, &sh) == 2)
            {
                fr.srcW = sw;
                fr.srcH = sh;
            }
        }

        fr.offX = 0;
        fr.offY = 0;
        if (FindString(block, "offset", v))
        {
            int ox = 0, oy = 0;
            if (sscanf(v.c_str(), "{%d,%d}", &ox, &oy) == 2)
            {
                fr.offX = ox;
                fr.offY = oy;
            }
        }

        bool rot = false;
        if (FindBool(block, "rotated", rot)) fr.rotated = rot;

        // rotated 帧：图集里占的位置是 h×w（宽高互换），绘制尺寸仍是 w×h
        if (fr.rotated)
        {
            fr.src.x = x;
            fr.src.y = y;
            fr.src.w = h;
            fr.src.h = w;
        }
        else
        {
            fr.src.x = x;
            fr.src.y = y;
            fr.src.w = w;
            fr.src.h = h;
        }

        if (fr.dispW <= 0 || fr.dispH <= 0) continue;
        frames.push_back(fr);
    }

    std::sort(frames.begin(), frames.end(),
              [](const Frame& a, const Frame& b) { return a.index < b.index; });
    return !frames.empty();
}
}   // namespace Atlas
