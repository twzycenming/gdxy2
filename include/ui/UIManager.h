#pragma once

#include <SDL2/SDL.h>
#include <vector>

class UIWindow;

class UIManager
{
public:

    void AddWindow(UIWindow* w);

    bool HandleEvent(const SDL_Event& e);

    void Update();//更新

    void Render();//显示

    void BringToFront(UIWindow* w);//窗口排序

    // 某点是否落在任一【已打开】窗口内（给事件层做"窗口优先于左下角信息面板"的判定用）
    bool IsWindowAt(int mx, int my) const;

private:

    std::vector<UIWindow*> windows;

    // 按下时接住事件的那个窗口：抬起时即使指针已经跑到窗口外，也还给它
    UIWindow* mouseCapture_ = nullptr;
};