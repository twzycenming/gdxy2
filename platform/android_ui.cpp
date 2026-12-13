// ============================================================================
//  platform/android_ui.cpp —— 安卓原生窗口信息（屏幕密度 / 刘海安全区）
//
//  只在 Android.mk 里编译（iOS 的 CMakeLists 不收这个文件），
//  所以整份实现都在 __ANDROID__ && !GDXY2_IOS 里。
//
//  ● 屏幕密度：SDL2 的安卓后端给 C++ 的窗口尺寸是物理像素（2400x1080），
//    而 iOS 那边 SDL_GetWindowSize 给的是 pt（852x393）。引擎的 UI 是按
//    "800x600 那个量级" 排版的，直接吃物理像素字会小到看不清，
//    所以 main.cpp 用 像素 / density 得到一块和 iOS 等效的 dp 画布。
//  ● 刘海安全区：SDL 不暴露 DisplayCutout，这里用 JNI 读
//    View.getRootWindowInsets().getDisplayCutout()，拿 safeInset*（物理像素）。
//  ● 挖孔/刘海铺满：老版 SDL 的 Java 全屏分支只设 systemUiVisibility，
//    没设 layoutInDisplayCutoutMode，默认 DEFAULT 会让刘海那块留黑。
//    这里补一次 SHORT_EDGES（API 28+，更老的系统没有这个字段，安全跳过）。
// ============================================================================
#if defined(__ANDROID__) && !defined(GDXY2_IOS)

#include "android_ui.h"

#include <jni.h>
#include <SDL.h>
#include <SDL_system.h>
#include <android/log.h>

#define AUI_LOG(...) __android_log_print(ANDROID_LOG_INFO, "gdxy2log", __VA_ARGS__)

