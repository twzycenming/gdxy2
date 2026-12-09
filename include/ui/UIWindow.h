#pragma once

#include <SDL2/SDL.h>

class UIWindow
{
public:
    UIWindow();
    virtual ~UIWindow();

    virtual bool HandleEvent(const SDL_Event& e);

    virtual void Update() {}
    virtual void Render() = 0;

    virtual void Open();
    virtual void Close();

    // 主动把本窗设为活动窗：用于代码里打开窗口后，第一次鼠标点击就能直接命中按钮/标签，
    // 不会被“先激活窗口”吃掉一次点击。
    void Activate();

    bool IsOpen() const;
    bool IsActive() const;
    bool IsDragging() const { return isDragging; }   // 正被鼠标拖着（UIManager 要优先把事件派给它）

    // 鼠标是否落在本窗（给窗口层做"优先于左下角信息面板"的判定用；IsInWindow 是 protected）
    bool ContainsPoint(int mx, int my) const { return IsInWindow(mx, my); }

    // 本窗是否"手上拿着东西"（lua 鼠标层.附加，道具窗拿起的物品）。
    // 拿着的期间，指针移到窗口外（地图上）按下/抬起也必须先交给本窗：
    //   地图上抬起 = 物品:丢弃()，地图上按下 = 不许开始寻路。
    virtual bool HoldsMouseAttachment() const { return false; }

protected:

    virtual bool IsInWindow(int mx, int my) const = 0;

    virtual bool IsDragArea(int mx, int my) const;

    virtual void OnMove();

protected:

    SDL_Renderer* renderer;

    bool isOpen;

    int windowX;
    int windowY;

    bool isDragging;

    int dragStartX;
    int dragStartY;

    int dragOriginX;
    int dragOriginY;

    static UIWindow* s_activeWindow;
};