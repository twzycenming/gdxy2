#include "UIManager.h"
#include "UIWindow.h"
#include <algorithm>
#include <cstdlib>
#include "utils.hpp"     // Log

void UIManager::AddWindow(UIWindow* w)
{
    windows.push_back(w);
}

bool UIManager::HandleEvent(const SDL_Event& e)
{
    int mx = -1, my = -1;
    if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP)
    {
        mx = e.button.x; my = e.button.y;
    }
    else if (e.type == SDL_MOUSEMOTION)
    {
        mx = e.motion.x; my = e.motion.y;
    }

    // ★ 拖动中的窗口优先接管（指针可能已经拖到窗口矩形外）
    for (auto it = windows.rbegin(); it != windows.rend(); ++it)
    {
        UIWindow* w = *it;
        if (w && w->IsOpen() && w->IsDragging())
        {
            if (w->HandleEvent(e))
                return true;
            break;
        }
    }

    // ★ 点击事件的派发必须按 Z 序「独占」：只有鼠标所在的最上层窗口能收到。
    //   以前是从上往下挨个问，上层窗口对正文返回 false 后，事件继续落到下层窗口，
    //   于是点「法术列表」的列表行会先激活/置顶下面的「状态栏」窗口，列表行收不到 UP 选不中。
    //   现在：命中最上层窗口即由它独占；它不认领就吃掉，绝不下传，也不会穿透到地图。
    if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP)
    {
        if (mx < 0 || my < 0)
            return false;

        UIWindow* top = nullptr;
        for (auto it = windows.rbegin(); it != windows.rend(); ++it)
        {
            UIWindow* w = *it;
            if (w && w->IsOpen() && w->ContainsPoint(mx, my))
            {
                top = w;
                break;
            }
        }
        if (!top)
        {
            // 指针已经跑出所有窗口矩形，但按下是在某个窗口里接住的（拖滑块/拖按钮时很常见）：
            //   抬起必须还给那个窗口，否则按钮卡在"按下"、滑块松不开。
            if (e.type == SDL_MOUSEBUTTONUP && mouseCapture_)
            {
                UIWindow* cap = mouseCapture_;
                mouseCapture_ = nullptr;
                if (cap->IsOpen())
                    cap->HandleEvent(e);
                return true;
            }
            // 指针不在任何窗口上。但如果有窗口正"手上拿着东西"（lua 鼠标层.附加），
            // 这次按下/抬起必须先交给它：
            //   抬起 → 物品:丢弃()（把道具从背包拖到地图上松手）
            //   按下 → 吃掉，别让角色开始寻路
            if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP)
            {
                for (auto it = windows.rbegin(); it != windows.rend(); ++it)
                {
                    UIWindow* w = *it;
                    if (w && w->IsOpen() && w->HoldsMouseAttachment() && w->HandleEvent(e)) 
                    {
                        if (e.type == SDL_MOUSEBUTTONUP) mouseCapture_ = nullptr;
                        return true;
                    }
                }
            }
            if (e.type == SDL_MOUSEBUTTONUP) mouseCapture_ = nullptr;
            return false;      // 真的点在空白地图上 → 交给地图层（寻路）
        }

        // 按下时记住"谁接住了这次按下"，抬起一律还给它：
        //   在窗口内按下、拖到窗口外松手（拖窗口/拖按钮/拖道具）不能因为
        //   指针已经离开窗口矩形就把 UP 丢掉，否则状态会卡在"按下"。
        if (e.type == SDL_MOUSEBUTTONDOWN)
            mouseCapture_ = top;
        UIWindow* target = top;
        if (e.type == SDL_MOUSEBUTTONUP && mouseCapture_ && mouseCapture_->IsOpen())
            target = mouseCapture_;
        if (e.type == SDL_MOUSEBUTTONUP)
            mouseCapture_ = nullptr;

        const bool consumed = target->HandleEvent(e);
        // 全窗拖动（lua 口径）：这一下左键按下已经被窗口里的控件认领（按钮/格子/输入框/
        //   列表行/滑块…）→ 把窗口的"待命挪窗"撤掉，别让拖控件把窗口带走。
        //   窗口自己用 KeepPendingDrag() 声明过"只是吃空白挡地图"的，不会被撤销。
        if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT && consumed)
            target->CancelPendingDrag();
        if (!consumed && std::getenv("GDXY2_UITEST"))
            Log("[UI] 点击由最上层窗口独占（窗内无控件认领，已拦截）(%d,%d)\n", mx, my);
        if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT)
        {
            // 点击回调里可能打开了新窗口并置顶（如摆摊盘点→预览 查看购买）。
            // 此时不能再把原点击窗口 BringToFront 盖回去，否则新窗口会开在它后面。
            if (windows.empty() || windows.back() == target)
                BringToFront(target);
        }
        return true;
    }

    // ★ 正在拖窗的窗口优先吃鼠标移动：指针可能已经拖到别的窗口上面，
    //   不能让上层窗口的悬停把这次移动截走，否则窗口拖到一半就卡住。
    if (e.type == SDL_MOUSEMOTION && mouseCapture_ && mouseCapture_->IsOpen() &&
        mouseCapture_->IsDragging())
    {
        if (mouseCapture_->HandleEvent(e))
            return true;
    }

    // 其余事件（移动/滚轮…）照旧从上往下广播，保证悬停高亮/滚轮能正常清状态
    for (auto it = windows.rbegin();it != windows.rend();++it)
    {
        UIWindow* w = *it;
        if (!w->IsOpen())
            continue;
        bool consumed = w->HandleEvent(e);
        if (consumed)
            return true;
    }

    return false;
}

