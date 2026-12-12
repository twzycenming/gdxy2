#include "UIWindow.h"

#include <cmath>

UIWindow* UIWindow::s_activeWindow = nullptr;

UIWindow::UIWindow()
    : renderer(nullptr),
      isOpen(false),
      windowX(0),
      windowY(0),
      isDragging(false),
      dragStartX(0),
      dragStartY(0),
      dragOriginX(0),
      dragOriginY(0)
{
}

UIWindow::~UIWindow()
{
}

void UIWindow::Open()
{
    isOpen = true;
}

void UIWindow::Close()
{
    isOpen = false;

    isDragging = false;

    if (s_activeWindow == this)
    {
        s_activeWindow = nullptr;
    }
}

void UIWindow::Activate()
{
    s_activeWindow = this;
}

bool UIWindow::IsOpen() const
{
    return isOpen;
}

bool UIWindow::IsActive() const
{
    return s_activeWindow == this;
}

bool UIWindow::IsDragArea(int mx, int my) const
{
    return IsInWindow(mx, my);
}

bool UIWindow::HandleFingerDrag(const SDL_Event& e, int screenW, int screenH)
{
    if (!isOpen)
        return false;
    if (screenW <= 0 || screenH <= 0)
        return false;

    auto px = [&](float v) { return (int)std::lround(v * (float)screenW); };
    auto py = [&](float v) { return (int)std::lround(v * (float)screenH); };

    switch (e.type)
    {
    case SDL_FINGERDOWN:
    {
        const int x = px(e.tfinger.x);
        const int y = py(e.tfinger.y);

        // 热区：窗口顶部 30px（标题条）。用窗口自身矩形判断横向范围，
        //   避免和窗口里的按钮/格子抢手指。
        const int bandH = 30;
        if (y < windowY || y > windowY + bandH)
            return false;
        if (!IsInWindow(x, windowY + bandH / 2))
            return false;

        s_activeWindow = this;

        fingerDragging_ = true;
        fingerStartX_ = x;
        fingerStartY_ = y;
        dragOriginX = windowX;
        dragOriginY = windowY;
        return true;
    }
    case SDL_FINGERMOTION:
    {
        if (!fingerDragging_)
            return false;
        const int x = px(e.tfinger.x);
        const int y = py(e.tfinger.y);
        windowX = dragOriginX + (x - fingerStartX_);
        windowY = dragOriginY + (y - fingerStartY_);
        OnMove();
        return true;
    }
    case SDL_FINGERUP:
    {
        if (!fingerDragging_)
            return false;
        fingerDragging_ = false;
        return true;
    }
    default:
        break;
    }
    return false;
}

void UIWindow::OnMove()
{
}

bool UIWindow::HandleEvent(const SDL_Event& e)
{
    if (!isOpen)
        return false;

    //
    // 点中窗口先激活
    //
    if (e.type == SDL_MOUSEBUTTONDOWN)
    {
        if (IsInWindow(e.button.x, e.button.y))
        {
            if (e.button.button == SDL_BUTTON_LEFT)
            {
                s_activeWindow = this;
            }
            else if (e.button.button == SDL_BUTTON_RIGHT)
            {
                Close();
                return true;
            }
            else
            {
                s_activeWindow = this;
                return true;
            }
        }
    }

    //
    // 非活动窗口不处理
    //
    if (s_activeWindow != this)
        return false;

    switch (e.type)
    {
    case SDL_MOUSEBUTTONDOWN:
    {
        if (e.button.button == SDL_BUTTON_LEFT)
        {
            int mx = e.button.x;
            int my = e.button.y;

            if (IsDragArea(mx, my))
            {
                isDragging = true;

                dragStartX = mx;
                dragStartY = my;

                dragOriginX = windowX;
                dragOriginY = windowY;

                return true;
            }
        }

        break;
    }

    case SDL_MOUSEBUTTONUP:
    {
        if (e.button.button == SDL_BUTTON_LEFT)
        {
            if (isDragging)
            {
                isDragging = false;
                return true;
            }
        }

        break;
    }

    case SDL_MOUSEMOTION:
    {
        if (isDragging)
        {
            int dx = e.motion.x - dragStartX;
            int dy = e.motion.y - dragStartY;

            windowX = dragOriginX + dx;
            windowY = dragOriginY + dy;

            OnMove();

            return true;
        }

        break;
    }

    default:
        break;
    }

    return false;
}