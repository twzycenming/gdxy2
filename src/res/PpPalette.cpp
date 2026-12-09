#include "res/PpPalette.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "utils.hpp"
#include "WdfManager.hpp"

namespace
{
    struct PpScheme
    {
        // .pp 每方案 3 行、每行 3 个数，不是 3 个 RGB 颜色，而是 3x3 颜色矩阵。
        // gxy2.dll 的 SetPP(a,b,m00,m01,...m22) 把原 565 分量按列乘系数再 >>8。
        // 行 = 输入通道（R/G/B），列 = 输出通道（R/G/B）。
        int m[3][3] = {{0,0,0},{0,0,0},{0,0,0}};
    };

    struct PpSegment
    {
        int a = 0;
        int b = 0;
        std::vector<PpScheme> schemes;
    };

    struct PpFile
    {
        bool newFormat = false;
        std::vector<PpSegment> segments;
    };

    static bool ReadLooseFile(const std::string& path, std::vector<uint8_t>& out)
    {
        FILE* f = fopen(path.c_str(), "rb");
        if (!f) return false;
        fseek(f, 0, SEEK_END);
        long n = ftell(f);
        fseek(f, 0, SEEK_SET);
        if (n <= 0) { fclose(f); return false; }
        out.resize((size_t)n);
        size_t rd = fread(out.data(), 1, (size_t)n, f);
        fclose(f);
        return rd == (size_t)n;
    }

    static void SplitLines(const std::vector<uint8_t>& text, std::vector<std::vector<int>>& lines)
    {
        std::vector<int> cur;
        int value = 0;
        bool haveValue = false;
        for (size_t i = 0; i < text.size(); ++i)
        {
            unsigned char c = text[i];
            if (c == 0xEF && i + 2 < text.size() && text[i+1] == 0xBB && text[i+2] == 0xBF)
            {
                i += 2;
                continue;
            }
            if (c >= '0' && c <= '9')
            {
                value = value * 10 + (c - '0');
                haveValue = true;
            }
            else if (c == '-' && !haveValue)
            {
                // 目前 .pp 里没有负数；保留鲁棒性
                value = 0;
                haveValue = true;
            }
            else if (c == '\r' || c == '\n' || c == ' ' || c == '\t')
            {
                if (haveValue)
                {
                    cur.push_back(value);
                    value = 0;
                    haveValue = false;
                }
                if (c == '\r' || c == '\n')
                {
                    if (!cur.empty()) { lines.push_back(cur); cur.clear(); }
                }
            }
        }
        if (haveValue) cur.push_back(value);
        if (!cur.empty()) lines.push_back(cur);
    }

    static bool ParsePp(const std::vector<uint8_t>& text, PpFile& out)
    {
        out = PpFile();
        std::vector<std::vector<int>> lines;
        SplitLines(text, lines);
        if (lines.empty() || lines[0].size() < 2) return false;

        int num = lines[0][0];
        if (num <= 0) return false;
        out.newFormat = (num > 1000);
        int segCount = out.newFormat ? num - 1000 : num;
        if (segCount <= 0 || segCount > 16) return false;
        if ((int)lines[0].size() < segCount + 1) return false;

        size_t li = 1;
        for (int i = 0; i < segCount; ++i)
        {
            PpSegment seg;
            seg.a = lines[0][1 + i];
            seg.b = lines[0][2 + i];
            if (seg.a > seg.b) std::swap(seg.a, seg.b);
            if (li >= lines.size()) return false;

            int schemeCount = lines[li].empty() ? 0 : lines[li][0];
            ++li;
            if (schemeCount < 0 || schemeCount > 64) return false;

            for (int j = 0; j < schemeCount; ++j)
            {
                PpScheme s;
                for (int row = 0; row < 3; ++row)
                {
                    if (li >= lines.size() || lines[li].size() < 3) return false;
                    for (int k = 0; k < 3; ++k)
                        s.m[row][k] = lines[li][k];
                    ++li;
                }
                // 新格式每个方案多一行元数据：0 500 500 100 128
                if (out.newFormat)
                {
                    if (li < lines.size()) ++li;
                }
                seg.schemes.push_back(s);
            }
            out.segments.push_back(seg);
        }
        return !out.segments.empty();
    }

    static int Clamp(int v, int lo, int hi)
    {
        return v < lo ? lo : (v > hi ? hi : v);
    }

