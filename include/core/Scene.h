#pragma once

#include <SDL2/SDL.h>

class Scene
{
public:

    virtual ~Scene() {}

    virtual void HandleEvent(const SDL_Event& e) = 0;

    virtual void Update() = 0;

    virtual void Render() = 0;

    virtual bool IsFinished() const = 0;
};