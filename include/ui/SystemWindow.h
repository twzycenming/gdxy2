#pragma once
// ============================================================================
//  SystemWindow.h -- 系统设置窗（lua 界面\窗口\界面\界面_系统.lua）
//
//  441x394，背景 gires2/0x22429D80.tcp（背景图自带各选项文字标签，lua 不再建文本）
//    · 关闭按钮      右上角（lua 创建关闭按钮() 默认 -26,0）
//    · 音量滑块      156,150,215,18（滑块按钮 gires/0x94BCD6F0.tcp，7x18）
//    · 顶部 2 个互斥单选按钮（对齐 lua 注释掉的两项，PC 显示）：
//        全屏模式(133,43) / 窗口模式(268,43)
//        全屏只在本次运行生效；窗口模式恢复 gdxy2.ini [Display] 当前分辨率；
//        启动固定窗口模式，全屏状态不落盘，退出重进仍为窗口模式。
//    · 11 个多选按钮 30x28 命中盒，精灵 ui/duoxuank.tcp 19x19 + 选中叠 √
//        场景特效(133,76，位于「场景特效」文字右侧、全屏模式单选按钮下方)
//        音乐音量(133,109)  音效音量(268,109)
//        切磋开关(133,181)  消息接收(133,215)  接受物品(133,249)
//        好友开关(133,283)  接受组队(133,316)
//        拒绝陌生人信息(268,181)  关闭当前聊天框(268,249)  全屏法术开关(268,283)
//    · 分辨率下拉框（新增，替代底部 3 个 HUD 改大小按钮）
//        640x480 / 800x600 / 1024x600 / 1024x768 / 1366x768，框在底部空白区 (y=349)，
//        点开向上弹出列表（向下会超出面板 394 的下沿）；选完直接改窗口，尺寸事件统一重排 UI。
//        原来是三个互斥勾选框，放不下 1024x768 / 1366x768 两档，所以改成下拉框。
//
//  设置落点对齐 lua 服务端（lua-Server\对象\角色\界面.lua:456 角色_设置）：
//    self.设置[k] = v   →  存档 blob 角色.数据.设置.<k>
//    音量为整数（bit7=128 表示"开启"，低 7 位 = 0..127 音量），其余为布尔。
// ============================================================================

#include <SDL2/SDL.h>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "UIWindow.h"
#include "Was.h"
#include "MultiSelectButton.h"
#include "DropDown.h"

struct RoleInfo;
class WasButton;

class SystemWindow : public UIWindow
{
public:
    static const int kPanelW = 441;
    static const int kPanelH = 394;

    SystemWindow();
    ~SystemWindow() override;

    bool Init(SDL_Renderer* r, RoleInfo* role, int screenW = 0, int screenH = 0);

    void SetRole(RoleInfo* role) { role_ = role; }
    // 分辨率单选按钮要直接改 SDL 窗口，由 RunGame 把主窗口指针交进来；
    // 改尺寸后仍走 SDL_WINDOWEVENT_SIZE_CHANGED 统一更新 SCREEN_W/H 和各窗口布局。
    void SetWindow(SDL_Window* w) { window_ = w; }
    void CenterOn(int screenW, int screenH);
    // 自检入口：GDXY2_SYSRES=0..4 直接切下拉框里的某一档分辨率
    void SelectResolutionForTest(int idx) { SelectResolution(idx, true); }
    // 自检入口：GDXY2_SYSDROP=1 打开系统窗时把分辨率下拉框展开（截图核对用）
    void SetResOpenForTest(bool on) { resForceOpen_ = on; resOpen_ = on; resArm_ = -1; resHover_ = -1; }
    // 自检入口：当前选中的是第几档（0=640x480 ... 4=1366x768）
    int  ResIndexForTest() const { return resIndex_; }
    // 自检入口：GDXY2_SYSLAUNCH=0/1 直接走「多开外壳」复选框的同一入口（写 gdxy2.ini [Launcher] Enable）
    void SetLauncherForTest(bool on) { OnToggleLauncher(on); }
    // 场景特效开关回调：RunGame 注入，用于即时加载/清空当前地图的 MapAnim + SceneAni 特效层
    void SetSceneFxHandler(std::function<void(bool)> fn) { onSceneFx_ = std::move(fn); }
    // 自检入口：GDXY2_SYSFULL=1/0 直接走顶部「全屏模式 / 窗口模式」两个单选按钮的同一入口
    void SetFullscreenModeForTest(bool fullscreen);

    // lua 窗口层:打开系统：再次调用就是开关窗口；打开时按 __设置 同步选中态/滑块
    void Toggle(int screenW, int screenH);

