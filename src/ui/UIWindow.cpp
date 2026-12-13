#include "UIWindow.h"
#include "WasButton.h"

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

        // 手指落在窗口内任意位置都先"待命"，但不立刻拖：
        //   手指只是点一下（位移 < 16px）→ 还是正常点击按钮/格子；
        //   按住往后拖超过 16px 才开始挪窗（＝在窗口里随便哪块空白也能拖）。
        if (!IsInWindow(x, y))
            return false;

        s_activeWindow = this;

        fingerPending_ = true;
        fingerDragging_ = false;
        fingerStartX_ = x;
        fingerStartY_ = y;
        dragOriginX = windowX;
        dragOriginY = windowY;
        return false;      // 不吞：让窗口自己的按钮/格子照常收这次按下
    }
    case SDL_FINGERMOTION:
    {
        const int x = px(e.tfinger.x);
        const int y = py(e.tfinger.y);

        if (!fingerDragging_)
        {
            if (!fingerPending_)
                return false;
            const int dx = x - fingerStartX_;
            const int dy = y - fingerStartY_;
            if (dx > -16 && dx < 16 && dy > -16 && dy < 16)
                return false;          // 还在"点一下"的容差内，不算拖动
            fingerDragging_ = true;    // 超过阈值：开始挪窗
        }

        windowX = dragOriginX + (x - fingerStartX_);
        windowY = dragOriginY + (y - fingerStartY_);
        OnMove();
        return true;
    }
    case SDL_FINGERUP:
    {
        const bool wasTap = fingerPending_ && !fingerDragging_;
        const int x = px(e.tfinger.x);
        const int y = py(e.tfinger.y);
        fingerPending_ = false;
        fingerDragging_ = false;

        // ---- 移动端（iOS / 安卓）：空白处双击 = 关窗 ----
        //  手机上没有右键（SDL 的触摸也只合成左键），所以补一个双击：第一下只记时间/位置，
        //  第二下落在同一个小范围（32px 内、间隔 350ms 内）就关窗。点按钮/格子的双击不算
        //  （按钮按下时会登记自己的矩形），避免误关。
        if (wasTap)
        {
            const Uint32 now = SDL_GetTicks();
            const bool near = (x - lastTapX_ > -32 && x - lastTapX_ < 32 &&
                               y - lastTapY_ > -32 && y - lastTapY_ < 32);
            const bool quick = (now - lastTapTick_ < 350);
            if (lastTapTick_ != 0 && near && quick && !WasButton::PressedAt(x, y, 600))
            {
                lastTapTick_ = 0;
                Close();
                return true;
            }
            lastTapTick_ = now ? now : 1;
            lastTapX_ = x;
            lastTapY_ = y;
        }
        return false;      // 抬起不吞，交给正常点击收尾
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