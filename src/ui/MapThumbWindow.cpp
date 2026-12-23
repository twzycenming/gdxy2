#include "MapThumbWindow.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>

#include "core/utils.hpp"
#include "stb_image.h"
#include "ui/MobileSafeArea.hpp"
#include "ui/TextRender.h"
#include "ui/UiDraw.h"

namespace
{
bool ReadLoose(const char* rel, std::vector<uint8_t>& out)
{
    std::ifstream in(ResDataPathGbk(rel).c_str(), std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return !out.empty();
}

// 和 Image.cpp 同一套：stb 解出来是 RGBA 字节序 → SDL_PIXELFORMAT_ABGR8888
SDL_Texture* LoadPngTexture(SDL_Renderer* r, const char* rel, const char* tag)
{
    std::vector<uint8_t> bytes;
    if (!ReadLoose(rel, bytes))
    {
        Log("[MAPTHUMB] 素材缺失: %s（%s）\n", rel, tag);
        return nullptr;
    }
    int w = 0, h = 0, ch = 0;
    unsigned char* px = stbi_load_from_memory(bytes.data(), (int)bytes.size(), &w, &h, &ch, 4);
    if (!px)
    {
        Log("[MAPTHUMB] PNG 解码失败: %s（%s）%s\n", rel, tag, stbi_failure_reason());
        return nullptr;
    }
    SDL_Texture* tex = SDL_CreateTexture(r, SDL_PIXELFORMAT_ABGR8888,
                                         SDL_TEXTUREACCESS_STATIC, w, h);
    if (tex)
    {
        SDL_UpdateTexture(tex, nullptr, px, w * 4);
        SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
#if SDL_VERSION_ATLEAST(2, 0, 12)
        SDL_SetTextureScaleMode(tex, SDL_ScaleModeLinear);
#endif
    }
    else
    {
        Log("[MAPTHUMB] 建纹理失败: %s（%s）%s\n", rel, tag, SDL_GetError());
    }
    stbi_image_free(px);
    return tex;
}

// 纯代码生成 111x111 圆形蒙版（替代原 A.png）：
//   圆内透明（alpha=0，不改变下面的缩略图）、圆外不透明黑（alpha=255，把圆外压黑，
//   离屏纹理用 ADD 叠回底框时加 0 等于透明），边缘 1px 用距离做线性抗锯齿。
SDL_Texture* MakeCircleMaskTexture(SDL_Renderer* r, int w, int h)
{
    std::vector<uint8_t> px((size_t)w * h * 4, 0);
    const float cx = w * 0.5f, cy = h * 0.5f;
    const float R  = std::min(w, h) * 0.5f;   // 内切圆，透明区域铺满 111x111
    for (int y = 0; y < h; ++y)
    {
        for (int x = 0; x < w; ++x)
        {
            const float dx = (x + 0.5f) - cx;
            const float dy = (y + 0.5f) - cy;
            const float d  = std::sqrt(dx * dx + dy * dy);
            float a = d - (R - 0.5f);            // 圆外覆盖度：圆内 0，圆外 1，边界 1px 过渡
            a = std::max(0.0f, std::min(1.0f, a));
            uint8_t* p = &px[((size_t)y * w + x) * 4];
            p[0] = p[1] = p[2] = 0;              // RGB 黑
            p[3] = (uint8_t)(a * 255.0f + 0.5f); // alpha
        }
    }
    SDL_Texture* tex = SDL_CreateTexture(r, SDL_PIXELFORMAT_ABGR8888,
                                         SDL_TEXTUREACCESS_STATIC, w, h);
    if (tex)
    {
        SDL_UpdateTexture(tex, nullptr, px.data(), w * 4);
        SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    }
    else
    {
        Log("[MAPTHUMB] 建圆形蒙版纹理失败: %s\n", SDL_GetError());
    }
    return tex;
}
} // namespace

MapThumbWindow::MapThumbWindow() = default;

MapThumbWindow::~MapThumbWindow()
{
    if (frameTex_) SDL_DestroyTexture(frameTex_);
    if (maskTex_)  SDL_DestroyTexture(maskTex_);
    if (discTex_)  SDL_DestroyTexture(discTex_);
    frameTex_ = maskTex_ = discTex_ = nullptr;
}

bool MapThumbWindow::Init(SDL_Renderer* renderer)
{
    this->renderer = renderer;
    if (!renderer) return false;

    frameTex_ = LoadPngTexture(renderer, "smap/map.png", "圆形地图框");
    maskTex_  = MakeCircleMaskTexture(renderer, kDiscW, kDiscH);   // 纯代码圆形蒙版（不再依赖 A.png）

    // 主角点（和「当前地图」小地图同一个素材）
    {
        std::vector<uint8_t> bytes;
        if (ReadLoose("gires/scene/point.tca", bytes))
            heroPoint_.LoadFromMemory(renderer, bytes.data(), bytes.size());
        else
            Log("[MAPTHUMB] 主角点素材缺失: gires/scene/point.tca\n");
    }

    discTex_ = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
                                 SDL_TEXTUREACCESS_TARGET, kDiscW, kDiscH);
    if (discTex_)
        SDL_SetTextureBlendMode(discTex_, SDL_BLENDMODE_ADD);   // lua：渲染精灵:置混合(2)
    else
        Log("[MAPTHUMB] 建 %dx%d 离屏纹理失败: %s\n", kDiscW, kDiscH, SDL_GetError());

