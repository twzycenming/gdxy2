// Image.cpp
#include "Image.h"
#include "stb_image.h"
#include "WdfManager.hpp"

static uint8_t ClampByte(int v) { return (uint8_t)std::max(0, std::min(255, v)); }

Image::Image() {}

Image::~Image() {
    if (tex_ && texOwner_) SDL_DestroyTexture(tex_);
    tex_ = nullptr;
}

Image* Image::DecodeFromMemory(const void* data, size_t len) {
    int w = 0, h = 0, ch = 0;
    unsigned char* raw = stbi_load_from_memory(
        (const unsigned char*)data, (int)len, &w, &h, &ch, 4);
    if (!raw) return nullptr;

    Image* img = new Image();
    img->w_ = w;
    img->h_ = h;
    img->px_.resize((size_t)w * h);
    memcpy(img->px_.data(), raw, (size_t)w * h * 4);
    stbi_image_free(raw);
    return img;
}

static bool LooksLikeHexId(const char* s, uint32_t* outId) {
    if (!s || !(s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))) return false;
    const char* p = s + 2;
    if (*p == '\0') return false;
    for (const char* q = p; *q; ++q) {
        char c = *q;
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) return false;
    }
    if (strlen(p) > 8) return false;
    *outId = (uint32_t)strtoul(p, nullptr, 16);
    return true;
}

Image* Image::CreateFromFile(const char* s) {
    if (!s) return nullptr;
    uint32_t id = 0;
    if (LooksLikeHexId(s, &id)) {
        std::vector<uint8_t> buf;
        if (!WdfManager::Instance().GetResource(id, buf)) {
            return nullptr;
        }
        return DecodeFromMemory(buf.data(), buf.size());
    }
    int w = 0, h = 0, ch = 0;
    unsigned char* raw = stbi_load(s, &w, &h, &ch, 4);
    if (!raw) return nullptr;
    Image* img = new Image();
    img->w_ = w;
    img->h_ = h;
    img->px_.resize((size_t)w * h);
    memcpy(img->px_.data(), raw, (size_t)w * h * 4);
    stbi_image_free(raw);
    return img;
}

Image* Image::CreateEmpty(int w, int h, uint32_t fill) {
    Image* img = new Image();
    img->w_ = w; img->h_ = h;
    img->px_.assign((size_t)w*h, fill);
    return img;
}

void Image::AddRef() { ++refCount_; }

void Image::Release() { if (--refCount_ <= 0) delete this; }

uint32_t Image::GetPixel(int x, int y) const {
    if (x < 0 || y < 0 || x >= w_ || y >= h_) return 0;
    return px_[(size_t)y*w_ + x];
}
void Image::SetPixel(int x, int y, uint32_t v) {
    if (x < 0 || y < 0 || x >= w_ || y >= h_) return;
    px_[(size_t)y*w_ + x] = v;
    Invalidate();
}

//画颜色
void Image::FillRect(int x, int y, int w, int h, uint32_t v) {
    int x0 = std::max(0,x), y0 = std::max(0,y);
    int x1 = std::min(w_, x+w), y1 = std::min(h_, y+h);
    for (int yy=y0; yy<y1; ++yy)
        for (int xx=x0; xx<x1; ++xx)
            px_[(size_t)yy*w_ + xx] = v;
    Invalidate();
}

//整图填色
void Image::FillColor(uint32_t v) {
    std::fill(px_.begin(), px_.end(), v);
    Invalidate();
}

SDL_Texture* Image::AcquireTexture(SDL_Renderer* r) {
    if (tex_ && texOwner_ == r && !dirty_) return tex_;

    if (!tex_) {
        tex_ = SDL_CreateTexture(r, SDL_PIXELFORMAT_ABGR8888,SDL_TEXTUREACCESS_STATIC, w_, h_);
        if (!tex_) return nullptr;
        texOwner_ = r;
        dirty_ = true;
    }
    if (dirty_) {
        SDL_UpdateTexture(tex_, nullptr, px_.data(), w_ * 4);
        dirty_ = false;
    }
    SDL_SetTextureBlendMode(tex_, blend_);
    SDL_SetTextureScaleMode(tex_, filter_ ? SDL_ScaleModeLinear : SDL_ScaleModeNearest);
    return tex_;
}

void Image::DrawTo(SDL_Renderer* r, FillMode mode) {
    SDL_Texture* tex = AcquireTexture(r);
    if (!tex) return;
    int winW, winH;
    SDL_GetRendererOutputSize(r, &winW, &winH);
    if (winW <= 0 || winH <= 0 || w_ <= 0 || h_ <= 0) return;
    int tw = winW, th = winH, tx = 0, ty = 0;
    if (mode != FillMode::Stretch) {
        float sx = (float)winW / w_;
        float sy = (float)winH / h_;
        float s  = (mode == FillMode::Cover) ? std::max(sx, sy) : std::min(sx, sy);
        tw = (int)(w_ * s);
        th = (int)(h_ * s);
        tx = (winW - tw) / 2;
        ty = (winH - th) / 2;
    }
    SDL_Rect dst{tx, ty, tw, th};
    SDL_RenderCopy(r, tex, nullptr, &dst);
}