namespace androidui {
namespace {

JNIEnv* Env()
{
    return (JNIEnv*)SDL_AndroidGetJNIEnv();
}

// 取方法：类/方法不存在（老系统缺 API）时清掉异常，返回 nullptr
jmethodID FindMethod(JNIEnv* e, jobject obj, const char* name, const char* sig)
{
    if (!e || !obj || !name || !sig) return nullptr;
    jclass c = e->GetObjectClass(obj);
    if (!c) return nullptr;
    jmethodID m = e->GetMethodID(c, name, sig);
    e->DeleteLocalRef(c);
    if (e->ExceptionCheck()) { e->ExceptionClear(); return nullptr; }
    return m;
}

jfieldID FindField(JNIEnv* e, jobject obj, const char* name, const char* sig)
{
    if (!e || !obj || !name || !sig) return nullptr;
    jclass c = e->GetObjectClass(obj);
    if (!c) return nullptr;
    jfieldID f = e->GetFieldID(c, name, sig);
    e->DeleteLocalRef(c);
    if (e->ExceptionCheck()) { e->ExceptionClear(); return nullptr; }
    return f;
}

// Activity.getWindow()
jobject GetWindow(JNIEnv* e, jobject activity)
{
    jmethodID m = FindMethod(e, activity, "getWindow", "()Landroid/view/Window;");
    if (!m) return nullptr;
    jobject w = e->CallObjectMethod(activity, m);
    if (e->ExceptionCheck()) { e->ExceptionClear(); return nullptr; }
    return w;
}

// Window.getDecorView()
jobject GetDecorView(JNIEnv* e, jobject window)
{
    jmethodID m = FindMethod(e, window, "getDecorView", "()Landroid/view/View;");
    if (!m) return nullptr;
    jobject v = e->CallObjectMethod(window, m);
    if (e->ExceptionCheck()) { e->ExceptionClear(); return nullptr; }
    return v;
}

int CallInt(JNIEnv* e, jobject obj, const char* name)
{
    jmethodID m = FindMethod(e, obj, name, "()I");
    if (!m) return 0;
    jint v = e->CallIntMethod(obj, m);
    if (e->ExceptionCheck()) { e->ExceptionClear(); return 0; }
    return (int)v;
}

// 读一次 DisplayCutout，成功（对象存在）返回 true
bool ReadCutoutOnce(JNIEnv* e, jobject decor, int* l, int* r, int* t, int* b)
{
    jmethodID mIns = FindMethod(e, decor, "getRootWindowInsets", "()Landroid/view/WindowInsets;");
    if (!mIns) return false;                       // API 23 以下没有 → 当没有刘海
    jobject ins = e->CallObjectMethod(decor, mIns);
    if (e->ExceptionCheck()) { e->ExceptionClear(); return false; }
    if (!ins) return false;                        // 视图还没布局好

    bool ok = false;
    jmethodID mCut = FindMethod(e, ins, "getDisplayCutout", "()Landroid/view/DisplayCutout;");
    if (mCut)
    {
        jobject cut = e->CallObjectMethod(ins, mCut);
        if (e->ExceptionCheck()) { e->ExceptionClear(); cut = nullptr; }
        if (cut)
        {
            ok = true;
            if (l) *l = CallInt(e, cut, "getSafeInsetLeft");
            if (r) *r = CallInt(e, cut, "getSafeInsetRight");
            if (t) *t = CallInt(e, cut, "getSafeInsetTop");
            if (b) *b = CallInt(e, cut, "getSafeInsetBottom");
            e->DeleteLocalRef(cut);
        }
    }
    e->DeleteLocalRef(ins);
    return ok;
}

} // namespace

void QueryScreen(int* outW, int* outH, float* outDensity)
{
    if (outW) *outW = 0;
    if (outH) *outH = 0;
    if (outDensity) *outDensity = 0.0f;

    JNIEnv* e = Env();
    jobject act = (jobject)SDL_AndroidGetActivity();
    if (!e || !act) return;

    jobject res = nullptr;
    if (jmethodID m = FindMethod(e, act, "getResources", "()Landroid/content/res/Resources;"))
    {
        res = e->CallObjectMethod(act, m);
        if (e->ExceptionCheck()) { e->ExceptionClear(); res = nullptr; }
    }
    if (!res) return;

    jobject dm = nullptr;
    if (jmethodID m = FindMethod(e, res, "getDisplayMetrics", "()Landroid/util/DisplayMetrics;"))
    {
        dm = e->CallObjectMethod(res, m);
        if (e->ExceptionCheck()) { e->ExceptionClear(); dm = nullptr; }
    }
    e->DeleteLocalRef(res);
    if (!dm) return;

    if (outW) { jfieldID f = FindField(e, dm, "widthPixels", "I");  if (f) *outW = (int)e->GetIntField(dm, f); }
    if (outH) { jfieldID f = FindField(e, dm, "heightPixels", "I"); if (f) *outH = (int)e->GetIntField(dm, f); }
    if (outDensity)
    {
        jfieldID f = FindField(e, dm, "density", "F");
        if (f) *outDensity = (float)e->GetFloatField(dm, f);
    }
    e->DeleteLocalRef(dm);

    AUI_LOG("[AU] 屏幕 %dx%d 密度 %.2f", outW ? *outW : 0, outH ? *outH : 0,
            outDensity ? *outDensity : 0.0f);
}

bool QuerySafeInsets(int* left, int* right, int* top, int* bottom)
{
    if (left) *left = 0;
    if (right) *right = 0;
    if (top) *top = 0;
    if (bottom) *bottom = 0;

    JNIEnv* e = Env();
    jobject act = (jobject)SDL_AndroidGetActivity();
    if (!e || !act) return false;

    jobject win = GetWindow(e, act);
    if (!win) return false;
    jobject decor = GetDecorView(e, win);
    e->DeleteLocalRef(win);
    if (!decor) return false;

    // 视图/Insets 有时要到第一帧之后才有值：轮询 20 次（最多约 1 秒）。
    //   这段发生在进游戏之前（启动进度条之后），最多多等 1 秒，且只跑一次。
    bool ok = false;
    for (int i = 0; i < 20 && !ok; ++i)
    {
        int l = 0, r = 0, t = 0, b = 0;
        ok = ReadCutoutOnce(e, decor, &l, &r, &t, &b);
        if (ok) { if (left) *left = l; if (right) *right = r; if (top) *top = t; if (bottom) *bottom = b; }
        else     SDL_Delay(50);
    }
    e->DeleteLocalRef(decor);

    AUI_LOG("[AU] 刘海安全区 %s 左=%d 右=%d 上=%d 下=%d", ok ? "有" : "无",
            left ? *left : 0, right ? *right : 0, top ? *top : 0, bottom ? *bottom : 0);
    return ok;
}

bool ApplyCutoutShortEdges()
{
    JNIEnv* e = Env();
    jobject act = (jobject)SDL_AndroidGetActivity();
    if (!e || !act) return false;

    jobject win = GetWindow(e, act);
    if (!win) return false;

    jmethodID mAttr = FindMethod(e, win, "getAttributes", "()Landroid/view/WindowManager$LayoutParams;");
    if (!mAttr) { e->DeleteLocalRef(win); return false; }
    jobject lp = e->CallObjectMethod(win, mAttr);
    if (e->ExceptionCheck() || !lp) { e->ExceptionClear(); e->DeleteLocalRef(win); return false; }

    // LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES = 1（API 28+ 才有这个字段）
    bool ok = false;
    jfieldID f = FindField(e, lp, "layoutInDisplayCutoutMode", "I");
    if (f)
    {
        e->SetIntField(lp, f, 1);
        jmethodID mSet = FindMethod(e, win, "setAttributes", "(Landroid/view/WindowManager$LayoutParams;)V");
        if (mSet) { e->CallVoidMethod(win, mSet, lp); ok = true; }
        if (e->ExceptionCheck()) { e->ExceptionClear(); ok = false; }
    }
    e->DeleteLocalRef(lp);
    e->DeleteLocalRef(win);

    AUI_LOG("[AU] 刘海铺满 layoutInDisplayCutoutMode=SHORT_EDGES → %s（老系统没有该字段，忽略）",
            ok ? "已设置" : "跳过");
    return ok;
}

void FinishActivity()
{
    JNIEnv* e = Env();
    jobject act = (jobject)SDL_AndroidGetActivity();
    if (!e || !act) { AUI_LOG("[AU] 结束 Activity：拿不到 JNIEnv/Activity"); return; }

    bool ok = false;
    // finishAndRemoveTask：API 21+ —— 连最近任务里那条一起移除，桌面不会留"上次的卡"
    if (jmethodID m = FindMethod(e, act, "finishAndRemoveTask", "()V"))
    {
        e->CallVoidMethod(act, m);
        if (e->ExceptionCheck()) e->ExceptionClear(); else ok = true;
    }
    if (!ok)
    {
        if (jmethodID m = FindMethod(e, act, "finish", "()V"))
        {
            e->CallVoidMethod(act, m);
            if (e->ExceptionCheck()) e->ExceptionClear(); else ok = true;
        }
    }
    AUI_LOG("[AU] 结束 Activity finishAndRemoveTask/finish → %s", ok ? "已调用" : "失败");
}

} // namespace androidui

#endif // __ANDROID__ && !GDXY2_IOS
