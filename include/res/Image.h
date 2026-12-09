// Image.h
#pragma once
#include <SDL2/SDL.h>
#include <cstdint>
#include <vector>
#include <cstring>
#include <algorithm>

static inline uint32_t Argb(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255) {
    return ((uint32_t)a << 24) | ((uint32_t)b << 16) | ((uint32_t)g << 8)  | ((uint32_t)r);
}

class Image {

public:
    enum class FillMode { Stretch, Cover, Contain };
    Image();
    ~Image();
    static Image* CreateFromFile(const char* s);
    static Image* CreateEmpty(int w, int h, uint32_t fill = 0);

    void AddRef();
    void Release();
    int  RefCount() const { return refCount_; }
    int  GetWidth()  const { return w_; }
    int  GetHeight() const { return h_; }
    uint32_t*       GetPixels()       { return px_.empty() ? nullptr : px_.data(); }
    const uint32_t* GetPixels() const { return px_.empty() ? nullptr : px_.data(); }
    uint32_t GetPixel(int x, int y) const;
    void     SetPixel(int x, int y, uint32_t v);
    void     FillRect(int x, int y, int w, int h, uint32_t v);
    void     FillColor(uint32_t v);
    void SetZ(float z)        { z_ = z; }
    float GetZ() const        { return z_; }
    void SetBlend(SDL_BlendMode m) { blend_ = m; }
    SDL_BlendMode GetBlend() const { return blend_; }
    void SetFilter(bool on)   { filter_ = on; }
    bool GetFilter() const    { return filter_; }
    void SetFlip(bool fx, bool fy) { flipX_ = fx; flipY_ = fy; }//翻转
    bool FlipX() const        { return flipX_; }
    bool FlipY() const        { return flipY_; }
    void DrawTo(SDL_Renderer* r, FillMode mode = FillMode::Cover);
    SDL_Texture* AcquireTexture(SDL_Renderer* r);

private:
    int      w_ = 0, h_ = 0;
    std::vector<uint32_t> px_;
    int      refCount_ = 1;
    float         z_ = 0.0f;
    SDL_BlendMode blend_ = SDL_BLENDMODE_BLEND;
    bool          filter_ = true;
    bool          flipX_ = false, flipY_ = false;
    SDL_Texture* tex_ = nullptr;
    SDL_Renderer* texOwner_ = nullptr;
    bool         dirty_ = true;
    void Invalidate() { dirty_ = true; }
    static Image* DecodeFromMemory(const void* data, size_t len);
};

//调用方法

// Image* g_mapImage  = Image::CreateFromFile("LTBJ.PNG");
// Image* g_mapImage1 = Image::CreateFromFile("0x3C7EE878");
// g_mapImage = Image::CreateFromFile("D:/c++/gdxy2/LTBJ.PNG");
// g_mapImage = Image::CreateFromFile("D:/c++/gdxy2/LTBJ.PNG");
// g_mapImage->SetFlip(true, false);      // 水平翻转
// g_mapImage->SetFlip(false, true);      // 垂直翻转
// g_mapImage->SetFlip(true, true);       // 双轴翻转（旋转 180°）
// g_mapImage->SetFlip(false, false);     // 恢复
// uint32_t redHalf = Argb(255, 0, 0, 128);
// g_mapImage->FillRect(100, 50, 200, 80, redHalf);//在图片上涂一块红色区域
// g_mapImage->FillColor(Argb(0, 0, 0, 160));//把图变成一个半透明黑的全屏遮罩
// if (!g_mapImage) {
//     Log("[IMAGE] 解码失败: %s\n", stbi_failure_reason());
// } else {
//     g_mapImage->SetZ(10.0f);//图层 Z 轴顺序
//     g_mapImage->SetFilter(false);//缩放过滤模式
//     Log("[IMAGE] 已加载: %dx%d\n",g_mapImage->GetWidth(), g_mapImage->GetHeight());
// }

// g_mapImage1->DrawTo(renderer, Image::FillMode::Stretch);//铺满整个屏幕
// ImageRenderer::Draw(renderer, g_mapImage1,0.0f,0.0f,1.0f,0);//显示在左上角
// if (g_progressActive) {
//     g_progress -= 0.005f;//约 200 帧 = 3.3 秒，进度条速度，越小越慢
//     if (g_progress <= 0.0f) {
//         g_progress = 0.0f;
//         g_progressActive = false;
//     }
// }
//进度条从右往左消失
// if (g_progress > 0.0f) {
//     int fullW = g_mapImage->GetWidth();
//     int fullH = g_mapImage->GetHeight();
//     int drawW = (int)(fullW * g_progress);
//     ImageRenderer::DrawRegion(renderer, g_mapImage,0, 0, drawW, fullH,0.0f, 0.0f, 1.0f);
// }
//进度条从左往右消失
// if (g_progress > 0.0f && g_mapImage) {
//     int fullW = g_mapImage->GetWidth();
//     int fullH = g_mapImage->GetHeight();
//     int drawW = (int)(fullW * g_progress);
//     if (drawW < 0) drawW = 0;
//     int srcX = fullW - drawW;
//     int dstX = srcX;
//     ImageRenderer::DrawRegion(renderer, g_mapImage,srcX, 0, drawW, fullH,(float)dstX, 0.0f,1.0f);
// }
// float sx = SCREEN_W * 0.5f;
// float sy = SCREEN_H * 0.5f;
// ImageRenderer::Draw(renderer, g_mapImage, sx, sy, 1.0f,1);// 0.5 缩放，居中；不想缩放 scale 传 1.0f