bool UIManager::HandleFingerEvent(const SDL_Event& e, int screenW, int screenH)
{
#if defined(GDXY2_IOS) || defined(GDXY2_ANDROID)
    // 只有这三种触摸事件参与拖窗 / 双击关窗
    if (e.type != SDL_FINGERDOWN && e.type != SDL_FINGERMOTION && e.type != SDL_FINGERUP)
        return false;
    if (screenW <= 0 || screenH <= 0)
        return false;

    if (e.type == SDL_FINGERDOWN)
    {
        // 按下：只交给"最上面那个命中"的窗口。
        //   以前是整串遍历（HandleFingerDrag 按下恒返回 false），几层窗口叠在一起时
        //   会同时进入"待命"，一拖就几个窗一起动、一双击就关掉一串。
        const int x = (int)(e.tfinger.x * (float)screenW + 0.5f);
        const int y = (int)(e.tfinger.y * (float)screenH + 0.5f);
        for (auto it = windows.rbegin(); it != windows.rend(); ++it)
        {
            UIWindow* w = *it;
            if (w && w->IsOpen() && w->ContainsPoint(x, y))
                return w->HandleFingerDrag(e, screenW, screenH);   // 这里恒 false：不吞按下
        }
        return false;
    }

    // 拖动/抬起：喂给"手上正拿着这根手指"的窗口（手指可能已经移出窗口矩形）
    for (auto it = windows.rbegin(); it != windows.rend(); ++it)
    {
        UIWindow* w = *it;
        if (w && w->IsOpen() && w->HandleFingerDrag(e, screenW, screenH))
            return true;
    }
    return false;
#else
    (void)e; (void)screenW; (void)screenH;
    return false;
#endif
}

void UIManager::Update()
{
    for(auto* w : windows)
    {
        if(w->IsOpen())
            w->Update();
    }
}

void UIManager::Render()
{
    for(auto* w : windows)
    {
        if(w->IsOpen())
            w->Render();
    }
}

void UIManager::BringToFront(UIWindow* w)
{
    auto it = std::find(windows.begin(),windows.end(),w);
    if (it == windows.end())
        return;
    windows.erase(it);
    windows.push_back(w);
}

bool UIManager::IsWindowAt(int mx, int my) const
{
    // 从最上层往下找（Render/HandleEvent 都是按 windows 尾部在最上面）
    for (auto it = windows.rbegin(); it != windows.rend(); ++it)
    {
        UIWindow* w = *it;
        if (w && w->IsOpen() && w->ContainsPoint(mx, my))
            return true;
    }
    return false;
}