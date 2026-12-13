#pragma once

// ============================================================================
//  移动端 HUD 安全区内缩量
//    手机（尤其 iPhone 刘海屏 + 四角圆角）横屏时，屏幕最左/最右边缘被刘海
//    和圆角吃掉，贴边的 HUD 控件既看不见也点不到。
//    这里只提供一组"内缩像素值"：PC 恒为 0，行为完全不变；
//    iOS 由 main.cpp 拿 UIKit 的 safeAreaInsets 写入；
//    安卓由 main.cpp 读 DisplayCutout（platform/android_ui.cpp）换算成画布坐标写入
//    （画布 = 物理像素/密度，见 core/FixedCanvas.h，所以两边像素口径一致）。
//
//    底部（SafeBottom）2026-12-12 起固定为 0：用户要求底部控件的 y 坐标和 PC
//    完全一致（PC 底栏/按钮就是贴底的），不再按安全区上抬 —— 白色 home indicator
//    已经用 prefersHomeIndicatorAutoHidden 隐藏，不需要再让位。
//
//    「两侧边距」可以再手工微调：AdjLeft/AdjRight 是在系统安全区之上叠加的偏移，
//    由移动端「边距调节」界面（MobileLayoutWindow）实时改，落 gdxy2.ini [MobileUI]。
//
//    实现用函数内 static（C++11 起 inline 函数里的局部 static 全局唯一），
//    不新增 .cpp，避免动 CMake 源文件列表。
// ============================================================================

namespace ui
{
// 系统给的安全区（UIKit safeAreaInsets，拿不到时按短边估算）
inline int& SafeLeftRef()   { static int v = 0; return v; }
inline int& SafeRightRef()  { static int v = 0; return v; }
inline int& SafeTopRef()    { static int v = 0; return v; }
inline int& SafeBottomRef() { static int v = 0; return v; }

// 手工微调（「边距调节」滑块，正数=离边缘更远）
inline int& AdjLeftRef()  { static int v = 0; return v; }
inline int& AdjRightRef() { static int v = 0; return v; }

// 是否是移动端（iPhone / 安卓真机）：只用来决定「边距调节」入口显不显示，
//   不参与任何坐标计算；PC 恒 false。
inline bool& MobileUIRef() { static bool v = false; return v; }

// 系统安全区本身（不含手工微调），调节界面用它当滑块的"默认位置"
inline int BaseLeft()   { return SafeLeftRef(); }
inline int BaseRight()  { return SafeRightRef(); }
inline int AdjLeft()    { return AdjLeftRef(); }
inline int AdjRight()   { return AdjRightRef(); }

// 控件实际要让的距离 = 系统安全区 + 手工微调（不会小于 0）
inline int SafeLeft()
{
    const int v = SafeLeftRef() + AdjLeftRef();
    return v > 0 ? v : 0;
}
inline int SafeRight()
{
    const int v = SafeRightRef() + AdjRightRef();
    return v > 0 ? v : 0;
}
inline int SafeTop()    { return SafeTopRef(); }
inline int SafeBottom() { return SafeBottomRef(); }

inline void SetSafeInsets(int l, int r, int t, int b)
{
    SafeLeftRef()   = l > 0 ? l : 0;
    SafeRightRef()  = r > 0 ? r : 0;
    SafeTopRef()    = t > 0 ? t : 0;
    SafeBottomRef() = b > 0 ? b : 0;
}

inline void SetSideAdjust(int l, int r)
{
    AdjLeftRef()  = l;
    AdjRightRef() = r;
}

inline bool IsMobileUI()        { return MobileUIRef(); }
inline void SetMobileUI(bool on) { MobileUIRef() = on; }
} // namespace ui
