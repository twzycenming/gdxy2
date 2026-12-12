#pragma once
// ============================================================================
//  SystemWindow.h -- 系统设置窗（lua 界面\窗口\界面\界面_系统.lua）
//
//  441x394，背景 gires2/0x22429D80.tcp（背景图自带各选项文字标签，lua 不再建文本）
//    · 关闭按钮      右上角（lua 创建关闭按钮() 默认 -26,0）
//    · 音量滑块      156,150,215,18（滑块按钮 gires/0x94BCD6F0.tcp，7x18）
//    · 10 个多选按钮 30x28 命中盒，精灵 ui/duoxuank.tcp 19x19 + 选中叠 √
//        音乐音量(133,109)  音效音量(268,109)
//        切磋开关(133,181)  消息接收(133,215)  接受物品(133,249)
//        好友开关(133,283)  接受组队(133,316)
//        拒绝陌生人信息(268,181)  关闭当前聊天框(268,249)  全屏法术开关(268,283)
//    · 分辨率 3 选 1（新增，替代底部 3 个 HUD 改大小按钮）
//        640x480 / 800x600 / 1024x600，位于系统窗底部空白区 (y=350)，
//        单选互斥；点击后由本窗直接 SDL_SetWindowSize，尺寸事件统一重排 UI。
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

struct RoleInfo;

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
    // 自检入口：GDXY2_SYSRES=0/1/2 直接切三档分辨率
    void SelectResolutionForTest(int idx) { SelectResolution(idx, true); }
    // 自检入口：GDXY2_SYSLAUNCH=0/1 直接走「多开外壳」复选框的同一入口（写 gdxy2.ini [Launcher] Enable）
    void SetLauncherForTest(bool on) { OnToggleLauncher(on); }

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
    void OnSliderChange(int v);       // lua 滚动事件(x,y,v)

    // 分辨率三选一（640x480 / 800x600 / 1024x600）
    // lua 顶部曾保留「全屏模式/窗口模式」占位，当前版本改为系统窗内单选，
    // 不再占用底部 HUD 按钮。
    void BuildResolutionButtons(SDL_Renderer* r);
    void LayoutResolution();
    void SyncResolutionFromSize(int w, int h);
    void SelectResolution(int idx, bool apply);

    int  SliderValue() const { return sliderValue_; }
    void SetSliderValue(int v);

    void LayoutQuit();                // 退出按钮定位（右下空白区）
    void LayoutMobile();              // 移动端「边距调节」按钮定位（左下空白区）

private:
    RoleInfo* role_ = nullptr;
    SDL_Renderer* r_ = nullptr;

    Was panelWas_;
    Was knobWas_;

    std::unique_ptr<MultiSelectButton> closeBtn_;
    std::vector<std::unique_ptr<MultiSelectButton>> checks_;   // 顺序同 lua 表
    std::vector<std::string> keys_;

    // 多开外壳开关（面板预留写死的 10 个标签之外新增，标签由本窗自己画）
    //   读写 gdxy2.ini [Launcher] Enable，和启动时 main.cpp 读的是同一个键；
    //   改动下次启动生效（关掉后外壳不再建，重新打开需要有外壳才能点，所以这里必须能开）。
    std::unique_ptr<MultiSelectButton> launcherCheck_;

    // 分辨率单选（复用 lua 多选按钮控件，互斥选中）
    std::vector<std::unique_ptr<MultiSelectButton>> resChecks_;
    int  resIndex_ = 1;               // 0=640x480 1=800x600 2=1024x600
    SDL_Window* window_ = nullptr;    // 由 RunGame 注入，不持有所有权

    // 滑块（lua 创建水平滚动条）
    SDL_Rect sliderRect_{ 0, 0, 215, 18 };
    int  sliderValue_ = 127;          // 0..127
    bool sliderDrag_ = false;

    // 退出游戏按钮：右列 y=316 那排本来是空白（左列同排是「接受组队」），
    //   背景图这块没有标签，底面/边框/文字全部自己画。
    SDL_Rect  quitRect_{ 0, 0, 0, 0 };
    bool      quitHover_ = false;
    bool      quitArmed_ = false;     // 在按钮内按下，抬起才触发（避免拖窗口误退出）
    std::function<void()> onQuit_;

    // 移动端「边距调节」按钮：左列 y=312 那排「接受组队」复选框左边的空白区
    SDL_Rect  mobileRect_{ 0, 0, 0, 0 };
    bool      mobileHover_ = false;
    bool      mobileArmed_ = false;
    std::function<void()> onMobileLayout_;

    int screenW_ = 0, screenH_ = 0;
};