    // 退出游戏按钮（本工程新增，lua 原界面没有；安卓端没有任何退出入口）
    //   点击回调由 RunGame 注入：先存档（RoleSaveData）再把 running 置 false。
    //   PC 上同样能用，行为和关窗口一致。
    void SetQuitHandler(std::function<void()> fn) { onQuit_ = std::move(fn); }
    // 自检入口：GDXY2_SYSQUIT=1 直接走按钮的同一入口
    void ClickQuitForTest() { if (onQuit_) onQuit_(); }

    // 移动端「边距调节」按钮（本工程新增，iPhone 刘海屏专用）：
    //   点击后打开单独的 MobileLayoutWindow（调两侧 UI 与屏幕边缘的距离）。
    //   只有注入过回调（= 移动端）才画这个按钮；PC/安卓不注入 → 不显示、不占点击。
    void SetMobileLayoutHandler(std::function<void()> fn) { onMobileLayout_ = std::move(fn); }
    bool HasMobileLayout() const { return (bool)onMobileLayout_; }

    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;
    void Update() override;

    // iOS / 安卓：手指点击兜底。
    //   iOS 真机上 SDL 的「触摸→鼠标」合成常常只发 MOUSEBUTTONDOWN、不发 UP，而本窗的
    //   按钮全是"抬起才触发"（和 lua 按钮:左键弹起一致）→ 手指点复选框/边距调节/退出
    //   一律没反应；更糟的是手指"点一下"会被基类当成双击关窗的两下之一，第二次点直接把
    //   窗口关掉。这里把落在控件上的手指事件自己接住：
    //     按下 → 记下控件并吃掉（基类不会再判双击关窗、也不会开始拖窗）
    //     滑动 >20px → 放弃这次点击，交回基类拖窗
    //     抬起 → 登记"待执行"，150ms 后（Update 里）若鼠标路径没点过同一个控件才执行
    bool HandleFingerDrag(const SDL_Event& e, int screenW, int screenH) override;

protected:
    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;
    void OnMove() override;

private:
    void Layout();
    void SyncFromSettings();          // 打开时同步（lua 打开系统）
    void ApplyAudio();                // lua 滚动事件里 __res:置音乐/音效音量
    void OnToggleKey(const std::string& key, bool on);
    void OnToggleLauncher(bool on);   // 多开外壳开关：写 gdxy2.ini [Launcher] Enable
    void OnToggleFullscreen(bool on); // 顶部「全屏模式」单选按钮
    void OnToggleWindowed(bool on);   // 顶部「窗口模式」单选按钮（恢复 gdxy2.ini 分辨率）
    void ApplyDisplayMode(bool fullscreen); // 实际切换全屏 / 窗口模式
    void SyncDisplayMode();           // 按 SDL 窗口当前全屏状态同步两个单选框
    void OnSliderChange(int v);       // lua 滚动事件(x,y,v)

    // 分辨率：下拉框（PC 端 5 档，向上弹出，见 DrawResolutionDrop）
    //   原来那三个互斥勾选框只能放得下 640x480/800x600/1024x600 三档，
    //   1024x768 与 1366x768 挤不下也选不到，改成下拉框后统一由 kResolutionList 提供。
    void LayoutResolution();
    void SyncResolutionFromSize(int w, int h);
    void SelectResolution(int idx, bool apply);
    void RenderResolutionDrop();
    bool HandleResolutionDrop(const SDL_Event& e, int mx, int my);
    int  ResItemAt(int mx, int my) const;     // 弹出列表里第几项（-1 = 没命中）
    SDL_Rect ResPopupRect() const;

    int  SliderValue() const { return sliderValue_; }
    void SetSliderValue(int v);

    void LayoutQuit();                // 退出按钮定位（右下空白区）
    void LayoutMobile();              // 移动端「边距调节」按钮定位（左下空白区）

    // ---- 控件命中（手指兜底用）----
    // 返回控件 id：10=边距调节 11=退出游戏 20+i=多选项 i 30=关闭
    //              40=分辨率下拉框 60+i=下拉框里第 i 项 50=多开外壳 51=全屏模式 52=窗口模式
    //              31=音量滑块，-1 = 空白
    int  HitControl(int mx, int my) const;
    // 直接执行某个控件的点击（等价于鼠标点它一下，不走按下/抬起状态机）
    void FireControl(int id);
    void SetSliderValueFromX(int mx);

private:
    RoleInfo* role_ = nullptr;
    SDL_Renderer* r_ = nullptr;