    Log("[MAPTHUMB] 初始化 地图框=%d 蒙版=%d 离屏=%d\n",
        frameTex_ ? 1 : 0, maskTex_ ? 1 : 0, discTex_ ? 1 : 0);
    return frameTex_ != nullptr;
}

void MapThumbWindow::SetScreenSize(int w, int h)
{
    screenW_ = w;
    screenH_ = h;
}

void MapThumbWindow::CenterOn(int w, int h)
{
    screenW_ = w;
    screenH_ = h;
    Layout();
}

void MapThumbWindow::Layout()
{
    // 贴在左上信息栏（139x53）正下方，并跟随移动端安全区左偏移
    windowX = ui::SafeLeft();
    windowY = 53;
    if (screenW_ > 0 && windowX + kFrameW > screenW_)
        windowX = std::max(0, screenW_ - kFrameW);
    if (screenH_ > 0 && windowY + kFrameH > screenH_)
        windowY = std::max(0, screenH_ - kFrameH);
}

void MapThumbWindow::LoadMap(int mapId)
{
    mapId_ = mapId;
    discValid_ = false;
    discDirty_ = false;
    thumbW_ = thumbH_ = 0;
    hasHero_ = false;
    heroRatioX_ = heroRatioY_ = 0.5f;
    mapImage_.Destroy();

    char rel[128];
    snprintf(rel, sizeof(rel), "smap/patch_2011/%d.tcp", mapId % 10000);
    std::vector<uint8_t> bytes;
    if (!ReadLoose(rel, bytes) ||
        !mapImage_.LoadFromMemory(renderer, bytes.data(), bytes.size()))
    {
        Log("[MAPTHUMB] 缩略图缺失 图%d（%s）\n", mapId, rel);
    }
    else if (const WasFrame* f = mapImage_.GetFrame(0))
    {
        thumbW_ = f->width;
        thumbH_ = f->height;
#if SDL_VERSION_ATLEAST(2, 0, 12)
        // 取景窗按亚像素平移，线性采样让滚动平滑（1:1 时仍是像素对齐）
        SDL_SetTextureScaleMode(f->tex, SDL_ScaleModeLinear);
#endif
    }
    BuildDisc();
}

