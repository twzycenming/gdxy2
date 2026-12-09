#include "Was.h"
#include <unordered_map>
#include <string>
#include <memory>
#include <cstdlib>
#include <cstdio>

// ---- 共享纹理缓存：同内容（同 .tcp + 同调色）只建一份纹理 ----
//   lua 侧 __res:getani() 本来就是按资源缓存，同一外形/同一特效在场上几十份实例
//   也只是一份纹理；这里按「内容哈希 + 染色」缓存，效果对齐，内存对齐。
namespace
{
    struct TexCacheEntry { std::weak_ptr<Was::TextureSet> set; };

    std::unordered_map<std::string, std::weak_ptr<Was::TextureSet>>& TexCache()
    {
        static std::unordered_map<std::string, std::weak_ptr<Was::TextureSet>> cache;
        return cache;
    }

    // FNV-1a 64：对整份 tcp 字节 + 染色参数算 key
    std::string MakeTexKey(const uint8_t* data, size_t size,
                           const std::vector<uint8_t>* ppText, uint32_t dye)
    {
        uint64_t h = 1469598103934665603ull;
        for (size_t i = 0; i < size; ++i) {
            h ^= (uint64_t)data[i];
            h *= 1099511628211ull;
        }
        uint64_t hp = 0;
        if (ppText && !ppText->empty()) {
            for (size_t i = 0; i < ppText->size(); ++i) {
                hp ^= (uint64_t)(*ppText)[i];
                hp *= 1099511628211ull;
            }
        }
        char key[96];
        snprintf(key, sizeof(key), "%016llx-%016llx-%08x-%zu",
                 (unsigned long long)h, (unsigned long long)hp, dye, size);
        return std::string(key);
    }
}

Was::TextureSet::~TextureSet()
{
    for (SDL_Texture* t : texs)
        if (t) SDL_DestroyTexture(t);
}

#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <vector>
#include <algorithm>
#include <stdio.h>
#include <unordered_map>
#include <string>
#include <cstdlib>
#include <cmath>
#include <string.h>

#include "gdxy2.hpp"
#include "utils.hpp"
#include "GraphTransform.h"
#include "PpPalette.h"

// ============================================================================
//  Was —— 参照 cptmain.cpp 重写的三段式实现（这是整篇重写，不是打补丁）
//
//    ① DecodeSprite      等价 cptmain.cpp:160-331 的 DecodeWas
//        · 头字段（group/frame/maxW/maxH/keyX/keyY）
//        · 两种 tcp 布局（A/B）逐帧打分，选合法帧最多的那套
//        · 每帧 read_was 解码成 RGBA，坏帧留尺寸/key 的空占位（不错位）
//        · 内容包围盒（贴地锚点用）在补帧底之前量
//        · FillRowsToBottom：内容底边以下空行复制上一行，补到帧底
//    ② BuildTextures     等价 cptmain.cpp:387-409 的 BuildTextures
//        · 每帧一张 RGBA32 STATIC 纹理，key 原样不改写
//    ③ Tick + DrawFrame  等价 cptmain.cpp:630-648 的追帧循环、:661-667 的绘制
//        · acc += dt; while (acc >= 帧间隔) { acc -= 帧间隔; 前进一帧 }
//        · 单一绘制路径：dst = (x - 锚点X, y - 锚点Y)，整数像素，不做任何搬移
//
//  锚点只有一处差异来源（Anchor 枚举）：FrameKey 是 cptmain/lua 的口径，
//  ContentBottom 是"画面内容底边钉在地面线"（零上下跳）。两者只影响 dst 位置，
//  像素数据完全相同。
// ============================================================================

static std::vector<uint8_t>
ReadAllBytes(const char* filename)
{
    std::ifstream fs(filename, std::ios::binary);
    if(!fs) return {};
    fs.seekg(0, std::ios::end);
    size_t size = (size_t)fs.tellg();
    fs.seekg(0, std::ios::beg);
    std::vector<uint8_t> buf(size);
    fs.read((char*)buf.data(), size);
    return buf;
}

