#pragma once

#include <SDL2/SDL.h>

class UIWindow
{
public:
    UIWindow();
    virtual ~UIWindow();

    virtual bool HandleEvent(const SDL_Event& e);

    // 移动端（iOS / 安卓）：手指拖窗口。在窗口内任意位置按下、按住拖动超过约 16px 就开始挪窗
    //   （等于"空白处也能拖"，不再只有顶部标题条能拖）；只点一下不动的话，
    //   仍然照常触发按钮/格子点击。手机上屏幕矮，窗口底部按钮在屏幕外时，
    //   把窗口往上拖就能露出来。返回 true 表示这次触摸被拖动吃掉。
    virtual bool HandleFingerDrag(const SDL_Event& e, int screenW, int screenH);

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

    // ---- 2026-12 全窗拖动（对齐 lua 窗口口径）----
    //   lua 里窗口的拖动不是"只有标题条"，而是：子控件（按钮/格子/输入框/列表行/滑块）
    //   先把鼠标消息吃掉，剩下没人认领的空白处落到窗口自己身上 → 左键按住就挪窗。
    //   这里照这个口径实现：按下先在窗内"待命"，UIManager 派发完如果这一下被某个控件
    //   认领了（返回 true），就调 CancelPendingDrag() 把待命撤掉；没人认领就是空白。
    //   窗口把"空白处点击吃掉只为挡住地图"那种分支，调 KeepPendingDrag() 保住待命。
    void CancelPendingDrag();   // UIManager：这次按下已被窗口里的控件认领 → 不是拖窗
    void KeepPendingDrag();     // 窗口：这块空白只是"别落到地图"，仍然可以拖窗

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

    // 左键已在窗内按下、但还没超过拖动阈值（仍算"点一下"）。
    //   dragKeep_ = 窗口自己说了"这一下吃掉只是别落到地图"，UIManager 别把待命撤掉。
    bool dragReady_ = false;
    bool dragKeep_  = false;

    int dragStartX;
    int dragStartY;

    int dragOriginX;
    int dragOriginY;

    // 手指拖窗（iOS / 安卓）
    bool fingerPending_ = false;   // 手指已按下、但还没超过拖动阈值（仍算"点一下"）
    bool fingerDragging_ = false;
    int  fingerStartX_ = 0;
    int  fingerStartY_ = 0;

    // 双击关窗（iOS / 安卓）：记录上一次"点一下"的时间和位置
    Uint32 lastTapTick_ = 0;
    int    lastTapX_ = 0;
    int    lastTapY_ = 0;

    static UIWindow* s_activeWindow;
};