// 主角位置（世界像素 / 地图像素尺寸）→ 缩略图上的比例位置。
// 只有缩略图坐标真的挪了（>=1/4 缩略图像素）才标脏重画，避免每帧无谓重建离屏纹理。
void MapThumbWindow::UpdateHero(float worldX, float worldY, int mapPixelW, int mapPixelH)
{
    if (!IsOpen() || mapPixelW <= 0 || mapPixelH <= 0 || thumbW_ <= 0 || thumbH_ <= 0)
        return;

    const float nx = worldX / (float)mapPixelW;
    const float ny = worldY / (float)mapPixelH;
    if (!hasHero_ ||
        std::fabs(nx - heroRatioX_) * thumbW_ >= 0.25f ||
        std::fabs(ny - heroRatioY_) * thumbH_ >= 0.25f)
    {
        heroRatioX_ = nx;
        heroRatioY_ = ny;
        hasHero_ = true;
        discDirty_ = true;
    }
}

// 把当前地图缩略图按圆形裁好放进 111x111 离屏纹理（对齐 GGE 示例「其它_圆形地图框」）：
//   渲染开始(渲染区) → 画 小地图 → 画 精灵A（圆内透明/圆外黑）→ 渲染结束
//   之后在 Render 里以 ADD 混合叠到 map.png 的圆窗 (19,37) 上：黑色 +0 不改变底框。
void MapThumbWindow::BuildDisc()
{
    discValid_ = false;
    if (!renderer || !discTex_) return;

    // 真机/安卓可能在固定画布里渲染：切目标前记住原目标，画完必须还回去
    SDL_Texture* prevTarget = SDL_GetRenderTarget(renderer);
    if (SDL_SetRenderTarget(renderer, discTex_) != 0)
    {
        Log("[MAPTHUMB] 设离屏渲染目标失败: %s\n", SDL_GetError());
        SDL_SetRenderTarget(renderer, prevTarget);
        return;
    }

    Uint8 or_ = 0, og = 0, ob = 0, oa = 255;
    SDL_GetRenderDrawColor(renderer, &or_, &og, &ob, &oa);
    SDL_BlendMode oldDrawBlend = SDL_BLENDMODE_NONE;
    SDL_GetRenderDrawBlendMode(renderer, &oldDrawBlend);

    SDL_Rect full{ 0, 0, kDiscW, kDiscH };
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);

    const WasFrame* f = mapImage_.GetFrame(0);
    if (f && f->tex && f->width > 0 && f->height > 0)
    {
        // 取景窗：主角始终在圆心，按缩略图像素 1:1 取 111x111 的一块（同 lua 区域 111x111）；
        //   主角移动 → 取景窗跟着平移；走到地图边上时不夹取，图外保持黑色 → ADD 后透出底框圆窗
        const float centerX = hasHero_ ? heroRatioX_ * (float)f->width  : f->width  * 0.5f;
        const float centerY = hasHero_ ? heroRatioY_ * (float)f->height : f->height * 0.5f;
        const float viewX = centerX - kDiscW * 0.5f;
        const float viewY = centerY - kDiscH * 0.5f;

        // 源图与取景窗的交集：源矩形取整（SDL_RenderCopyF 的 srcrect 是整数），
        //   目标矩形用小数偏移（viewX 的小数部分）实现亚像素平移，1:1 不缩放
        const int sx0 = (int)std::floor(std::max(0.0f, viewX));
        const int sy0 = (int)std::floor(std::max(0.0f, viewY));
        const int sx1 = (int)std::ceil(std::min((float)f->width,  viewX + kDiscW));
        const int sy1 = (int)std::ceil(std::min((float)f->height, viewY + kDiscH));
        if (sx1 > sx0 && sy1 > sy0)
        {
            SDL_Rect  src{ sx0, sy0, sx1 - sx0, sy1 - sy0 };
            SDL_FRect dst{ (float)sx0 - viewX, (float)sy0 - viewY,
                           (float)(sx1 - sx0), (float)(sy1 - sy0) };
            SDL_BlendMode oldMode = SDL_BLENDMODE_NONE;
            SDL_GetTextureBlendMode(f->tex, &oldMode);
            SDL_SetTextureBlendMode(f->tex, SDL_BLENDMODE_NONE);   // 关掉混合：真机 RGB24 alpha=0 也能写进离屏纹理
            SDL_RenderCopyF(renderer, f->tex, &src, &dst);
            SDL_SetTextureBlendMode(f->tex, oldMode);
        }
    }
    else
    {
        SDL_SetRenderDrawColor(renderer, 40, 50, 40, 255);
        SDL_RenderFillRect(renderer, &full);
    }

    // 把 alpha 顶成 255（ADD 下填 (0,0,0,255)：RGB 加 0 不变，alpha 加 255）。
    //   否则 GLES2 下 RGB24 缩略图写进目标后 alpha=0，最后的 ADD 叠加会整片加不上去（同 MapUtil::CreateMapSnapshot）
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_ADD);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderFillRect(renderer, &full);

    // 主角点：取景窗以主角居中，所以画在圆心（素材和「当前地图」小地图同一个）
    if (hasHero_ && heroPoint_.GetFrame(0))
    {
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
        heroPoint_.SetAnchor(Was::Anchor::FrameCenter);   // lua 主角精灵:置中心(5,5)
        heroPoint_.Render(renderer, kDiscW / 2, kDiscH / 2);
    }

    // 圆形蒙版（纯代码生成）：圆外不透明黑、圆内透明 → 把圆外压黑（ADD 时加 0 看不见）
    if (maskTex_)
    {
        SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
        SDL_RenderCopy(renderer, maskTex_, nullptr, &full);
    }

    SDL_SetRenderTarget(renderer, prevTarget);
    SDL_SetRenderDrawColor(renderer, or_, og, ob, oa);
    SDL_SetRenderDrawBlendMode(renderer, oldDrawBlend);
    discValid_ = true;
    discDirty_ = false;
}