namespace {

// —— 解码结果：一帧的原始 RGBA + 帧头 ——
struct SpriteFrameData
{
    int x = 0;          // 帧头 key_x
    int y = 0;          // 帧头 key_y
    int w = 0;
    int h = 0;
    int cTop = 0;       // 内容包围盒（补帧底之前量）
    int cBottom = 0;
    int cLeft = 0;
    int cRight = 0;
    int cBase = 0;      // 实心最宽带的下沿（环/脚的地面接触行）
    int cBaseX = 0;     // 实心带内的 alpha 加权水平中心
    std::vector<uint8_t> rgba;   // w*h*4
    std::vector<int>     rowAlpha;
    bool ok = false;             // 解码成功的帧才有像素
};

// —— 解码结果：整个素材的元信息 ——
struct SpriteInfo
{
    int group = 0;
    int perDir = 0;
    int total = 0;
    int maxW = 0;
    int maxH = 0;
    int keyX = 0;
    int keyY = 0;
    uint32_t palOff = 0;
    uint32_t listOff = 0;
    int layout = 0;             // 0=A（调色板在前） 1=B（帧表在前）
};

// 与 Lua 的"法术处理"一致：内容底边以下的空行逐行复制上一行，一直补到帧底
// （cptmain.cpp:105 的同一个函数）
void FillRowsToBottom(std::vector<uint8_t>& rgba, int w, int h)
{
    if (w <= 0 || h <= 0) return;
    size_t pitch = (size_t)w * 4;
    if (rgba.size() < (size_t)h * pitch) return;

    int last = -1;
    for (int y = h - 1; y >= 0; --y)
    {
        const uint8_t* row = rgba.data() + (size_t)y * pitch;
        for (int x = 0; x < w; ++x)
        {
            if (row[(size_t)x * 4 + 3] > 8) { last = y; break; }
        }
        if (last >= 0) break;
    }
    if (last < 0 || last >= h - 1) return;

    const size_t from = (size_t)last * pitch;
    for (int y = last + 1; y < h; ++y)
        memcpy(rgba.data() + (size_t)y * pitch, rgba.data() + from, pitch);
}

void MeasureContent(const std::vector<uint8_t>& rgba, int w, int h, SpriteFrameData& f)
{    f.cBottom = 0;
    f.cTop    = h - 1;
    f.cLeft   = w - 1;
    f.cRight  = 0;
    const size_t pitch = (size_t)w * 4;
    for (int y = 0; y < h; ++y)
    {
        const uint8_t* row = rgba.data() + (size_t)y * pitch;
        for (int x = 0; x < w; ++x)
        {
            if (row[(size_t)x * 4 + 3] > 8)
            {
                if (y > f.cBottom) f.cBottom = y;
                if (y < f.cTop)    f.cTop    = y;
                if (x < f.cLeft)   f.cLeft   = x;
                if (x > f.cRight)  f.cRight  = x;
            }
        }
    }
}

// 实心主体基准行：下半部 alpha>=96 像素数最多的那一行往下，宽度仍 >= 峰值一半的最低行。
// 对贴地特效（地面光圈/传送圈）来说这就是环的地面接触线；
// 用 alpha>8 的 contentBottom 会被一点点微弱拖尾带跑，环本身照旧上下动。
int MeasureBaseRow(const std::vector<uint8_t>& rgba, int w, int h, int fallback)
{
    if (w <= 0 || h <= 0 || rgba.size() < (size_t)w * h * 4) return fallback;

    const size_t pitch = (size_t)w * 4;
    std::vector<int> prof((size_t)h, 0);
    int peak = 0;
    for (int y = h / 2; y < h; ++y)
    {
        const uint8_t* row = rgba.data() + (size_t)y * pitch;
        int c = 0;
        for (int x = 0; x < w; ++x) if (row[(size_t)x * 4 + 3] >= 96) ++c;
        prof[(size_t)y] = c;
        if (c > peak) peak = c;
    }
    if (peak <= 0) return fallback;

    int base = fallback;
    for (int y = h / 2; y < h; ++y)
    {
        if (prof[(size_t)y] >= peak / 2) base = y;
    }
    return (base > 0) ? base : fallback;
}

// 实心带内的水平重心（环的中心 x）：钉住它，环就不会左右蹭
int MeasureBaseX(const std::vector<uint8_t>& rgba, int w, int h, int baseRow, int fallback)
{
    if (w <= 0 || h <= 0 || baseRow <= 0) return fallback;

    const size_t pitch = (size_t)w * 4;
    std::vector<int> prof((size_t)h, 0);
    int peak = 0;
    for (int y = h / 2; y < h; ++y)
    {
        const uint8_t* row = rgba.data() + (size_t)y * pitch;
        int c = 0;
        for (int x = 0; x < w; ++x) if (row[(size_t)x * 4 + 3] >= 96) ++c;
        prof[(size_t)y] = c;
        if (c > peak) peak = c;
    }
    if (peak <= 0) return fallback;

    int top = h - 1;
    for (int y = h / 2; y <= baseRow; ++y)
        if (prof[(size_t)y] >= peak / 2) { top = y; break; }

    double sx = 0.0, sw = 0.0;
    for (int y = top; y <= baseRow; ++y)
    {
        const uint8_t* row = rgba.data() + (size_t)y * pitch;
        for (int x = 0; x < w; ++x)
        {
            const int a = row[(size_t)x * 4 + 3];
            if (a >= 96) { sx += (double)x * a; sw += a; }
        }
    }
    if (sw <= 0.0) return fallback;
    return (int)lround(sx / sw);
}

// ① 解码：等价 cptmain.cpp 的 DecodeWas
bool DecodeSprite(const uint8_t* buf, size_t size,
                  const std::vector<uint8_t>* ppText, uint32_t dye,
                  SpriteInfo& info, std::vector<SpriteFrameData>& out)
{
    if (!buf || size < sizeof(WAS_HEADER)) return false;

    const WAS_HEADER* header = (const WAS_HEADER*)buf;
    info.group   = header->Group;
    info.perDir  = header->Frame;
    info.maxW    = header->Width;
    info.maxH    = header->Height;
    info.keyX    = header->Key_X;
    info.keyY    = header->Key_Y;
    info.total   = info.group * info.perDir;
    if (info.total <= 0) return false;

    const uint32_t hlen = (uint32_t)header->HLen + 4u;

    // 两种 tcp 布局（老客户端两套都有）
    //   A 调色板在前：header | palette 512 | 帧偏移表 | 帧数据
    //   B 帧表在前：  header | 帧偏移表 | palette 512 | 帧数据
    // 判据照 cptmain.cpp:198-249：两套各数"帧头尺寸合理 + 帧区间不越界 + 行偏移表放得下"
    // 的合法帧，多者胜。
    struct TcpLayout { uint32_t palOff; uint32_t listOff; };
    TcpLayout layouts[2] = {
        { hlen, hlen + 512u },
        { hlen + 4u * (uint32_t)info.total, hlen }
    };

    int bestLayout = -1, bestScore = -1;
    for (int li = 0; li < 2; ++li)
    {
        const TcpLayout& L = layouts[li];
        if ((size_t)L.listOff + (size_t)info.total * 4u > size) continue;
        if ((size_t)L.palOff + 512u > size) continue;

        int score = 0;
        for (int i = 0; i < info.total; ++i)
        {
            uint32_t off = 0;
            memcpy(&off, buf + L.listOff + (size_t)i * 4, 4);
            const size_t fo = (size_t)off + hlen;
            if (fo + sizeof(GDXY2::FrameHeader) > size) continue;

            uint32_t w = 0, h = 0;
            memcpy(&w, buf + fo + 8, 4);
            memcpy(&h, buf + fo + 12, 4);
            if (w == 0 || h == 0 || w > 4096 || h > 4096) continue;

            size_t nx = size;
            if (i + 1 < info.total) {
                uint32_t no = 0;
                memcpy(&no, buf + L.listOff + (size_t)(i + 1) * 4, 4);
                nx = (size_t)no + hlen;
            }
            if (nx <= fo || nx > size) continue;
            if (fo + 16 + (size_t)h * 4 > nx) continue;
            ++score;
        }
        if (score > bestScore) { bestScore = score; bestLayout = li; }
    }
    if (bestLayout < 0 || bestScore <= 0) return false;

    info.layout  = bestLayout;
    info.palOff  = layouts[bestLayout].palOff;
    info.listOff = layouts[bestLayout].listOff;

    // 调色板（lua 动作:置调色 的染色在解码前套上去）
    if ((size_t)info.palOff + 512u > size) return false;
    std::vector<uint8_t> pal565(512);
    memcpy(pal565.data(), buf + info.palOff, 512);

    GDXY2 gd;
    auto pal888 = gd.format_pal(pal565);
    if (ppText && !ppText->empty() && dye)
        PpPalette::Apply(pal888, *ppText, dye);

    out.reserve((size_t)info.total);
    const uint32_t* frameList = (const uint32_t*)(buf + info.listOff);

    for (int i = 0; i < info.total; ++i)
    {
        SpriteFrameData f;

        const size_t fo = (size_t)frameList[i] + hlen;
        size_t nx = size;
        if (i + 1 < info.total) nx = (size_t)frameList[i + 1] + hlen;

        const bool rangeOk = (nx > fo) && (nx <= size) &&
                             (fo + sizeof(GDXY2::FrameHeader) <= size);

        if (rangeOk)
        {
            GDXY2::FrameHeader fh;
            memcpy(&fh, buf + fo, sizeof(fh));
            f.w = (int)fh.width;
            f.h = (int)fh.height;
            f.x = fh.key_x;
            f.y = fh.key_y;

            std::vector<uint8_t> frameBytes(nx - fo);
            memcpy(frameBytes.data(), buf + fo, frameBytes.size());
            f.rgba = gd.read_was(frameBytes, pal888);
        }

        const bool pxOk = rangeOk && !f.rgba.empty() &&
                          (int)f.rgba.size() == f.w * f.h * 4;

        if (!pxOk)
        {
            // 坏帧不丢索引（cptmain.cpp:290-307）：留尺寸/Key 的空占位，
            // 否则后面整体前移一位 → 序列错位，看着就是跳帧
            f.rgba.clear();
            f.rowAlpha.clear();
            f.ok = false;
            out.push_back(std::move(f));
            continue;
        }

        f.ok = true;
        MeasureContent(f.rgba, f.w, f.h, f);       // 补帧底之前量内容底边
        f.cBase = MeasureBaseRow(f.rgba, f.w, f.h, f.cBottom);
        f.cBaseX = MeasureBaseX(f.rgba, f.w, f.h, f.cBase, f.w / 2);
        FillRowsToBottom(f.rgba, f.w, f.h);        // 法术处理：空行补到帧底

        f.rowAlpha.assign((size_t)f.h, 0);         // 行剖面（ConfirmDialog 调试用）
        const size_t pitch = (size_t)f.w * 4;
        for (int y = 0; y < f.h; ++y)
        {
            const uint8_t* row = f.rgba.data() + (size_t)y * pitch;
            int cnt = 0;
            for (int x = 0; x < f.w; ++x) if (row[(size_t)x * 4 + 3] > 16) ++cnt;
            f.rowAlpha[(size_t)y] = cnt;
        }

        out.push_back(std::move(f));
    }

    return !out.empty();
}

// ② 建纹理：等价 cptmain.cpp 的 BuildTextures（一帧一张 STATIC 纹理）
//    reuse 非空时优先复用已有纹理（同内容只建一份），尺寸不匹配的帧才新建。
static bool BuildTextures(SDL_Renderer* renderer,
                          std::vector<SpriteFrameData>& data,
                          std::vector<WasFrame>& frames,
                          const std::vector<SDL_Texture*>* reuse,
                          size_t* reusedCount = nullptr)
{
    if (!renderer) return false;
    frames.clear();
    frames.reserve(data.size());
    if (reusedCount) *reusedCount = 0;

    for (size_t idx = 0; idx < data.size(); ++idx)
    {
        auto& d = data[idx];
        WasFrame frame;
        frame.width  = d.w;
        frame.height = d.h;
        frame.keyX   = d.x;
        frame.keyY   = d.y;
        frame.contentTop    = d.cTop;
        frame.contentBottom = d.cBottom;
        frame.contentLeft   = d.cLeft;
        frame.contentRight  = d.cRight;
        frame.baseRow       = d.cBase;
        frame.baseX         = (d.cBaseX > 0) ? d.cBaseX : d.w / 2;

        if (d.ok && !d.rgba.empty() && d.w > 0 && d.h > 0)
        {
            SDL_Texture* tex = nullptr;
            if (reuse && idx < reuse->size() && (*reuse)[idx]) {
                int tw = 0, th = 0;
                if (SDL_QueryTexture((*reuse)[idx], NULL, NULL, &tw, &th) == 0 &&
                    tw == d.w && th == d.h) {
                    tex = (*reuse)[idx];          // 同内容的已有纹理：直接挂上
                    if (reusedCount) ++(*reusedCount);
                }
            }
            if (!tex) {
                tex = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32,
                                        SDL_TEXTUREACCESS_STATIC, d.w, d.h);
                if (tex)
                {
                    SDL_UpdateTexture(tex, NULL, d.rgba.data(), d.w * 4);
                    SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
                }
            }
            frame.tex = tex;
            frame.rowAlpha.swap(d.rowAlpha);
            // 悬停命中用：逐像素 alpha>16 的位图（lua 检查透明 的同一口径）
            const size_t pxCount = (size_t)d.w * (size_t)d.h;
            frame.alphaBits.assign((pxCount + 7) / 8, 0);
            const size_t pitch = (size_t)d.w * 4;
            for (int y = 0; y < d.h; ++y)
            {
                const uint8_t* row = d.rgba.data() + (size_t)y * pitch;
                for (int x = 0; x < d.w; ++x)
                {
                    if (row[(size_t)x * 4 + 3] > 16)
                    {
                        const size_t bit = (size_t)y * (size_t)d.w + (size_t)x;
                        frame.alphaBits[bit >> 3] |= (uint8_t)(1u << (bit & 7));
                    }
                }
            }
        }

        frames.push_back(std::move(frame));
        // 纹理建好后像素内存就可以还给系统（cptmain 留着，这里省内存，观感等价）
        d.rgba.clear();
        d.rgba.shrink_to_fit();
    }
    return !frames.empty();
}

} // namespace

