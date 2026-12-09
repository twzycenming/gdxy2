// ============================================================================
//  DdsDecode.cpp -- 详见 include/res/DdsDecode.h 头注释
// ============================================================================
#include "res/DdsDecode.h"

#include <cmath>
#include <cstring>

namespace Dds
{
namespace
{
struct DdsHeader
{
    uint32_t size = 0;
    uint32_t flags = 0;
    uint32_t height = 0;
    uint32_t width = 0;
    uint32_t pitch = 0;
    uint32_t depth = 0;
    uint32_t mipCount = 0;
    uint32_t pfFlags = 0;
    uint32_t fourCC = 0;
    uint32_t bitCount = 0;
    uint32_t caps = 0;
};

inline uint32_t Le32(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
inline uint16_t Le16(const uint8_t* p) { return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8)); }

bool ParseHeader(const uint8_t* d, size_t n, DdsHeader& h)
{
    if (n < 128 || memcmp(d, "DDS ", 4) != 0) return false;
    h.size     = Le32(d + 4);
    h.flags    = Le32(d + 8);
    h.height   = Le32(d + 12);
    h.width    = Le32(d + 16);
    h.pitch    = Le32(d + 20);
    h.depth    = Le32(d + 24);
    h.mipCount = Le32(d + 28);
    // DDS_PIXELFORMAT 从 76 开始
    h.pfFlags  = Le32(d + 80);
    h.fourCC   = Le32(d + 84);
    h.bitCount = Le32(d + 88);
    h.caps     = Le32(d + 108);
    if (h.width == 0 || h.height == 0 || h.width > 8192 || h.height > 8192) return false;
    return true;
}

inline void Expand565(uint16_t c, uint8_t rgb[3])
{
    const int r = (c >> 11) & 0x1F;
    const int g = (c >> 5) & 0x3F;
    const int b = c & 0x1F;
    rgb[0] = (uint8_t)((r * 255 + 15) / 31);
    rgb[1] = (uint8_t)((g * 255 + 31) / 63);
    rgb[2] = (uint8_t)((b * 255 + 15) / 31);
}

// 解一个 4x4 颜色块（8 字节）：out 为 16 像素 RGBA
void DecodeColorBlock(const uint8_t* p, bool dxt1, uint8_t out[16][4])
{
    const uint16_t c0 = Le16(p);
    const uint16_t c1 = Le16(p + 2);
    const uint32_t bits = Le32(p + 4);

    uint8_t pal[4][3];
    Expand565(c0, pal[0]);
    Expand565(c1, pal[1]);

    bool transparent3 = false;
    if (c0 > c1)
    {
        for (int k = 0; k < 3; ++k)
            pal[2][k] = (uint8_t)((2 * pal[0][k] + pal[1][k]) / 3);
        for (int k = 0; k < 3; ++k)
            pal[3][k] = (uint8_t)((pal[0][k] + 2 * pal[1][k]) / 3);
    }
    else
    {
        for (int k = 0; k < 3; ++k)
            pal[2][k] = (uint8_t)((pal[0][k] + pal[1][k]) / 2);
        pal[3][0] = pal[3][1] = pal[3][2] = 0;
        transparent3 = dxt1;                 // DXT1 且 c0<=c1 → 索引 3 是透明像素
    }

    for (int j = 0; j < 16; ++j)
    {
        const uint32_t idx = (bits >> (2 * j)) & 0x3;
        out[j][0] = pal[idx][0];
        out[j][1] = pal[idx][1];
        out[j][2] = pal[idx][2];
        out[j][3] = (idx == 3 && transparent3) ? 0 : 255;
    }
}

// 解一个 4x4 alpha 块（8 字节）：alpha 写进 out[..][3]（只改 alpha）
void DecodeAlphaBlock(const uint8_t* p, uint8_t out[16][4])
{
    const uint8_t a0 = p[0], a1 = p[1];
    uint8_t pal[8];
    pal[0] = a0;
    pal[1] = a1;
    if (a0 > a1)
    {
        for (int k = 1; k <= 6; ++k)
            pal[1 + k] = (uint8_t)(((7 - k) * a0 + k * a1) / 7);
    }
    else
    {
        pal[2] = (uint8_t)((4 * a0 + a1) / 5);
        pal[3] = (uint8_t)((3 * a0 + 2 * a1) / 5);
        pal[4] = (uint8_t)((2 * a0 + 3 * a1) / 5);
        pal[5] = (uint8_t)((a0 + 4 * a1) / 5);
        pal[6] = 0;
        pal[7] = 255;
    }

    // 48 bit 索引，每像素 3 bit
    uint64_t bits = 0;
    for (int i = 0; i < 6; ++i) bits |= ((uint64_t)p[2 + i]) << (8 * i);
    for (int j = 0; j < 16; ++j)
        out[j][3] = pal[(bits >> (3 * j)) & 0x7];
}
}   // namespace

