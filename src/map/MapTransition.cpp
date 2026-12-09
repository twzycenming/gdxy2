#include "MapTransition.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>

void MapTransition::Start(SDL_Renderer* renderer, int w, int h, TransMode m) {
    End();
    if (!renderer || w <= 0 || h <= 0 || m == TransMode::None) return;

    SDL_Surface* surf = SDL_CreateRGBSurfaceWithFormat(
        0, w, h, 32, SDL_PIXELFORMAT_RGBA32);
    if (!surf) return;

    if (SDL_RenderReadPixels(renderer, nullptr,
                             SDL_PIXELFORMAT_RGBA32,
                             surf->pixels, surf->pitch) != 0) {
        SDL_FreeSurface(surf);
        return;
    }

    snapshot = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA8888,
                                 SDL_TEXTUREACCESS_STATIC, w, h);
    if (!snapshot) { SDL_FreeSurface(surf); return; }

    SDL_UpdateTexture(snapshot, nullptr, surf->pixels, surf->pitch);
    SDL_SetTextureBlendMode(snapshot, SDL_BLENDMODE_BLEND);
    SDL_FreeSurface(surf);

    screenW = w; screenH = h; mode = m;
    timer = 0.0f; offsetVal = 0.0f; scaleVal = 1.0f; alpha = 255;
    active = true;

    switch (mode) {
        case TransMode::SlideLeft: case TransMode::SlideRight:
        case TransMode::SlideUp:   case TransMode::SlideDown:
            duration = 0.4f; break;
        case TransMode::FadeOut:  duration = 0.5f;  break;
        case TransMode::Shrink:   duration = 0.45f; break;
        default:                  duration = 0.5f;  break;
    }
}

void MapTransition::Update(float dt) {
    if (!active) {
        return;
    }

    timer += dt;
    float t = std::min(timer / duration, 1.0f);

    float ease = 1.0f - (1.0f - t) * (1.0f - t);

    switch (mode) {
        case TransMode::SlideLeft:
            offsetVal = -screenW * ease;
            break;
        case TransMode::SlideRight:
            offsetVal = screenW * ease;
            break;
        case TransMode::SlideUp:
            offsetVal = -screenH * ease;
            break;
        case TransMode::SlideDown:
            offsetVal = screenH * ease;
            break;
        case TransMode::FadeOut:
            alpha = static_cast<uint8_t>(255.0f * (1.0f - ease));
            break;
        case TransMode::Shrink:
            scaleVal = 1.0f - ease;
            break;
        default:
            break;
    }

    if (t >= 1.0f) {
        End();
    }
}

void MapTransition::Render(SDL_Renderer* renderer) {
    if (!active || !snapshot || !renderer) {
        return;
    }

    SDL_SetTextureAlphaMod(snapshot, alpha);

    SDL_Rect dst;
    switch (mode) {
        case TransMode::SlideLeft:
        case TransMode::SlideRight:
            dst = {static_cast<int>(offsetVal), 0, screenW, screenH};
            SDL_RenderCopy(renderer, snapshot, nullptr, &dst);
            break;

        case TransMode::SlideUp:
        case TransMode::SlideDown:
            dst = {0, static_cast<int>(offsetVal), screenW, screenH};
            SDL_RenderCopy(renderer, snapshot, nullptr, &dst);
            break;

        case TransMode::FadeOut:
            dst = {0, 0, screenW, screenH};
            SDL_RenderCopy(renderer, snapshot, nullptr, &dst);
            break;

        case TransMode::Shrink: {
            int newW = static_cast<int>(screenW * scaleVal);
            int newH = static_cast<int>(screenH * scaleVal);
            int x = (screenW - newW) / 2;
            int y = (screenH - newH) / 2;
            dst = {x, y, std::max(newW, 1), std::max(newH, 1)};
            SDL_RenderCopy(renderer, snapshot, nullptr, &dst);
            break;
        }

        default:
            break;
    }

    SDL_SetTextureAlphaMod(snapshot, 255);
}

void MapTransition::End() {
    if (snapshot) {
        SDL_DestroyTexture(snapshot);
        snapshot = nullptr;
    }
    active = false;
    mode = TransMode::None;
    timer = 0.0f;
    offsetVal = 0.0f;
    scaleVal = 1.0f;
    alpha = 255;
}

MapTransition::~MapTransition() {
    End();
}