Was::Was()
{
    mRenderer = nullptr;
    mDirectionCount = 1;
    mFrameCount = 1;
    mDirection = 0;
    mStartFrame = 0;
    mEndFrame = 0;
    mCurrentFrame = 0;
    // tcp 默认帧间隔：资源/tcp.lua 的 帧率 = 0.125（8 帧/秒）。
    // 特效（法术/传送圈）由调用方 SetFrameTime(50) 覆盖成 cptmain 的 20 帧/秒。
    mFrameTime = 125;
    mPlaying = true;
    mLoop = true;
    mFinished = false;
    mLastTick = SDL_GetTicks();
    mAnchor = Anchor::FrameKey;
    mAnchorOffX = 0;
    mAnchorOffY = 0;
    mDebugBox = false;
    mIgnoreTransform = false;
}

Was::~Was()
{
    Destroy();
}

void Was::Destroy()
{
    // 纹理统一由 mTexSet 持有（可能在多个 Was 之间共享），这里只放掉引用
    mFrames.clear();
    mTexSet.reset();
}

bool Was::Load(SDL_Renderer* renderer, const char* filename)
{
    auto was = ReadAllBytes(filename);
    if (was.empty()) return false;
    return LoadFromMemory(renderer, was.data(), was.size());
}

bool Was::LoadFromMemory(SDL_Renderer* renderer, const uint8_t* data, size_t size,
                         const std::vector<uint8_t>* ppText, uint32_t dye)
{
    Destroy();
    mRenderer = renderer;

    // ① 解码
    SpriteInfo info;
    std::vector<SpriteFrameData> dataList;
    if (!DecodeSprite(data, size, ppText, dye, info, dataList))
        return false;

    // ② 找同内容已建好的纹理（lua __res:getani 的资源缓存口径）
    const std::string key = MakeTexKey(data, size, ppText, dye);
    std::shared_ptr<TextureSet> set;
    {
        auto it = TexCache().find(key);
        if (it != TexCache().end()) set = it->second.lock();
    }
    std::vector<SDL_Texture*>* reuse = (set && !set->texs.empty()) ? &set->texs : nullptr;

    size_t reusedCount = 0;
    if (!BuildTextures(renderer, dataList, mFrames, reuse, &reusedCount))
        return false;

    size_t texCount = 0;
    for (const auto& f : mFrames) if (f.tex) ++texCount;

    if (set && texCount > 0 && reusedCount == texCount) {
        mTexSet = set;                      // 全帧命中：共享那份纹理
    } else {
        // 新建/部分新建：把这套纹理收成一份共享集合（若已被别人抢先缓存则改用别人的）
        std::shared_ptr<TextureSet> fresh = std::make_shared<TextureSet>();
        for (auto& f : mFrames) fresh->texs.push_back(f.tex);
        auto it = TexCache().find(key);
        if (it != TexCache().end()) {
            if (auto other = it->second.lock()) {
                if (other->texs.size() == mFrames.size() && reusedCount == 0) {
                    // 几乎同时被别人建好了：改用别人的，自己的丢掉（极少数情况）
                    mTexSet = other;
                    fresh.reset();
                }
            }
        }
        if (!mTexSet) {
            mTexSet = fresh;
            TexCache()[key] = fresh;
        }
    }
    if (getenv("GDXY2_RESMEM")) {
        static long long sharedSaved = 0;
        if (reusedCount) {
            long long saved = 0;
            for (size_t i = 0; i < mFrames.size(); ++i)
                if (mFrames[i].tex) saved += (long long)mFrames[i].width * mFrames[i].height * 4;
            sharedSaved += saved;
            Log("[RESSHARE] %s 复用纹理 %d/%d 帧 省 %.2fMB 累计省 %.1fMB\n",
                key.c_str(), (int)reusedCount, (int)mFrames.size(),
                (double)saved / 1048576.0, (double)sharedSaved / 1048576.0);
        }
    }

    mDirectionCount = info.group;
    mFrameCount     = info.perDir;

    // tcp 表头（Lua 动画.资源 = 这张表：width/height/x/y 都是表头值，不是帧值）
    mHeadW    = info.maxW;
    mHeadH    = info.maxH;
    mHeadKeyX = info.keyX;
    mHeadKeyY = info.keyY;

    // 单方向特效：记下"内容底边相对 key"的最大偏移（Anchor::ContentBottom 的微调用）
    mContentBottomRef = 0;
    if (mDirectionCount == 1)
    {
        for (const auto& f : mFrames)
        {
            const int rel = f.contentBottom - f.keyY;
            if (rel > mContentBottomRef) mContentBottomRef = rel;
        }
    }

    mAnchor = Anchor::FrameKey;   // 默认口径；贴地由调用方 SetAnchor(ContentBottom)

    mDirection = 0;
    SetDirection(0);
    mPlaying  = true;
    mLoop     = true;
    mFinished = false;
    mLastTick = SDL_GetTicks();
    mLastPerf = SDL_GetPerformanceCounter();
    mAccum    = 0.0f;
    UpdateFrameRange();
    return true;
}