void MapThumbWindow::Toggle(int mapId, const std::string& mapName, int screenW, int screenH)
{
    if (!renderer) return;
    screenW_ = screenW;
    screenH_ = screenH;
    if (IsOpen()) { Close(); Log("[MAPTHUMB] 关闭 缩略图\n"); return; }

    mapName_ = mapName;
    LoadMap(mapId);
    Layout();
    Open();
    Activate();
    Log("[MAPTHUMB] 打开 缩略图 图%d %s 窗口=%dx%d @ %d,%d\n",
        mapId, mapName.c_str(), kFrameW, kFrameH, windowX, windowY);
}

void MapThumbWindow::SetMap(int mapId, const std::string& mapName)
{
    if (!IsOpen()) return;
    mapName_ = mapName;
    LoadMap(mapId);
}

void MapThumbWindow::Render()
{
    if (!isOpen || !renderer) return;

    // 主角移动过 → 先重画离屏圆窗（跟人滚动）
    if (discDirty_) BuildDisc();

    if (frameTex_)
    {
        SDL_Rect dst{ windowX, windowY, kFrameW, kFrameH };
        SDL_RenderCopy(renderer, frameTex_, nullptr, &dst);
    }
    else
    {
        UiDraw::Fill(renderer, windowX, windowY, kFrameW, kFrameH, 32, 28, 22, 240);
        UiDraw::Frame(renderer, windowX, windowY, kFrameW, kFrameH, 170, 140, 80, 255);
    }

    // 圆窗里的缩略图：纹理混合模式是 ADD，叠在底框圆窗上（黑=透明）
    if (discTex_ && discValid_)
    {
        SDL_Rect dst{ windowX + kDiscX, windowY + kDiscY, kDiscW, kDiscH };
        SDL_RenderCopy(renderer, discTex_, nullptr, &dst);
    }

    // 顶上的横条是框的标题牌：写当前地图名
    if (!mapName_.empty())
    {
        TextStyle st;
        st.size   = 13;
        st.bold   = true;
        st.color  = SDL_Color{ 235, 220, 170, 255 };
        st.align  = TextAlign::Center;
        st.shadow = true;
        SDL_Rect box{ windowX + 8, windowY + 2, kFrameW - 16, 23 };
        TextRender::Get().DrawIn(mapName_, box, st);
    }
}

bool MapThumbWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kFrameW &&
           my >= windowY && my < windowY + kFrameH;
}