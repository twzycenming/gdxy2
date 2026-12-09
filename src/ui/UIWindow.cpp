#include "UIWindow.h"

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