void Was::UpdateFrameRange()
{
    if(mFrames.empty())
    {
        mStartFrame = 0;
        mEndFrame = 0;
        mCurrentFrame = 0;
        mFinished = false;
        return;
    }
    mStartFrame = mDirection * mFrameCount;
    if(mStartFrame >= (int)mFrames.size()) mStartFrame = (int)mFrames.size() - 1;

    mEndFrame = mStartFrame + mFrameCount - 1;
    if(mEndFrame >= (int)mFrames.size()) mEndFrame = (int)mFrames.size() - 1;

    mCurrentFrame = mStartFrame;
    mFinished = false;
}

// 方向组不足时的就近映射
//   ★ 4 组：对齐 lua 对象\基类\动画.lua:_角度算方向(g=4, nil, i)
//        lua 是 1 基：i∈{1,5}→1 {2,6}→2 {3,7}→3 {4,8}→4，换成 0 基八方向就是 **dir % 4**。
//        （坐骑/部分怪只有 4 组：下=4→0、左=5→1、上=6→2、右=7→3；
//          以前这里统一折成 0，就是"人物走路方向对、一停下就固定朝同一个方向"的病根。
//          4 组口径的 4 向取值 {4,1,2,3} 走 dir%4 恰好等于 0/1/2/3，不会变。）
//   2 组：朝左系折到 1，其余折到 0（保持原行为）
static int NearestDirection(int dir, int count)
{
    if (count == 2)
    {
        if (dir == 2 || dir == 3 || dir == 5) return 1;
        return 0;
    }
    if (count == 4) return dir % 4;
    return 0;
}

