// ImageRenderer.h
#pragma once
#include "Image.h"

class ImageRenderer {
public:
    static void Draw(SDL_Renderer* r, Image* img, float dx, float dy,float scale = 1.0f, int anchor = 0);
    static void DrawRegion(SDL_Renderer* r, Image* img,int srcX, int srcY, int srcW, int srcH,float dx, float dy,float scale = 1.0f);
};