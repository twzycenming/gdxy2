// ===========================================================================
//  path_alias.cpp -- 见 path_alias.h 的规则说明
// ===========================================================================
#include "path_alias.h"

#include <cstdio>

namespace plat {
namespace {

// 解一个 UTF-8 码点。成功：cp 有效、i 前移；失败：返回 false，i 不动。
bool DecodeOne(const std::string& s, size_t& i, unsigned& cp)
{
    const unsigned char c0 = (unsigned char)s[i];
    if (c0 < 0x80) { cp = c0; ++i; return true; }

    size_t  n;
    unsigned v;
    if      ((c0 & 0xE0u) == 0xC0u) { n = 1; v = c0 & 0x1Fu; }
    else if ((c0 & 0xF0u) == 0xE0u) { n = 2; v = c0 & 0x0Fu; }
    else if ((c0 & 0xF8u) == 0xF0u) { n = 3; v = c0 & 0x07u; }
    else return false;

    if (i + n >= s.size()) return false;          // 续字节不够
    for (size_t k = 1; k <= n; ++k) {
        const unsigned char ck = (unsigned char)s[i + k];
        if ((ck & 0xC0u) != 0x80u) return false;  // 不是续字节
        v = (v << 6) | (ck & 0x3Fu);
    }
    // 挡掉超长编码、代理区、越界值
    if (n == 1 && v < 0x80u)     return false;
    if (n == 2 && v < 0x800u)    return false;
    if (n == 3 && v < 0x10000u)  return false;
    if (v > 0x10FFFFu)           return false;
    if (v >= 0xD800u && v <= 0xDFFFu) return false;

    cp = v;
    i += n + 1;
    return true;
}

int HexVal(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

void AppendUtf8(std::string& out, unsigned cp)
{
    if (cp < 0x80) {
        out.push_back((char)cp);
    } else if (cp < 0x800) {
        out.push_back((char)(0xC0 | (cp >> 6)));
        out.push_back((char)(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back((char)(0xE0 | (cp >> 12)));
        out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back((char)(0x80 | (cp & 0x3F)));
    } else {
        out.push_back((char)(0xF0 | (cp >> 18)));
        out.push_back((char)(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back((char)(0x80 | (cp & 0x3F)));
    }
}

} // namespace

bool HasNonAscii(const std::string& s)
{
    for (size_t i = 0; i < s.size(); ++i)
        if ((unsigned char)s[i] >= 0x80) return true;
    return false;
}

std::string AliasAscii(const std::string& in)
{
    if (!HasNonAscii(in)) return in;

    std::string out;
    out.reserve(in.size() * 3);
    char buf[16];

    size_t i = 0;
    while (i < in.size()) {
        const unsigned char c = (unsigned char)in[i];
        if (c < 0x80) { out.push_back((char)c); ++i; continue; }

        const size_t start = i;
        unsigned cp = 0;
        if (DecodeOne(in, i, cp)) {
            if (cp <= 0xFFFFu) std::snprintf(buf, sizeof buf, "_u%04X", cp);
            else               std::snprintf(buf, sizeof buf, "_U%06X", cp);
            out += buf;
        } else {
            i = start;                                   // 非法字节：逐字节转义
            std::snprintf(buf, sizeof buf, "_x%02X", c);
            out += buf;
            ++i;
        }
    }
    return out;
}

std::string UnaliasAscii(const std::string& in)
{
    std::string out;
    out.reserve(in.size());

    size_t i = 0;
    while (i < in.size()) {
        if (in[i] == '_' && i + 1 < in.size()) {
            const char tag = in[i + 1];
            const size_t digits = (tag == 'u') ? 4 : (tag == 'U') ? 6 : (tag == 'x') ? 2 : 0;
            if (digits && i + 2 + digits <= in.size()) {
                unsigned v = 0;
                bool ok = true;
                for (size_t k = 0; k < digits; ++k) {
                    const int h = HexVal(in[i + 2 + k]);
                    if (h < 0) { ok = false; break; }
                    v = (v << 4) | (unsigned)h;
                }
                if (ok) {
                    if (tag == 'x') out.push_back((char)(unsigned char)v);
                    else            AppendUtf8(out, v);
                    i += 2 + digits;
                    continue;
                }
            }
        }
        out.push_back(in[i]);
        ++i;
    }
    return out;
}

} // namespace plat