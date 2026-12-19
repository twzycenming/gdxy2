#include "UIWindow.h"
#include "WasButton.h"
#include "utils.hpp"     // Log
#include "core/DbgEnv.hpp"

#include <cmath>

// 拖窗排查开关（GDXY2_DRAGDBG=1）：release 版里 DBG_ENV 展开成空指针，整段编译掉。
static bool DragDbg()
{
    static const char* v = DBG_ENV("GDXY2_DRAGDBG");
    return v && *v && *v != '0';
}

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
    dragReady_ = false;
    dragKeep_  = false;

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
    // 默认：整窗都算拖动把手（对齐 lua：窗口里没人认领的空白处都能拖）。
    //   不断言"这块一定是空白"——真正的判定靠"这一下按下有没有被控件认领"，
    //   见 CancelPendingDrag / KeepPendingDrag。个别窗口仍可以在这里排除整块区域
    //   （比如小地图的地图区要留给点击寻路）。
    return IsInWindow(mx, my);
}

void UIWindow::CancelPendingDrag()
{
    if (dragKeep_)
        return;             // 窗口说过了：这一下是"吃空白挡地图"，仍然可以拖
    if (dragReady_ && DragDbg()) Log("[UI] 拖窗待命 撤销（这一下被控件认领）\n");
    dragReady_ = false;
}

void UIWindow::KeepPendingDrag()
{
    if (dragReady_)
        dragKeep_ = true;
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
                // lua 口径（GUI窗口:发送消息 '左键按下' + '左键按住'）：
                //   先只记下"抓住窗口的偏移"，不吞这次按下 —— 窗口自己的按钮/格子/
                //   输入框/列表行要先拿到这一下；它们认领了就由 UIManager 撤掉待命，
                //   没人认领（= 空白处）才在鼠标移动超过阈值时真正挪窗。
                dragReady_  = true;
                dragKeep_   = false;

                dragStartX = mx;
                dragStartY = my;

                dragOriginX = windowX;
                dragOriginY = windowY;

                if (DragDbg()) Log("[UI] 拖窗待命 (%d,%d) 窗位(%d,%d)\n", mx, my, windowX, windowY);

                return false;        // 不吞：让控件照常收这次按下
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
                isDragging  = false;
                dragReady_  = false;
                dragKeep_   = false;
                return true;
            }
            if (dragReady_)
            {
                dragReady_ = false;      // 只是点了一下空白，没拖动
                dragKeep_  = false;
            }
        }

        break;
    }

    case SDL_MOUSEMOTION:
    {
        if (!dragReady_ && !isDragging)
            break;

        // 只有"按住左键"的移动才挪窗；纯悬停不动
        if (!(e.motion.state & SDL_BUTTON_LMASK))
            break;

        int dx = e.motion.x - dragStartX;
        int dy = e.motion.y - dragStartY;

        if (!isDragging)
        {
            // 阈值：手抖 1~3px 不算拖，避免"点空白/点格子"把窗口蹭走。
            //   移动端那套是 16px（手指粗），PC 上鼠标精确，4px 就够。
            const int kDragThreshold = 4;
            if (dx > -kDragThreshold && dx < kDragThreshold &&
                dy > -kDragThreshold && dy < kDragThreshold)
                break;

            isDragging = true;
            dragReady_ = false;
            Log("[UI] 开始拖窗 窗位(%d,%d) → (%d,%d)\n", dragOriginX, dragOriginY,
                dragOriginX + dx, dragOriginY + dy);
        }

        windowX = dragOriginX + dx;
        windowY = dragOriginY + dy;

        OnMove();

        return true;
    }

    default:
        break;
    }

    return false;
}