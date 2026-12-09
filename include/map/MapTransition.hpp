#pragma once
#include <SDL2/SDL.h>
#include <cstdint>

enum class TransMode {
    None = 0,
    SlideLeft = 61, SlideRight = 62,
    SlideUp = 63, SlideDown = 64,
    FadeOut = 7, Shrink = 5
};

class MapTransition {
public:
    bool active = false;
    TransMode mode = TransMode::None;

    void Start(SDL_Renderer* renderer, int w, int h, TransMode m);
    void Update(float dt);
    void Render(SDL_Renderer* renderer);
    void End();
    ~MapTransition();

private:
    SDL_Texture* snapshot = nullptr;
    float timer = 0.0f;
    float duration = 0.5f;
    int screenW = 0, screenH = 0;
    float offsetVal = 0.0f;
    float scaleVal = 1.0f;
    uint8_t alpha = 255;
};