void Was::SetDirection(int dir)
{
    if(dir < 0) dir = 0;
    if(dir >= mDirectionCount) dir = NearestDirection(dir, mDirectionCount);
    if (dir == mDirection) return;
    mDirection = dir;
    UpdateFrameRange();
}

// ========================================
//  ③ 播放：对齐 lua GGE动画:更新(dt)（ggelua\GGE\动画.lua:69-100）
//
//      lua 是：
//        self._dt_ = self._dt_ + dt
//        if self._dt_ >= self.帧率 then          -- 注意是 if，不是 while
//            self._dt_ = self._dt_ - self.帧率   -- 只扣一帧
//            前进一帧（_delta_ = ±1）
//        end
//
//      也就是说：每次引擎 tick 最多只前进 1 帧。卡一下（dt 变大）时，
//      lua 只会"慢半拍"，绝不会一次跨好几帧；多出来的时间留在 _dt_ 里，
//      后面按 1 帧/tick 慢慢补。
//
//      以前这里用 while 补欠账（cptmain 的口径）：dt=100ms、帧间隔 50ms 时
//      一次 tick 直接跨 2 帧 → 画面上就是"卡一下再跳一格"，战斗里特效/BUFF
//      一多、帧时间一抖，就会看到和 C0570C07 一样的跳帧。
//      设 GDXY2_FRAME_CATCHUP=1 可恢复旧的"补齐欠账"行为（对照用）。
// ========================================
bool Was::Tick(float dtMs)
{
    if (!mPlaying || mFrames.empty()) return false;

    if (dtMs < 0.0f)   dtMs = 0.0f;
    if (dtMs > 250.0f) dtMs = 250.0f;

    const float frameMs = (float)mFrameTime;
    if (frameMs <= 0.0f) return false;

    mAccum += dtMs;

    static const bool catchUp = [] {
        const char* p = getenv("GDXY2_FRAME_CATCHUP");
        return p && (p[0] == '1');
    }();

    bool changed = false;
    int advanced = 0;
    do
    {
        if (mAccum < frameMs) break;
        mAccum -= frameMs;

        if (mCurrentFrame >= mEndFrame)
        {
            if (mLoop)
            {
                mCurrentFrame = mStartFrame;
            }
            else
            {
                mCurrentFrame = mEndFrame;
                mPlaying  = false;
                mFinished = true;
                mAccum = 0.0f;
                break;
            }
        }
        else
        {
            ++mCurrentFrame;
        }
        changed = true;
        ++advanced;
    } while (catchUp && mAccum >= frameMs);

    // 一次 tick 跨了不止一帧 = 肉眼上的"跳一格"。GDXY2_FRAMESKIP=1 时打出来定位
    if (advanced > 1 && getenv("GDXY2_FRAMESKIP"))
        Log("[FRAMESKIP] %-24s 一次跨 %d 帧 (dt=%.1fms 间隔=%ums)\n",
            mTag.empty() ? "(未命名)" : mTag.c_str(), advanced, dtMs, (unsigned)mFrameTime);

    // GDXY2_ANIMTRACE=<标签子串>：只打这套动画的换帧间隔，验证实际节奏
    if (changed && !mTag.empty())
    {
        static const char* needle = getenv("GDXY2_ANIMTRACE");
        if (needle && mTag.find(needle) != std::string::npos)
        {
            static const uint64_t sFreq2 = SDL_GetPerformanceFrequency();
            const uint64_t nowUs = SDL_GetPerformanceCounter() * 1000000ull / sFreq2;
            if (mTraceLastUs)
                Log("[ANIMTRACE] %-24s 换帧间隔=%.1fms（设定 %ums）\n",
                    mTag.c_str(), (double)(nowUs - mTraceLastUs) / 1000.0, (unsigned)mFrameTime);
            mTraceLastUs = nowUs;
        }
    }

    return changed;
}