    // gxy2.dll SetPP 的真实语义（0x1800049f0）：
    //   读取原调色板的 RGB565 分量 R5/G6/B5；
    //   R' = (R5*m00 + G6*m10 + B5*m20) >> 8
    //   G' = (R5*m01 + G6*m11 + B5*m21) >> 8
    //   B' = (R5*m02 + G6*m12 + B5*m22) >> 8
    //   再分别 clamp 到 31/63/31。
    // 所以 .pp 的三行是「输入通道 R/G/B」，三列是「输出 R/G/B」，
    // 256=1.0 倍，512=2.0 倍，不是三段颜色渐变。
    static void ApplyScheme(std::vector<uint8_t>& pal, int a, int b, const PpScheme& s)
    {
        if (pal.size() < 256 * 4) return;
        a = std::max(0, std::min(255, a));
        b = std::max(0, std::min(255, b));
        if (a > b) std::swap(a, b);

        // gxy2.dll 的循环是 [a,b)：a 包含、b 不包含。
        for (int i = a; i < b; ++i)
        {
            size_t off = (size_t)i * 4;
            int r8 = pal[off + 0];
            int g8 = pal[off + 1];
            int b8 = pal[off + 2];

            // 原 tcp 调色板是 RGB565，先量化回 5/6/5，才能和 lua SetPP 的乘法一致。
            int r5 = (r8 * 31 + 127) / 255;
            int g6 = (g8 * 63 + 127) / 255;
            int b5 = (b8 * 31 + 127) / 255;

            int nr = (r5 * s.m[0][0] + g6 * s.m[1][0] + b5 * s.m[2][0]) >> 8;
            int ng = (r5 * s.m[0][1] + g6 * s.m[1][1] + b5 * s.m[2][1]) >> 8;
            int nb = (r5 * s.m[0][2] + g6 * s.m[1][2] + b5 * s.m[2][2]) >> 8;

            nr = Clamp(nr, 0, 31);
            ng = Clamp(ng, 0, 63);
            nb = Clamp(nb, 0, 31);

            // 5/6/5 再展开成 8bit（和 SDL 调色板一致）
            pal[off + 0] = (uint8_t)((nr << 3) | (nr >> 2));
            pal[off + 1] = (uint8_t)((ng << 2) | (ng >> 4));
            pal[off + 2] = (uint8_t)((nb << 3) | (nb >> 2));
            // alpha 保持 tcp 原值
        }
    }
}

namespace PpPalette
{
    bool LoadForShape(int shape, std::vector<uint8_t>& out)
    {
        out.clear();
        if (shape <= 0) return false;

        // 1) 解包目录优先：D:/GGELUA2/projects/dahua/xy2/data/shape/char/xxxx/00.pp
        char loose[512];
        snprintf(loose, sizeof(loose), "%s/shape/char/%04d/00.pp", ResDataRoot(), shape);
        if (ReadLooseFile(loose, out)) return true;

        // 2) WDF 内部路径（人物/召唤兽常见 shape\char\xxxx\00.pp）
        static const char* patterns[] = {
            "shape\\char\\%04d\\00.pp",
            "shape\\char\\%d\\00.pp",
            "char\\%04d\\00.pp",
            "shape\\%04d\\00.pp"
        };
        for (size_t i = 0; i < sizeof(patterns) / sizeof(patterns[0]); ++i)
        {
            char rel[256];
            snprintf(rel, sizeof(rel), patterns[i], shape);
            if (WdfManager::Instance().GetResourceByName(rel, out) && !out.empty())
                return true;
        }
        return false;
    }

    bool HasPalette(int shape)
    {
        std::vector<uint8_t> text;
        if (!LoadForShape(shape, text)) return false;
        PpFile pp;
        return ParsePp(text, pp);
    }

    int SchemeCount(int shape)
    {
        std::vector<uint8_t> text;
        if (!LoadForShape(shape, text)) return 0;
        PpFile pp;
        if (!ParsePp(text, pp) || pp.segments.empty()) return 0;
        return (int)pp.segments[0].schemes.size();
    }

    uint32_t RandomDye(int shape, bool guardFallback)
    {
        int n = SchemeCount(shape);
        if (n <= 0) return 0;
        int scheme = 1 + (std::rand() % n);
        // 服务端代码：方案 3 是守护专用色，变色丹/元气丹都回退到方案 1。
        if (guardFallback && scheme == 3) scheme = 1;
        return ((uint32_t)scheme << 24) | 0x00010101u;
    }

    bool Apply(std::vector<uint8_t>& paletteRGBA, const std::vector<uint8_t>& ppText, uint32_t p)
    {
        PpFile pp;
        if (!ParsePp(ppText, pp) || pp.segments.empty()) return false;

        bool any = false;
        for (int i = 0; i < 4 && i < (int)pp.segments.size(); ++i)
        {
            int scheme = (int)((p >> (24 - i * 8)) & 0xFFu);
            if (scheme <= 0) continue;
            const PpSegment& seg = pp.segments[i];
            if (scheme > (int)seg.schemes.size()) continue;
            ApplyScheme(paletteRGBA, seg.a, seg.b, seg.schemes[scheme - 1]);
            any = true;
        }
        return any;
    }
}
