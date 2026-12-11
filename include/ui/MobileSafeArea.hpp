#pragma once

// ============================================================================
//  移动端 HUD 安全区内缩量
//    手机（尤其 iPhone 刘海屏 + 四角圆角）横屏时，屏幕最左/最右/最下/最上
//    边缘被刘海和圆角吃掉，贴边的 HUD 控件既看不见也点不到。
//    这里只提供一组"内缩像素值"，PC 与安卓保持 0，行为完全不变；
//    由 main.cpp 在 iOS 拿到窗口尺寸后按屏幕短边判断并写入。
//
//    实现用函数内 static（C++11 起 inline 函数里的局部 static 全局唯一），
//    不新增 .cpp，避免动 CMake 源文件列表。
// ============================================================================

namespace ui
{
inline int& SafeLeftRef()   { static int v = 0; return v; }
inline int& SafeRightRef()  { static int v = 0; return v; }
inline int& SafeTopRef()    { static int v = 0; return v; }
inline int& SafeBottomRef() { static int v = 0; return v; }

inline int SafeLeft()   { return SafeLeftRef(); }
inline int SafeRight()  { return SafeRightRef(); }
inline int SafeTop()    { return SafeTopRef(); }
inline int SafeBottom() { return SafeBottomRef(); }

inline void SetSafeInsets(int l, int r, int t, int b)
{
    SafeLeftRef()   = l > 0 ? l : 0;
    SafeRightRef()  = r > 0 ? r : 0;
    SafeTopRef()    = t > 0 ? t : 0;
    SafeBottomRef() = b > 0 ? b : 0;
}
} // namespace ui