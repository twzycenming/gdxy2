// ImageRenderer.cpp
#include "ImageRenderer.h"
#include "GraphTransform.h"

void ImageRenderer::Draw(SDL_Renderer* r, Image* img, float dx, float dy,float scale, int anchor) {
    if (!img) return;
    SDL_Texture* tex = img->AcquireTexture(r);
    if (!tex) return;
    SDL_Rect dst;
    dst.w = (int)(img->GetWidth()  * scale);
    dst.h = (int)(img->GetHeight() * scale);
    dst.x = (int)(dx - (anchor==1 ? dst.w/2 : 0));
    dst.y = (int)(dy - (anchor==1 ? dst.h/2 : 0));
    SDL_RendererFlip flip = SDL_FLIP_NONE;
    if (img->FlipX()) flip = (SDL_RendererFlip)(flip | SDL_FLIP_HORIZONTAL);
    if (img->FlipY()) flip = (SDL_RendererFlip)(flip | SDL_FLIP_VERTICAL);
    GT::Draw(r, tex, nullptr, &dst, flip);
}

void ImageRenderer::DrawRegion(SDL_Renderer* r, Image* img,int srcX, int srcY, int srcW, int srcH,float dx, float dy,float scale) {
    if (!img) return;
    int iw = img->GetWidth();
    int ih = img->GetHeight();
    if (srcX < 0) { srcW += srcX; srcX = 0; }
    if (srcY < 0) { srcH += srcY; srcY = 0; }
    if (srcX + srcW > iw) srcW = iw - srcX;
    if (srcY + srcH > ih) srcH = ih - srcY;
    if (srcW <= 0 || srcH <= 0) return;
    SDL_Texture* tex = img->AcquireTexture(r);
    if (!tex) return;
    SDL_Rect src = { srcX, srcY, srcW, srcH };
    SDL_Rect dst;
    dst.x = (int)dx;
    dst.y = (int)dy;
    dst.w = (int)(srcW * scale);
    dst.h = (int)(srcH * scale);
    SDL_RendererFlip flip = SDL_FLIP_NONE;
    if (img->FlipX()) flip = (SDL_RendererFlip)(flip | SDL_FLIP_HORIZONTAL);
    if (img->FlipY()) flip = (SDL_RendererFlip)(flip | SDL_FLIP_VERTICAL);
    GT::Draw(r, tex, &src, &dst, flip);
}