void Was::Update()
{
    // 高精度时钟：原来用 SDL_GetTicks()（1ms 粒度），20fps 特效在 60Hz 显示器上
    // 每帧要 3 个 tick（3×16.67ms=50.0ms）——ms 取整后 16/17 交替，累加常常
    // 卡在 49.x，于是变成"停 4 个 tick、再停 2 个 tick"的忽快忽慢（肉眼就是跳帧）。
    // 换成 PerformanceCounter（微秒级）后 3 个 tick 稳定 ≥50ms，节奏和 lua 的
    // float dt 一致。lua 的 更新(dt) 本来就是浮点秒。
    static const uint64_t sFreq = SDL_GetPerformanceFrequency();
    const uint64_t now = SDL_GetPerformanceCounter();
    if (mLastPerf == 0) mLastPerf = now;
    const float dtMs = (float)((double)(now - mLastPerf) * 1000.0 / (double)sFreq);
    mLastPerf = now;
    Tick(dtMs);
}

void Was::Update(float dt)
{
    Tick(dt * 1000.0f);
}

// ========================================
//  锚点解析：唯一决定"画在哪"的地方
// ========================================
void Was::ResolveAnchor(const WasFrame& f, int* ax, int* ay) const
{
    *ax = f.keyX;
    *ay = f.keyY;

    switch (mAnchor)
    {
    case Anchor::TopLeft:       *ax = 0;               *ay = 0;               break;
    case Anchor::FrameBottom:   *ax = 0;               *ay = f.height;        break;
    case Anchor::FrameBottomKey:*ax = f.keyX;           *ay = f.height;        break;
    case Anchor::FrameCenter:   *ax = f.width / 2;     *ay = f.height / 2;    break;
    case Anchor::ContentBottom: *ax = f.keyX;          *ay = f.contentBottom; break;
    case Anchor::ContentBase:   *ax = f.baseX;         *ay = f.baseRow;       break;
    default:                                                                            break;
    }
}

// 单一绘制路径（cptmain.cpp:661-667）
void Was::DrawFrame(SDL_Renderer* renderer, int x, int y, float scale, Uint8 alpha)
{
    if (mFrames.empty()) return;
    const WasFrame& frame = mFrames[mCurrentFrame];
    if (!frame.tex) return;              // 坏帧占位：保持帧索引不错位，本帧不画

    int ax, ay;
    ResolveAnchor(frame, &ax, &ay);

    if (alpha != 255) SDL_SetTextureAlphaMod(frame.tex, alpha);

    SDL_Rect dst;
    if (scale == 1.0f)
    {
        dst.x = x - ax + mAnchorOffX;
        dst.y = y - ay + mAnchorOffY;
        dst.w = frame.width;
        dst.h = frame.height;
    }
    else
    {
        // mAnchorOffX/Y 是逻辑空间（素材像素）里的补偿量，跟着缩放一起放大，
        // 否则全屏法术按窗口等比放大后，画布会整体偏掉 (offset 没缩放)。
        dst.x = x - (int)lround(ax * scale) + (int)lround(mAnchorOffX * scale);
        dst.y = y - (int)lround(ay * scale) + (int)lround(mAnchorOffY * scale);
        dst.w = (int)lround(frame.width  * scale);
        dst.h = (int)lround(frame.height * scale);
    }

    if (mIgnoreTransform)
    {
        // 不参与缩放：锚点照变换后的屏幕位置走，尺寸保持原始
        float tx, ty;
        GT::MapPoint((float)x, (float)y, tx, ty);
        dst.x += (int)lround(tx) - x;
        dst.y += (int)lround(ty) - y;
        if (getenv("GDXY2_EDRAW") && mTag.find("emote/15") != std::string::npos)
            Log("[EDRAW] %-18s t=%u f=%d anchor=(%d,%d) dst=(%d,%d,%d,%d) src=(%d,%d)\n",
                mTag.c_str(), (unsigned)SDL_GetTicks(), mCurrentFrame, ax, ay,
                dst.x, dst.y, dst.w, dst.h, x, y);
        SDL_RenderCopy(renderer, frame.tex, NULL, &dst);
    }
    else
    {
        GT::Draw(renderer, frame.tex, NULL, &dst);
    }

    if (mDebugBox) DrawDebugBox(renderer, &dst, &frame, x, y);
}

void Was::Render(SDL_Renderer* renderer, int x, int y)
{
    DrawFrame(renderer, x, y, 1.0f, 255);
}

void Was::RenderEx(SDL_Renderer* renderer, int x, int y, float scale, Uint8 alpha)
{
    DrawFrame(renderer, x, y, scale, alpha);
    if (alpha != 255 && !mFrames.empty())
    {
        const WasFrame& f = mFrames[mCurrentFrame];
        if (f.tex) SDL_SetTextureAlphaMod(f.tex, 255);   // 复位，别影响后续绘制
    }
}

// 悬停高亮：lua 对象:置高亮(true) 是对整段动画逐帧高亮（动画.lua:161 ->
// 每帧 v:置高亮），不是画框。这里对当前帧整只精灵再叠一次加色白光，
// 动画播放时每帧都跟着亮，视觉上就是整只精灵发光。
void Was::RenderHighlight(SDL_Renderer* renderer, int x, int y, Uint8 strength)
{
    if (!renderer || mFrames.empty()) return;
    const WasFrame& frame = mFrames[mCurrentFrame];
    if (!frame.tex) return;

    SDL_Rect dst;
    if (!GetDrawRectAt(x, y, 1.0f, &dst)) return;

    SDL_BlendMode oldBlend = SDL_BLENDMODE_BLEND;
    Uint8 oldA = 255;
    SDL_GetTextureBlendMode(frame.tex, &oldBlend);
    SDL_GetTextureAlphaMod(frame.tex, &oldA);

    SDL_SetTextureBlendMode(frame.tex, SDL_BLENDMODE_ADD);
    SDL_SetTextureAlphaMod(frame.tex, strength);
    SDL_SetTextureColorMod(frame.tex, 255, 255, 255);

    if (mIgnoreTransform)
        SDL_RenderCopy(renderer, frame.tex, NULL, &dst);   // 与 DrawFrame 同口径
    else
        GT::Draw(renderer, frame.tex, NULL, &dst);

    SDL_SetTextureBlendMode(frame.tex, oldBlend);
    SDL_SetTextureAlphaMod(frame.tex, oldA);
    SDL_SetTextureColorMod(frame.tex, 255, 255, 255);      // 纹理共享，必须复位
}

