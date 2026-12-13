// ============================================================================
//  android_ui.h —— 安卓原生窗口信息（屏幕密度 / 刘海安全区）
//
//  只在安卓（不含 iOS）编译：实现是 platform/android_ui.cpp，只在 Android.mk
//  里列了它。iOS 对应的那套在 platform/ios_entry.c（gdxy2_ios_safe_area）。
//
//  为什么要 JNI：
//    · SDL2 交给 C++ 的窗口尺寸是物理像素，要换算成和 iOS 的 pt 等效的
//      "dp 空间"（= 像素 / density），density 只能从 Resources 拿；
//    · SDL2 不暴露 DisplayCutout（刘海/挖孔/圆角）的安全区，只能自己读
//      View.getRootWindowInsets().getDisplayCutout()。
// ============================================================================
#ifndef GDXY2_ANDROID_UI_H
#define GDXY2_ANDROID_UI_H

#if defined(__ANDROID__) && !defined(GDXY2_IOS)

namespace androidui {

// 屏幕物理尺寸（像素，按当前方向；拿不到返回 0）与屏幕密度（dpi/160，如 2.75）
void QueryScreen(int* outW, int* outH, float* outDensity);

// 刘海/挖孔/圆角的安全区（物理像素）。拿不到返回 false（不内缩）。
//   内部会轮询最多约 1 秒，等 View 布局完成、WindowInsets 有值。
bool QuerySafeInsets(int* left, int* right, int* top, int* bottom);

// Window.setAttributes().layoutInDisplayCutoutMode = SHORT_EDGES（API 28+）。
//   调用后画面才会画到刘海那一块（真正的"铺满"），安全区再靠 QuerySafeInsets 让 UI。
//   API < 28 没有这个字段，内部遇到 NoSuchField 直接当成功返回。
bool ApplyCutoutShortEdges();

// 让当前 Activity 自己结束（finishAndRemoveTask，API<21 退化成 finish）。
//   必须在 _exit(0) 之前调用：否则进程一死，ActivityManager 会认为
//   「前台 Activity 所在进程被杀了」，立刻把进程重启起来（logcat 里那行
//   Start proc ... for pre-top-activity），表现就是"点了退出游戏又自己冒出来"。
void FinishActivity();

} // namespace androidui

#endif // __ANDROID__ && !GDXY2_IOS

#endif // GDXY2_ANDROID_UI_H