    Was panelWas_;
    Was knobWas_;
    Was quitWas_;                         // 退出游戏按钮素材：gires4/经典红木/元件按钮/按钮.tcp（85x24，3帧）
    std::unique_ptr<WasButton> quitBtn_;  // 「退出游戏」按钮（与人物属性窗「技能查看」同一素材）
    // 移动端「边距调节」按钮：与「退出游戏」共用 quitWas_ 同一份素材、同一套 WasButton 渲染/交互路径，
    //   所以素材贴图、三帧（常态/悬停/按下）、绘制尺寸（素材 85x24 原尺寸）与退出按钮一定一致。
    std::unique_ptr<WasButton> mobileBtn_;

    std::unique_ptr<MultiSelectButton> closeBtn_;
    std::vector<std::unique_ptr<MultiSelectButton>> checks_;   // 顺序同 lua 表
    std::vector<std::string> keys_;

    // 多开外壳开关（面板预留写死的 10 个标签之外新增，标签由本窗自己画）
    //   读写 gdxy2.ini [Launcher] Enable，和启动时 main.cpp 读的是同一个键；
    //   改动下次启动生效（关掉后外壳不再建，重新打开需要有外壳才能点，所以这里必须能开）。
    std::unique_ptr<MultiSelectButton> launcherCheck_;
    std::function<void(bool)> onSceneFx_; // 场景特效开关变化回调（加载/停止地图特效动画）

    // 顶部两个互斥单选按钮（对齐 lua 界面_系统.lua 中被注释的两项）：
    //   全屏模式(133,43) / 窗口模式(268,43)，背景图自带文字标签；
    //   窗口模式恢复 gdxy2.ini [Display] Width/Height 保存的分辨率。
    //   不持久化全屏状态：每次启动固定从窗口模式开始。
    std::unique_ptr<MultiSelectButton> fullscreenCheck_;
    std::unique_ptr<MultiSelectButton> windowedCheck_;

    // 分辨率下拉框（背景图底部空白区，自带标签由本窗画）
    //   resBox_ = 收起状态下那个显示当前分辨率的长条；展开的列表从它上面往上弹。
    //   列表素材/配色/行命中统一走公共 DropDownMenu（和主界面左下角频道下拉同一份 border.tcp）
    SDL_Rect resBox_{ 0, 0, 0, 0 };
    DropDownMenu resDrop_;
    bool     resOpen_    = false;     // 列表是否展开
    bool     resForceOpen_ = false;   // 仅自检用：GDXY2_SYSDROP 打开后保持展开
    int      resArm_     = -1;        // 在某一项上按下（抬起还在同一项才真正选）
    int      resHover_   = -1;        // 鼠标悬停在列表第几项
    bool     resBoxHover_ = false;
    int  resIndex_ = 1;               // 见 SystemWindow.cpp 的 kResolutionList
    SDL_Window* window_ = nullptr;    // 由 RunGame 注入，不持有所有权

    // 滑块（lua 创建水平滚动条）
    SDL_Rect sliderRect_{ 0, 0, 215, 18 };
    int  sliderValue_ = 127;          // 0..127
    bool sliderDrag_ = false;

    // 退出游戏按钮：PC 端放在「分辨率」那一行、缩小后的下拉框右侧；
    //   素材改用人物属性窗「技能查看」同款红木中按钮（85x24 三帧）。
    SDL_Rect  quitRect_{ 0, 0, 0, 0 };
    std::function<void()> onQuit_;

    // 移动端「边距调节」按钮：左列 y=312 那排「接受组队」复选框左边的空白区。
    //   w/h 在 LayoutMobile 里直接取 quitRect_ 的宽高（86x24），y 也取退出按钮的 y，
    //   保证两个按钮同高同一行；绘制由 mobileBtn_ 按素材原尺寸完成。
    SDL_Rect  mobileRect_{ 0, 0, 0, 0 };
    std::function<void()> onMobileLayout_;

    int screenW_ = 0, screenH_ = 0;

    // ---- 手指点击兜底（iOS 触摸→鼠标合成缺 UP）----
    int    fingerBtn_     = -1;    // 手指按下时命中的控件 id（-1 = 没按在控件上）
    int    fingerStartX_  = 0;
    int    fingerStartY_  = 0;
    int    fingerPendBtn_ = -1;    // 手指已抬起、等兜底执行的控件 id
    Uint32 fingerUpTick_  = 0;
    int    lastClickId_   = -1;    // 鼠标路径最后一次点中的控件 id（用来避免重复执行）
    Uint32 lastClickTick_ = 0;
};