// 像素级命中：先按当前帧实际绘制矩形粗筛，再查 alphaBits（等价 lua 检查透明）
bool Was::HitTest(int anchorX, int anchorY, int mouseX, int mouseY, float scale) const
{
    if (mFrames.empty()) return false;
    const WasFrame& frame = mFrames[mCurrentFrame];
    if (!frame.tex) return false;

    SDL_Rect dst;
    if (!GetDrawRectAt(anchorX, anchorY, scale, &dst)) return false;
    if (dst.w <= 0 || dst.h <= 0) return false;
    if (mouseX < dst.x || mouseX >= dst.x + dst.w || mouseY < dst.y || mouseY >= dst.y + dst.h) return false;

    // 点位换算回帧内像素（缩放时按比例）
    int fx = (int)((float)(mouseX - dst.x) * (float)frame.width  / (float)dst.w);
    int fy = (int)((float)(mouseY - dst.y) * (float)frame.height / (float)dst.h);
    if (fx < 0) fx = 0;
    if (fx >= frame.width) fx = frame.width - 1;
    if (fy < 0) fy = 0;
    if (fy >= frame.height) fy = frame.height - 1;

    if (frame.alphaBits.empty())
    {
        // 老素材没有位图时退回内容包围盒，至少不会点空四周
        return fx >= frame.contentLeft && fx <= frame.contentRight &&
               fy >= frame.contentTop  && fy <= frame.contentBottom;
    }
    const size_t bit = (size_t)fy * (size_t)frame.width + (size_t)fx;
    return (frame.alphaBits[bit >> 3] & (uint8_t)(1u << (bit & 7))) != 0;
}

void Was::SetIgnoreTransform(bool on) { mIgnoreTransform = on; }
bool Was::IsIgnoreTransform() const   { return mIgnoreTransform; }

void Was::SetAnchor(Anchor a) { mAnchor = a; }
Was::Anchor Was::GetAnchor() const { return mAnchor; }

// ========================================
//  调试边框：蓝=帧矩形，绿=内容框，品红=锚点基准线，青=锚点十字
// ========================================
void Was::DrawDebugBox(SDL_Renderer* renderer, const SDL_Rect* dst, const WasFrame* frame, int ax, int ay)
{
    SDL_SetRenderDrawColor(renderer, 80, 160, 255, 255);
    SDL_RenderDrawRect(renderer, dst);

    float sx = frame->width  > 0 ? (float)dst->w / (float)frame->width  : 1.0f;
    float sy = frame->height > 0 ? (float)dst->h / (float)frame->height : 1.0f;
    SDL_Rect content;
    content.x = dst->x + (int)(frame->contentLeft * sx);
    content.y = dst->y + (int)(frame->contentTop * sy);
    content.w = (int)((frame->contentRight - frame->contentLeft + 1) * sx);
    content.h = (int)((frame->contentBottom - frame->contentTop + 1) * sy);
    SDL_SetRenderDrawColor(renderer, 0, 255, 0, 255);
    SDL_RenderDrawRect(renderer, &content);

    SDL_SetRenderDrawColor(renderer, 255, 0, 255, 255);
    SDL_RenderDrawLine(renderer, dst->x - 24, ay, dst->x + dst->w + 24, ay);

    SDL_SetRenderDrawColor(renderer, 0, 255, 255, 255);
    SDL_RenderDrawLine(renderer, ax - 8, ay, ax + 8, ay);
    SDL_RenderDrawLine(renderer, ax, ay - 8, ax, ay + 8);
}

void Was::SetDebugBox(bool on) { mDebugBox = on; }
bool Was::IsDebugBox() const   { return mDebugBox; }

// 屏幕绘制矩形：与 DrawFrame 里的 dst 计算完全同一套（锚点解析 + 锚点微调 + 忽略变换的平移）。
// 给鼠标点选用 —— lua 引擎也是按「动画当前帧在屏幕上的矩形」判命中，
// 而不是以脚底为中心的一半上下，所以点头顶、点脚尖都能选中。
bool Was::GetDrawRectAt(int x, int y, float scale, SDL_Rect* out) const
{
    if (!out) return false;
    if (mFrames.empty()) return false;
    const WasFrame& frame = mFrames[mCurrentFrame];
    if (!frame.tex) return false;

    int ax, ay;
    ResolveAnchor(frame, &ax, &ay);

    if (scale == 1.0f)
    {
        out->x = x - ax + mAnchorOffX;
        out->y = y - ay + mAnchorOffY;
        out->w = frame.width;
        out->h = frame.height;
    }
    else
    {
        out->x = x - (int)lround(ax * scale) + (int)lround(mAnchorOffX * scale);
        out->y = y - (int)lround(ay * scale) + (int)lround(mAnchorOffY * scale);
        out->w = (int)lround(frame.width  * scale);
        out->h = (int)lround(frame.height * scale);
    }

    if (mIgnoreTransform)
    {
        float tx, ty;
        GT::MapPoint((float)x, (float)y, tx, ty);
        out->x += (int)lround(tx) - x;
        out->y += (int)lround(ty) - y;
    }
    return true;
}

void Was::SetAnchorOffset(int dx, int dy)
{
    mAnchorOffX = dx;
    mAnchorOffY = dy;
}

void Was::GetAnchorOffset(int* dx, int* dy) const
{
    if (dx) *dx = mAnchorOffX;
    if (dy) *dy = mAnchorOffY;
}