bool DecodeToRGBA(const uint8_t* data, size_t size, std::vector<uint8_t>& rgba, int& w, int& h)
{
    DdsHeader hd;
    if (!ParseHeader(data, size, hd)) return false;
    w = (int)hd.width;
    h = (int)hd.height;

    const uint8_t* pix = data + 128;
    const size_t avail = size - 128;

    const bool isDXT1 = (hd.pfFlags & 0x4) && hd.fourCC == 0x31545844;   // 'DXT1'
    const bool isDXT5 = (hd.pfFlags & 0x4) && hd.fourCC == 0x35545844;   // 'DXT5'
    if (!isDXT1 && !isDXT5) return false;

    const int bw = (w + 3) / 4;
    const int bh = (h + 3) / 4;
    const size_t blockBytes = isDXT1 ? 8 : 16;
    if (avail < (size_t)bw * bh * blockBytes) return false;

    rgba.assign((size_t)w * h * 4, 0);

    for (int by = 0; by < bh; ++by)
    {
        for (int bx = 0; bx < bw; ++bx)
        {
            const uint8_t* blk = pix + ((size_t)by * bw + bx) * blockBytes;

            uint8_t px[16][4];
            if (isDXT5)
            {
                DecodeColorBlock(blk + 8, false, px);
                DecodeAlphaBlock(blk, px);
            }
            else
            {
                DecodeColorBlock(blk, true, px);
            }

            for (int j = 0; j < 16; ++j)
            {
                const int x = bx * 4 + (j & 3);
                const int y = by * 4 + (j >> 2);
                if (x >= w || y >= h) continue;
                uint8_t* dst = &rgba[((size_t)y * w + x) * 4];
                dst[0] = px[j][0];
                dst[1] = px[j][1];
                dst[2] = px[j][2];
                dst[3] = px[j][3];
            }
        }
    }
    return true;
}

SDL_Texture* CreateTexture(SDL_Renderer* renderer, const std::vector<uint8_t>& rgba, int w, int h)
{
    if (!renderer || w <= 0 || h <= 0 || rgba.size() < (size_t)w * h * 4) return nullptr;

    SDL_Texture* tex = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32,
                                         SDL_TEXTUREACCESS_STATIC, w, h);
    if (!tex) return nullptr;
    if (SDL_UpdateTexture(tex, nullptr, rgba.data(), w * 4) != 0)
    {
        SDL_DestroyTexture(tex);
        return nullptr;
    }
    SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    // SDL2 没有内置纹理过滤开关，线性过滤在 GT::/渲染器默认下已够用
    return tex;
}

SDL_Texture* CreateTextureFromDds(SDL_Renderer* renderer, const uint8_t* data, size_t size,
                                  int* outW, int* outH)
{
    std::vector<uint8_t> rgba;
    int w = 0, h = 0;
    if (!DecodeToRGBA(data, size, rgba, w, h)) return nullptr;
    SDL_Texture* tex = CreateTexture(renderer, rgba, w, h);
    if (outW) *outW = w;
    if (outH) *outH = h;
    return tex;
}
}   // namespace Dds