int Was::GetDirection() const       { return mDirection; }
int Was::GetDirectionCount() const  { return mDirectionCount; }
int Was::GetFrameCount() const      { return mFrameCount; }
int Was::GetCurrentFrame() const    { return mCurrentFrame; }

void Was::SetFrameTime(uint32_t ms)
{
    mFrameTime = ms;
    // GDXY2_FXRATE=1：把每套动画的帧间隔打出来，一眼看出谁和 lua 不同步
    if (getenv("GDXY2_FXRATE"))
        Log("[FXRATE] %-24s 帧=%d 方向=%d 间隔=%ums（%.2f 帧/秒）\n",
            mTag.empty() ? "(未命名)" : mTag.c_str(),
            (int)mFrames.size(), mDirectionCount, ms, 1000.0f / (float)ms);
}

int Was::GetTotalFrames() const { return (int)mFrames.size(); }

const WasFrame* Was::GetFrame(int index) const
{
    if(index < 0 || index >= (int)mFrames.size()) return nullptr;
    return &mFrames[index];
}

void Was::Play()
{
    mPlaying = true;
    // 播放起点把累加器和上次 tick 时间都归零：否则第一帧要等"创建到第一次更新"之间的
    // 空白时间（可能被 250ms 上限截断）再补一帧，看起来就是开头先跳一格。
    mAccum = 0.0f;
    mLastPerf = SDL_GetPerformanceCounter();
    mTraceLastUs = 0;
}
void Was::Pause() { mPlaying = false; }

void Was::Stop()
{
    mPlaying = false;
    mFinished = false;
    mCurrentFrame = mStartFrame;
}

bool Was::IsPlaying() const  { return mPlaying; }
bool Was::IsFinished() const { return mFinished; }

void Was::SetLoop(bool loop) { mLoop = loop; }

void Was::SetFrame(int frame)
{
    int realFrame = mStartFrame + frame;
    if(realFrame < mStartFrame) realFrame = mStartFrame;
    if(realFrame > mEndFrame)   realFrame = mEndFrame;
    mCurrentFrame = realFrame;
    mAccum = 0.0f;
    mFinished = false;
}

int Was::GetWidth() const
{
    if(mFrames.empty()) return 0;
    return mFrames[mCurrentFrame].width;
}

long long Was::TextureBytes() const
{
    long long bytes = 0;
    for (const auto& f : mFrames)
    {
        if (!f.tex) continue;   // 坏帧/没建出纹理的占位帧不算内存
        bytes += (long long)f.width * (long long)f.height * 4;   // RGBA32
    }
    return bytes;
}

int Was::GetHeight() const
{
    if(mFrames.empty()) return 0;
    return mFrames[mCurrentFrame].height;
}

int Was::GetDirectionFrame() const
{
    return mCurrentFrame - mStartFrame;
}

void Was::Restart()
{
    mCurrentFrame = mStartFrame;
    mFinished = false;
    mPlaying = true;
    mLastTick = SDL_GetTicks();
    mLastPerf = SDL_GetPerformanceCounter();
    mAccum    = 0.0f;
}

bool Was::ExportAllWSA(SDL_Renderer* renderer,const char* wasFile)
{
    Was was;
    if(!was.Load(renderer, wasFile))
    {
        return false;
    }
    namespace fs = std::filesystem;
    fs::path src(wasFile);
    std::string folder =src.stem().string();
    fs::path outDir =src.parent_path() / folder;
    fs::create_directories(outDir);
    std::ofstream json(outDir / "frames.json");
    json << "{\n";
    json << "  \"directionCount\": "
         << was.GetDirectionCount()
         << ",\n";
    json << "  \"frameCount\": "
         << was.GetFrameCount()
         << ",\n";
    json << "  \"totalFrames\": "
         << was.GetTotalFrames()
         << ",\n";
    json << "  \"frames\": [\n";
    int total =was.GetTotalFrames();
    for(int i = 0; i < total; i++)
    {
        const WasFrame* frame =was.GetFrame(i);
        if(!frame)
        {
            continue;
        }
        std::ostringstream ss;
        ss << "frame_"
           << std::setw(4)
           << std::setfill('0')
           << i
           << ".bmp";
        std::string bmpName =ss.str();
        fs::path bmpPath =outDir / bmpName;
        SDL_Surface* surface =SDL_CreateRGBSurfaceWithFormat(0,frame->width,frame->height,32,SDL_PIXELFORMAT_RGBA32);
        if(surface)
        {
            SDL_Texture* oldTarget =SDL_GetRenderTarget(renderer);
            SDL_Texture* target =SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA32,SDL_TEXTUREACCESS_TARGET,frame->width,frame->height);
            if(target)
            {
                SDL_SetRenderTarget(renderer,target);
                SDL_SetRenderDrawColor(renderer,0,0,0,0);
                SDL_RenderClear(renderer);
                SDL_RenderCopy(renderer,frame->tex,NULL,NULL);
                SDL_RenderReadPixels(renderer,NULL,SDL_PIXELFORMAT_RGBA32,surface->pixels,surface->pitch);
                SDL_SaveBMP(surface,bmpPath.string().c_str());
                SDL_DestroyTexture(target);
            }
            SDL_SetRenderTarget(renderer,oldTarget);
            SDL_FreeSurface(surface);
        }
        json << "    {\n";
        json << "      \"id\": "
             << i
             << ",\n";
        json << "      \"width\": "
             << frame->width
             << ",\n";
        json << "      \"height\": "
             << frame->height
             << ",\n";
        json << "      \"keyX\": "
             << frame->keyX
             << ",\n";
        json << "      \"keyY\": "
             << frame->keyY
             << ",\n";
        json << "      \"file\": \""
             << bmpName
             << "\"\n";
        json << "    ";
        if(i != total - 1)
            json << ",";
        json << "\n";
    }
    json << "  ]\n";
    json << "}\n";
    return true;
}
