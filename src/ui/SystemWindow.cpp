#include "ui/SystemWindow.h"

#include "ui/UiDraw.h"
#include "ui/TextRender.h"
#include "ui/WasButton.h"
#include "core/DatabaseInit.hpp"
#include "core/RoleGrowth.hpp"
#include "audio/bgm_player.h"
#include "utils.hpp"
#include "../../platform/platform.h"   // plat::WindowNativeHandle
#include "DkLauncher.h"   // JcResizeGameWindow：多开外壳里改分辨率要连外壳一起改
#include "core/IniConfig.h"   // 分辨率选择写入 gdxy2.ini [Display] Width/Height；多开外壳写 [Launcher] Enable
#include "ChatBox.h"          // 多开外壳开关切换后的提示（聊天框黄字）
#include "ui/MobileSafeArea.hpp"   // ui::IsMobileUI()：移动端隐藏分辨率三档、按钮下移到分辨率那一行
#if defined(_WIN32)
#include <SDL2/SDL_syswm.h>   // 只有 Win32 才有 WM（HWND/SetParent）；iOS/安卓没有
                              //   注意：iOS 上这个头会 typedef struct _UIWindow UIWindow，
                              //   和本项目的 C++ 类 UIWindow 撞名，编译直接报 typedef 重定义
#endif

#include <algorithm>
#include <fstream>
#include <iterator>

namespace
{

bool ReadLooseRes(const char* rel, std::vector<uint8_t>& out)
{
    std::ifstream in(ResDataPathGbk(rel).c_str(), std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return !out.empty();
}

// ---- 设置存取：对齐 lua-Server\对象\角色\界面.lua:456 角色_设置 ----
const LuaValue* FindSetting(const RoleInfo* role, const std::string& key)
{
    if (!role || !role->data.Has("设置")) return nullptr;
    const auto& t = role->data.AsTable().find("设置")->second;
    if (t.type != LuaValue::Type::Table) return nullptr;
    auto it = t.AsTable().find(key);
    return (it == t.AsTable().end()) ? nullptr : &it->second;
}

long long GetSettingNum(const RoleInfo* role, const std::string& key, long long def)
{
    const LuaValue* v = FindSetting(role, key);
    if (!v) return def;
    if (v->type == LuaValue::Type::Number) return v->num;
    if (v->type == LuaValue::Type::Bool)   return v->b ? 1 : 0;
    return def;
}

bool GetSettingBool(const RoleInfo* role, const std::string& key, bool def)
{
    const LuaValue* v = FindSetting(role, key);
    if (!v) return def;
    if (v->type == LuaValue::Type::Bool)   return v->b;
    if (v->type == LuaValue::Type::Number) return v->num != 0;
    return def;
}

void SetSettingNum(RoleInfo* role, const std::string& key, long long num)
{
    if (!role) return;
    if (!role->data.Has("设置")) role->data.Set("设置", LuaValue::Tab());
    role->data.AsTable()["设置"].Set(key, LuaValue::Num(num));
}

void SetSettingBool(RoleInfo* role, const std::string& key, bool b)
{
    if (!role) return;
    if (!role->data.Has("设置")) role->data.Set("设置", LuaValue::Tab());
    role->data.AsTable()["设置"].Set(key, LuaValue::Bool(b));
}

// lua 音量口径：bit7=128 表示开启，低 7 位 0..127
int  VolEnabled(long long v) { return (int)(v & 128); }
int  VolValue(long long v)   { return (int)(v & 127); }

// 分辨率档位（下拉框，替代原来的 3 个互斥勾选框：那三个放不下 1024x768 / 1366x768）
//   前 3 档顺序与旧的单选索引完全一致（GDXY2_SYSRES=0/1/2 与已有存档不受影响）。
const int kResCount = 5;
const int kResolutionW[kResCount] = { 640, 800, 1024, 1024, 1366 };
const int kResolutionH[kResCount] = { 480, 600, 600,  768,  768 };
const char* kResolutionText[kResCount] = { "640x480", "800x600", "1024x600", "1024x768", "1366x768" };
// 下拉框（收起状态那条）相对系统窗左上角；弹出列表从它上沿往上长（向下会超出面板 394 下沿）
const int kResBoxX = 92, kResBoxY = 349, kResBoxW = 128, kResBoxH = 26, kResRowH = 24;

} // namespace

SystemWindow::SystemWindow() = default;

SystemWindow::~SystemWindow()
{
    checks_.clear();
    fullscreenCheck_.reset();
    windowedCheck_.reset();
    closeBtn_.reset();
    quitBtn_.reset();
    quitWas_.Destroy();
    panelWas_.Destroy();
    knobWas_.Destroy();
}

bool SystemWindow::Init(SDL_Renderer* r, RoleInfo* role, int screenW, int screenH)
{
    r_ = r;
    role_ = role;
    screenW_ = screenW;
    screenH_ = screenH;

    std::vector<uint8_t> buf;
    if (!ReadLooseRes("gires2/0x22429D80.tcp", buf)) return false;
    if (!panelWas_.LoadFromMemory(r, buf.data(), buf.size())) return false;

    buf.clear();
    if (ReadLooseRes("gires/0x94BCD6F0.tcp", buf))
        knobWas_.LoadFromMemory(r, buf.data(), buf.size());

    // 退出游戏按钮：改用人物属性窗「技能查看」同款红木中按钮素材
    //   gires4/经典红木/元件按钮/按钮.tcp（85x24，3 帧：常态/按下/经过）
    buf.clear();
    quitWas_.Destroy();
    if (ReadLooseRes("gires4/经典红木/元件按钮/按钮.tcp", buf))
        quitWas_.LoadFromMemory(r, buf.data(), buf.size());
    quitBtn_.reset();
    if (quitWas_.GetWidth() > 0)
    {
        quitBtn_ = std::make_unique<WasButton>();
        if (!quitBtn_->InitFromSprite(r, &quitWas_))
            quitBtn_.reset();
    }
    if (!quitBtn_)
    {
        quitBtn_ = std::make_unique<WasButton>();
        if (!quitBtn_->Init(r, ResDataPathGbk("gires4/经典红木/元件按钮/按钮.tcp").c_str()))
            quitBtn_.reset();
    }
    if (quitBtn_)
    {
        quitBtn_->OnClick = [this]() {
            Log("[SYS] 退出游戏按钮 点击 → 保存存档后退出\n");
            if (onQuit_) onQuit_();      // RunGame 注入：RoleSaveData + running=false
        };
    }

    // 关闭按钮：gires4/经典红木/窗口底图/关闭按钮.tcp（23x23，3 帧）
    closeBtn_.reset(new MultiSelectButton());
    closeBtn_->Init(r, MultiSelectButton::Style::Button,
                    "gires4/经典红木/窗口底图/关闭按钮.tcp", "", "", 23, 23);
    closeBtn_->OnClick = [this]() { Close(); };

    // 11 个多选按钮（顺序与 lua 表一致；「场景特效」是顶部新增项，位置对齐背景图文字）
    struct Item { const char* key; int x, y; };
    static const Item kItems[] = {
        { "场景特效",         133, 76  },
        { "音乐音量",         133, 109 },
        { "音效音量",         268, 109 },
        { "切磋开关",         133, 181 },
        { "消息接收",         133, 215 },
        { "接受物品",         133, 249 },
        { "好友开关",         133, 283 },
        { "接受组队",         133, 316 },
        { "拒绝陌生人信息",   268, 181 },
        { "关闭当前聊天框",   268, 249 },
        { "全屏法术开关",     268, 283 },
    };
    checks_.clear();
    keys_.clear();
    for (const Item& it : kItems)
    {
        std::unique_ptr<MultiSelectButton> b(new MultiSelectButton());
        if (!b->Init(r, MultiSelectButton::Style::Checkbox, "ui/duoxuank.tcp"))
            return false;
        const std::string key = it.key;
        b->OnToggle = [this, key](bool on) { OnToggleKey(key, on); };
        checks_.push_back(std::move(b));
        keys_.push_back(key);
    }

    SyncResolutionFromSize(screenW, screenH);

    // 顶部两个互斥单选按钮（全屏模式 / 窗口模式）：
    //   位置和背景图里的烘焙标签对齐（lua 界面_系统.lua 顶部被注释的两项）。
    //   它们不是存档里的 设置 项：全屏只影响当前运行，不写 ini，退出重进固定窗口模式。
    fullscreenCheck_.reset(new MultiSelectButton());
    if (!fullscreenCheck_->Init(r, MultiSelectButton::Style::Checkbox, "ui/duoxuank.tcp"))
        return false;
    fullscreenCheck_->OnToggle = [this](bool on) { OnToggleFullscreen(on); };
    windowedCheck_.reset(new MultiSelectButton());
    if (!windowedCheck_->Init(r, MultiSelectButton::Style::Checkbox, "ui/duoxuank.tcp"))
        return false;
    windowedCheck_->OnToggle = [this](bool on) { OnToggleWindowed(on); };

    // 多开外壳开关（第 11 个多选按钮）：
    //   放在「音效」上方那一行右侧（268, 76）—— 该行左边只有烘焙的「缓存设置」四个字（止于 x≈233），
    //   右边空着，所以复选框和「多开外壳」标签都不压任何烘焙文字；标签由 Render 自绘。
    launcherCheck_.reset(new MultiSelectButton());
    if (!launcherCheck_->Init(r, MultiSelectButton::Style::Checkbox, "ui/duoxuank.tcp"))
        return false;
    launcherCheck_->OnToggle = [this](bool on) { OnToggleLauncher(on); };

    // 分辨率下拉：公共 DropDownMenu（与主界面左下角频道下拉同一份 border.tcp/配色）
    resDrop_.Init(r, "gires/main/border.tcp");
    resDrop_.SetStyle(DropDownMenu::Style{ 14, true, true, false, 12 });
    {
        std::vector<std::string> items;
        for (int i = 0; i < kResCount; ++i) items.emplace_back(kResolutionText[i]);
        resDrop_.SetItems(std::move(items));
    }
    resDrop_.SetSelected(resIndex_);

    const WasFrame* f0 = panelWas_.GetFrame(0);
    windowX = (screenW > 0 && f0) ? (screenW - f0->width) / 2 : 0;
    windowY = (screenH > 0 && f0) ? (screenH - f0->height) / 2 : 0;

    Layout();
    return true;
}

void SystemWindow::CenterOn(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    windowX = (screenW - kPanelW) / 2;
    windowY = (screenH - kPanelH) / 2;
    SyncResolutionFromSize(screenW, screenH);
    resOpen_ = resForceOpen_;         // 换分辨率/换窗口大小后列表一律收起（自检模式除外）
    resArm_  = -1;
    resHover_ = -1;
    Layout();
}

void SystemWindow::Toggle(int screenW, int screenH)
{
    if (IsOpen())
    {
        Close();
        return;
    }
    CenterOn(screenW, screenH);
    SyncFromSettings();
    Open();
}

void SystemWindow::SyncResolutionFromSize(int w, int h)
{
    // 拖拽改变窗口大小时也把最接近的一档点亮（不触发 SDL_SetWindowSize）
    int best = 0;
    long long bestDist = (long long)w * w + (long long)h * h;  // 足够大的初值
    for (int i = 0; i < kResCount; ++i)
    {
        const long long dx = w - kResolutionW[i];
        const long long dy = h - kResolutionH[i];
        const long long d = dx * dx + dy * dy;
        if (d < bestDist)
        {
            bestDist = d;
            best = i;
        }
    }
    resIndex_ = best;
    resDrop_.SetSelected(resIndex_);
}

void SystemWindow::SelectResolution(int idx, bool apply)
{
    if (idx < 0 || idx >= kResCount) return;

    resIndex_ = idx;
    resOpen_  = false;
    resArm_   = -1;
    resDrop_.SetSelected(resIndex_);

    if (!apply) return;
    if (!window_)
    {
        Log("[SYS] 分辨率=%s 未注入 SDL_Window，跳过\n", kResolutionText[idx]);
        return;
    }

    // 与原来的底部 HUD 按钮一致：后续 SDL_WINDOWEVENT_SIZE_CHANGED 统一更新
    // SCREEN_W/H、GameUI 和各窗口 CenterOn。
    // 多开外壳里游戏窗口已被 SetParent 成外壳的 WS_CHILD 子窗口，
    // SDL_SetWindowSize 在这种窗口上改不动 HWND，所以先让外壳连"壳"一起改；
    // 单开（没跑外壳）时返回 0，照旧走 SDL。
    // 任意标签都能改：外壳收到请求后会把「自己 + 所有标签窗口」统一成这个尺寸。
    HWND gameWnd = (HWND)plat::WindowNativeHandle(window_);

    int res = 0;
    if (gameWnd)
        res = JcResizeGameWindowEx(gameWnd, kResolutionW[idx], kResolutionH[idx]);
    if (res == 0)
    {
        res = JcResizeGameWindow(kResolutionW[idx], kResolutionH[idx]);
    }
    if (res == 0)
        SDL_SetWindowSize(window_, kResolutionW[idx], kResolutionH[idx]);
    Log("[SYS] 分辨率 -> %dx%d\n", kResolutionW[idx], kResolutionH[idx]);

    // 记住这一档：写进 exe 同目录的 gdxy2.ini
    //   [Display] Width / Height —— 下次启动进游戏时按它调整窗口（登录/创建角色页不受影响）
    const bool savedW = IniConfig::SetInt("gdxy2.ini", "Display", "Width",  kResolutionW[idx]);
    const bool savedH = IniConfig::SetInt("gdxy2.ini", "Display", "Height", kResolutionH[idx]);
    Log("[SYS] 分辨率写入 gdxy2.ini [Display] Width=%d Height=%d → %s\n",
        kResolutionW[idx], kResolutionH[idx], (savedW && savedH) ? "成功" : "失败（只影响下次启动）");
}

void SystemWindow::LayoutResolution()
{
    // 移动端整行不显示（改窗口大小对手机没有意义，那个下拉框反而是误点源）；
    //   这一行腾出来放「边距调节」（左）和「退出游戏」（右），PC 端坐标一律不变。
    if (ui::IsMobileUI())
    {
        resBox_ = SDL_Rect{ 0, 0, 0, 0 };      // w=0 → 不画也不可点
        resDrop_.SetPopupRect(SDL_Rect{ 0, 0, 0, 0 }, kResRowH, 0, 1);
        resOpen_ = false;
        return;
    }
    resBox_ = SDL_Rect{ windowX + kResBoxX, windowY + kResBoxY, kResBoxW, kResBoxH };
    // 弹出列表从触发框上沿往上弹（面板下沿只有 394，向下会被截断）
    const SDL_Rect popup{ resBox_.x, resBox_.y - kResCount * kResRowH,
                          resBox_.w, kResCount * kResRowH };
    resDrop_.SetPopupRect(popup, kResRowH, 0, 1);
    resDrop_.SetSelected(resIndex_);
}

SDL_Rect SystemWindow::ResPopupRect() const
{
    return resDrop_.PopupRect();
}

int SystemWindow::ResItemAt(int mx, int my) const
{
    if (!resOpen_ || resBox_.w <= 0) return -1;
    return resDrop_.RowAt(mx, my);
}

// 画「分辨率」标题 + 收起态长条 + （展开时）向上的选项列表
//   长条框和弹出列表统一用公共下拉框素材（gires/main/border.tcp 九宫 + 黑底），
//   与主界面左下角频道下拉框同源。
void SystemWindow::RenderResolutionDrop()
{
    if (resBox_.w <= 0) return;

    TextStyle head;
    head.size   = 14;
    head.bold   = true;
    head.shadow = true;
    head.color  = SDL_Color{ 187, 165, 75, 255 };
    TextRender::Get().Draw("分辨率", windowX + 30, windowY + 356, head);

    // ---- 收起态长条：公共下拉框外框 + 当前分辨率 + 右侧下三角 ----
    const SDL_Rect b = resBox_;
    const bool hov = resBoxHover_ || resOpen_;
    resDrop_.RenderFrame(r_, b, hov);

    TextStyle lab;
    lab.size   = 14;
    lab.bold   = false;
    lab.shadow = true;
    lab.color  = SDL_Color{ 240, 230, 190, 255 };
    TextRender::Get().Draw(kResolutionText[resIndex_], b.x + 12, b.y + 5, lab);

    {
        const int cx = b.x + b.w - 16, cy = b.y + b.h / 2;
        for (int i = 0; i < 5; ++i)
            UiDraw::Fill(r_, cx - (4 - i), cy - 3 + i, (4 - i) * 2 + 1, 1, 236, 214, 150, 255);
    }

    if (!resOpen_) return;

    // ---- 展开的列表：公共下拉框（border.tcp + 黑底 + 悬停青 + 选中淡金）----
    resDrop_.SetSelected(resIndex_);
    resDrop_.SetHover(resHover_);
    resDrop_.RenderPopup(r_);
}

// 下拉框的鼠标处理：必须在「其它控件」之前调用 —— 列表展开时它盖在开关上面
bool SystemWindow::HandleResolutionDrop(const SDL_Event& e, int mx, int my)
{
    if (resBox_.w <= 0) return false;

    const bool inBox = mx >= resBox_.x && mx < resBox_.x + resBox_.w &&
                       my >= resBox_.y && my < resBox_.y + resBox_.h;
    const int  item  = ResItemAt(mx, my);

    if (e.type == SDL_MOUSEMOTION)
    {
        resBoxHover_ = inBox;
        resHover_    = item;
        return false;                     // 只是悬停：不吞事件，让别的控件照常高亮
    }
    if (e.type != SDL_MOUSEBUTTONDOWN && e.type != SDL_MOUSEBUTTONUP) return false;
    if (e.button.button != SDL_BUTTON_LEFT) return false;

    if (e.type == SDL_MOUSEBUTTONDOWN)
    {
        if (inBox) { resOpen_ = !resOpen_; resArm_ = -1; return true; }
        if (item >= 0) { resArm_ = item; return true; }
        if (resOpen_) { resOpen_ = false; resArm_ = -1; return true; }   // 点列表外 → 收起并吃掉这一下
        return false;
    }

    // MOUSEBUTTONUP：抬起时还在同一项才真正切换（与项目里其它按钮的口径一致）
    const int armed = resArm_;
    resArm_ = -1;
    if (item >= 0 || inBox)
    {
        if (armed >= 0 && armed == item) SelectResolution(item, true);
        return true;
    }
    return false;
}

void SystemWindow::Layout()
{
    if (closeBtn_)
        closeBtn_->SetBounds(windowX + kPanelW - 26, windowY + 2, 23, 23);

    struct Item { int x, y; };
    static const Item kPos[] = {
        { 133, 76 },
        { 133, 109 }, { 268, 109 }, { 133, 181 }, { 133, 215 }, { 133, 249 },
        { 133, 283 }, { 133, 316 }, { 268, 181 }, { 268, 249 }, { 268, 283 },
    };
    for (size_t i = 0; i < checks_.size() && i < 11; ++i)
        checks_[i]->SetBounds(windowX + kPos[i].x, windowY + kPos[i].y, 30, 28);

    // 顶部「全屏模式 / 窗口模式」单选按钮：位置对齐 lua 表里被注释的两项。
    // 移动端固定全屏且没有「返回 ini 分辨率」的概念，整行不显示（PC 端保持原坐标）。
    const bool mobile = ui::IsMobileUI();
    if (fullscreenCheck_)
    {
        fullscreenCheck_->SetVisible(!mobile);
        fullscreenCheck_->SetBounds(windowX + 133, windowY + 43, 30, 28);
    }
    if (windowedCheck_)
    {
        windowedCheck_->SetVisible(!mobile);
        windowedCheck_->SetBounds(windowX + 268, windowY + 43, 30, 28);
    }

    // 多开外壳：右下空位（接受组队那一列的下面，分辨率行 350 之上）
    if (launcherCheck_) launcherCheck_->SetBounds(windowX + 268, windowY + 76, 30, 28);

    LayoutResolution();

    sliderRect_.x = windowX + 156;
    sliderRect_.y = windowY + 150;
    sliderRect_.w = 215;
    sliderRect_.h = 18;

    LayoutQuit();
    LayoutMobile();
}

// 移动端「边距调节」按钮：挪到原来「分辨率」那一行的最左边（该行在移动端已不显示三档勾选），
//   左边缘与原来的"分辨率"标题同一位置；PC 端仍留在左列 y=312。
void SystemWindow::LayoutMobile()
{
    if (ui::IsMobileUI())
    {
        mobileRect_.x = windowX + 26;
        mobileRect_.y = windowY + 350;
        mobileRect_.w = 118;
        mobileRect_.h = 26;
        return;
    }
    mobileRect_.x = windowX + 26;
    mobileRect_.y = windowY + 312;
    mobileRect_.w = 118;
    mobileRect_.h = 26;
}

void SystemWindow::LayoutQuit()
{
    // 与人物属性窗「技能查看」按钮同尺寸：86x24（素材 85x24）
    if (ui::IsMobileUI())
    {
        // 移动端：仍在「分辨率」那一行的右边（原按钮区域 259..415 x 350..376 的中心）
        quitRect_.x = windowX + 294;
        quitRect_.y = windowY + 351;
    }
    else
    {
        // PC：移到「分辨率」那一行、缩小后的下拉框右侧，垂直与 26px 高的下拉框居中对齐
        quitRect_.x = windowX + kResBoxX + kResBoxW + 14;
        quitRect_.y = windowY + kResBoxY + (kResBoxH - 24) / 2;
    }
    quitRect_.w = 86;
    quitRect_.h = 24;
    if (quitBtn_)
        quitBtn_->SetBounds(quitRect_.x, quitRect_.y, quitRect_.w, quitRect_.h);
}

bool SystemWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kPanelW &&
           my >= windowY && my < windowY + kPanelH;
}

bool SystemWindow::IsDragArea(int mx, int my) const
{
    // 全窗空白可拖（lua 窗口口径）：复选框/下拉/音量滑块/退出按钮都会认领按下，
    //   所以滑块那一片不会被窗口拖走。
    return IsInWindow(mx, my);
}

void SystemWindow::OnMove()
{
    Layout();
}

void SystemWindow::SyncFromSettings()
{
    // lua 打开系统：音乐/音效 选中态、滑块位置、8 个开关默认 ~= false
    const long long mv = GetSettingNum(role_, "音乐音量", 127 | 128);
    const long long sv = GetSettingNum(role_, "音效音量", 127 | 128);
    sliderValue_ = VolValue(mv);

    for (size_t i = 0; i < checks_.size(); ++i)
    {
        const std::string& k = keys_[i];
        bool on = false;
        if (k == "音乐音量")      on = VolEnabled(mv) == 128;
        else if (k == "音效音量") on = VolEnabled(sv) == 128;
        else                      on = GetSettingBool(role_, k, true);
        checks_[i]->SetSelected(on, false);
    }

    // 多开外壳：读 ini（不是存档里的 设置），和启动时 main.cpp 的判断同源
    if (launcherCheck_)
    {
        int launcherEn = 1;
        IniConfig::ReadInt("gdxy2.ini", "Launcher", "Enable", &launcherEn);
        launcherCheck_->SetSelected(launcherEn != 0, false);
    }
    // 全屏/窗口单选框：以 SDL 窗口当前实际状态为准（启动后必为窗口模式）
    SyncDisplayMode();
    ApplyAudio();
}

void SystemWindow::ApplyAudio()
{
    const long long mv = GetSettingNum(role_, "音乐音量", 127 | 128);
    const int music = (VolEnabled(mv) == 128) ? VolValue(mv) : 0;
    bgm::set_volume(music);

    // 音效音量：项目里 BattleSfx 只有开关没有音量接口（Mix_Volume 走全局通道），
    // 这里只把设定落库 + 记日志，音量值等后续给 BattleSfx 加接口时再用。
    const long long sv = GetSettingNum(role_, "音效音量", 127 | 128);
    const int sfx = (VolEnabled(sv) == 128) ? VolValue(sv) : 0;
    Log("[SYS] 音乐音量=%d 音效音量=%d\n", music, sfx);
}

void SystemWindow::OnToggleKey(const std::string& key, bool on)
{
    if (key == "音乐音量" || key == "音效音量")
    {
        const std::string vkey = key;
        const long long cur = GetSettingNum(role_, vkey, 127 | 128);
        const long long v = on ? (VolValue(cur) | 128) : VolValue(cur);
        SetSettingNum(role_, vkey, v);
        ApplyAudio();
    }
    else
    {
        // lua: __设置[v[1]] = x  →  __rpc:角色_设置(v[1], x)
        SetSettingBool(role_, key, on);
    }
    Log("[SYS] 设置 %s = %s\n", key.c_str(), on ? "true" : "false");
    if (key == "场景特效" && onSceneFx_) onSceneFx_(on);   // 立即加载/停止地图特效动画
    if (role_) RoleSaveData(*role_);      // 对齐 lua __rpc:角色_设置 → 落库
}

// 多开外壳开关：写 gdxy2.ini [Launcher] Enable（启动时 main.cpp:18991 读同一个键）。
//   · 打开：0 → 1，下次启动会建外壳（带标签条 / 「+」）
//   · 关闭：1 → 0，下次启动就是普通单窗口
//   当前这局已经在跑，外壳进程不受影响；提示里写清楚"重启生效"。
void SystemWindow::OnToggleLauncher(bool on)
{
    const int  next = on ? 1 : 0;
    const bool ok   = IniConfig::SetInt("gdxy2.ini", "Launcher", "Enable", next);
    if (launcherCheck_) launcherCheck_->SetSelected(on, false);   // 自检入口不经过按钮点击，自己同步勾选态
    Log("[SYS] 多开外壳 [Launcher] Enable = %d → 写入 gdxy2.ini %s（重启客户端生效）\n",
        next, ok ? "成功" : "失败");
    ChatBox::Get().Add(ok
        ? (on ? "#Y多开外壳已开启#W（gdxy2.ini [Launcher] Enable = 1），重启客户端生效"
              : "#Y多开外壳已关闭#W（gdxy2.ini [Launcher] Enable = 0），重启客户端生效")
        : "#R写入 gdxy2.ini 失败#W：文件只读或被占用");
}

void SystemWindow::OnToggleFullscreen(bool on)
{
    // 互斥单选：已选中的按钮再点一下不会取消（MultiSelectButton 已把自身切成 false，
    //   这里恢复 true，不触发切换）；点未选中的才切到全屏。
    if (!on)
    {
        if (fullscreenCheck_) fullscreenCheck_->SetSelected(true, false);
        return;
    }
    if (windowedCheck_) windowedCheck_->SetSelected(false, false);
    if (fullscreenCheck_) fullscreenCheck_->SetSelected(true, false);
    ApplyDisplayMode(true);
}

void SystemWindow::OnToggleWindowed(bool on)
{
    if (!on)
    {
        if (windowedCheck_) windowedCheck_->SetSelected(true, false);
        return;
    }
    if (fullscreenCheck_) fullscreenCheck_->SetSelected(false, false);
    if (windowedCheck_) windowedCheck_->SetSelected(true, false);
    ApplyDisplayMode(false);
}

void SystemWindow::SyncDisplayMode()
{
    const bool isFull = window_ &&
        (SDL_GetWindowFlags(window_) & SDL_WINDOW_FULLSCREEN) != 0;
    if (fullscreenCheck_) fullscreenCheck_->SetSelected(isFull, false);
    if (windowedCheck_)   windowedCheck_->SetSelected(!isFull, false);
}

void SystemWindow::SetFullscreenModeForTest(bool fullscreen)
{
    if (fullscreen) OnToggleFullscreen(true);
    else            OnToggleWindowed(true);
}

// 全屏：走无边框桌面全屏（不切换显示器分辨率，画布仍由全局缩放铺满）；
// 窗口：退出全屏后恢复 gdxy2.ini [Display] Width/Height 保存的当前分辨率。
// 全屏状态不写 ini / 存档：退出游戏再进固定从窗口模式开始。
void SystemWindow::ApplyDisplayMode(bool fullscreen)
{
    if (!window_)
    {
        Log("[SYS] 显示模式=%s 未注入 SDL_Window，跳过\n", fullscreen ? "全屏" : "窗口");
        SyncDisplayMode();
        return;
    }

    if (fullscreen)
    {
        if (SDL_SetWindowFullscreen(window_, SDL_WINDOW_FULLSCREEN_DESKTOP) != 0)
            Log("[SYS] 进入全屏失败: %s\n", SDL_GetError());
        else
            Log("[SYS] 显示模式 -> 全屏（桌面全屏，不写配置，下次启动仍为窗口模式）\n");
        SyncDisplayMode();
        return;
    }

    // 先退出全屏；SDL 会恢复进入全屏前的窗口尺寸/位置，下面再按 ini 精确覆盖
    if ((SDL_GetWindowFlags(window_) & SDL_WINDOW_FULLSCREEN) != 0)
        SDL_SetWindowFullscreen(window_, 0);

    int w = 0, h = 0;
    const bool hasW = IniConfig::ReadInt("gdxy2.ini", "Display", "Width",  &w);
    const bool hasH = IniConfig::ReadInt("gdxy2.ini", "Display", "Height", &h);
    if (!hasW || !hasH || w <= 0 || h <= 0)
    {
        w = kResolutionW[resIndex_];
        h = kResolutionH[resIndex_];
    }

    // 与分辨率下拉框同一套改尺寸路径：多开外壳里连壳一起改，单开走 SDL。
    HWND gameWnd = (HWND)plat::WindowNativeHandle(window_);
    int res = 0;
    if (gameWnd) res = JcResizeGameWindowEx(gameWnd, w, h);
    if (res == 0) res = JcResizeGameWindow(w, h);
    if (res == 0) SDL_SetWindowSize(window_, w, h);
    Log("[SYS] 显示模式 -> 窗口，恢复 gdxy2.ini 分辨率 %dx%d（ini 键: W=%d H=%d）\n",
        w, h, hasW ? 1 : 0, hasH ? 1 : 0);
    SyncDisplayMode();
}

void SystemWindow::SetSliderValue(int v)
{
    v = std::max(0, std::min(127, v));
    if (v == sliderValue_) return;
    sliderValue_ = v;
    OnSliderChange(v);
}

void SystemWindow::OnSliderChange(int v)
{
    // lua 滚动事件(x,y,v)：
    //   音乐/音效音量 = v>0 ? v|128 : v（v==0 连开启位一起清）
    const long long nv = (v == 0) ? 0 : (v | 128);
    SetSettingNum(role_, "音乐音量", nv);
    SetSettingNum(role_, "音效音量", nv);

    for (size_t i = 0; i < checks_.size(); ++i)
    {
        if (keys_[i] == "音乐音量" || keys_[i] == "音效音量")
            checks_[i]->SetSelected(VolEnabled(nv) == 128, false);
    }
    ApplyAudio();
    if (role_) RoleSaveData(*role_);      // 一次拖动只落库一次
}

void SystemWindow::Render()
{
    if (!IsOpen() || !r_) return;

    const WasFrame* f0 = panelWas_.GetFrame(0);
    if (f0 && f0->tex)
    {
        const SDL_Rect dst{ windowX, windowY, f0->width, f0->height };
        UiDraw::Blit(r_, f0->tex, nullptr, &dst);
    }

    if (closeBtn_) closeBtn_->Render();

    // 滑块（lua 水平滚动条 215x18，滑块按钮 7x18）
    {
        SDL_Rect groove{ sliderRect_.x, sliderRect_.y + sliderRect_.h / 2 - 2,
                         sliderRect_.w, 4 };
        UiDraw::Fill(r_, groove.x, groove.y, groove.w, groove.h, 60, 45, 30, 220);

        const WasFrame* knob = knobWas_.GetFrame(0);
        int knobW = (knob ? knob->width : 7);
        int x = sliderRect_.x + 3;
        if (knobW < sliderRect_.w)
            x += (sliderRect_.w - knobW - 6) * sliderValue_ / 127;
        const SDL_Rect kd{ x, sliderRect_.y, knobW, (knob ? knob->height : 18) };
        if (knob && knob->tex)
            UiDraw::Blit(r_, knob->tex, nullptr, &kd);
    }

    for (auto& b : checks_) b->Render();
    if (fullscreenCheck_) fullscreenCheck_->Render();
    if (windowedCheck_) windowedCheck_->Render();
    if (launcherCheck_) launcherCheck_->Render();

    // 多开外壳标签（背景图没有这块文字，自己画；和 10 个开关同一套字色）
    {
        TextStyle lab;
        lab.size = 14;
        lab.bold = false;
        lab.color = SDL_Color{ 240, 230, 190, 255 };
        lab.shadow = true;
        TextRender::Get().Draw("多开外壳", windowX + 302, windowY + 82, lab);
    }

    // 分辨率下拉框（含「分辨率」标题 + 展开的列表）：放在最后画，展开的列表才能盖住上面的开关
    //   移动端整行不显示（改窗口尺寸对手机没意义，那一行改成 边距调节 / 退出游戏 两个按钮）
    if (!ui::IsMobileUI()) RenderResolutionDrop();

    // ---- 退出游戏按钮（素材与人物属性窗「技能查看」一致：红木中按钮 85x24 三帧）----
    if (quitBtn_ && onQuit_)
    {
        quitBtn_->Render();
        TextStyle qt;
        qt.size   = 15;
        qt.bold   = true;
        qt.align  = TextAlign::Center;
        qt.color  = SDL_Color{ 187, 165, 75, 255 };   // 对齐属性窗按钮文字色
        qt.shadow = false;
        TextRender::Get().DrawIn("退出游戏", quitBtn_->GetRect(), qt);
    }

    // ---- 移动端「边距调节」按钮（只有注入回调 = 移动端才画）----
    //   对齐「退出游戏」/ lua 创建红木中按钮：改用 gires4/经典红木/元件按钮/按钮.tcp
    //   3 帧 = 常态(0) / 按下(1) / 悬停(2)，先拉伸到 85x26 再按 p1=p2=35 横向拉伸。
    if (mobileRect_.w > 0 && onMobileLayout_)
    {
        const int frame = mobileArmed_ ? 1 : (mobileHover_ ? 2 : 0);
        const WasFrame* mf = quitWas_.GetFrame(frame);
        if (!mf) mf = quitWas_.GetFrame(0);
        if (mf && mf->tex)
        {
            UiDraw::StretchWidthHeight(r_, mf->tex, mf->width, mf->height,
                                      mobileRect_.x, mobileRect_.y,
                                      mobileRect_.w, mobileRect_.h, 35, 35);
        }
        else
        {
            UiDraw::Fill(r_, mobileRect_.x, mobileRect_.y, mobileRect_.w, mobileRect_.h,
                         mobileHover_ ? 96 : 58, mobileHover_ ? 44 : 26, mobileHover_ ? 22 : 15, 235);
            UiDraw::Frame(r_, mobileRect_.x, mobileRect_.y, mobileRect_.w, mobileRect_.h,
                          146, 124, 58);
        }

        TextStyle mt;
        mt.size   = 15;
        mt.bold   = true;
        mt.align  = TextAlign::Center;
        mt.shadow = false;
        mt.color  = SDL_Color{ 187, 165, 75, 255 };   // 红木中按钮文字色 (187,165,75)
        TextRender::Get().DrawIn("边距调节", mobileRect_, mt);
    }
}

bool SystemWindow::HandleEvent(const SDL_Event& e)
{
    bool consumed = UIWindow::HandleEvent(e);
    if (!IsOpen()) return consumed;

    int mx = 0, my = 0;
    if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP)
    {
        mx = e.button.x; my = e.button.y;
    }
    else if (e.type == SDL_MOUSEMOTION)
    {
        mx = e.motion.x; my = e.motion.y;
    }

    // ---- 分辨率下拉框：优先处理（列表展开时它盖在开关上面，点列表不能顺带点开关）----
    if (HandleResolutionDrop(e, mx, my))
    {
        // 展开态下的悬停仍要更新其它控件的高亮？不必：列表已经把这一片盖住了
        if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT)
        {
            lastClickId_ = 40; lastClickTick_ = SDL_GetTicks();
        }
        return true;
    }

    if (closeBtn_) consumed |= closeBtn_->HandleEventAt(e, mx, my);
    for (auto& b : checks_) consumed |= b->HandleEventAt(e, mx, my);
    if (fullscreenCheck_) consumed |= fullscreenCheck_->HandleEventAt(e, mx, my);
    if (windowedCheck_)   consumed |= windowedCheck_->HandleEventAt(e, mx, my);
    if (launcherCheck_) consumed |= launcherCheck_->HandleEventAt(e, mx, my);

    // ---- 退出游戏按钮（必须放在下面「窗口内空白左键吃掉」之前）----
    //   WasButton 自己维护 常态/悬停/按下 三帧（1:1 对齐属性窗「技能查看」按钮的交互）
    if (quitBtn_ && onQuit_)
    {
        consumed |= quitBtn_->HandleEventAt(e, mx, my);
    }

    // ---- 移动端「边距调节」按钮（放在「窗口内空白左键吃掉」之前）----
    if (mobileRect_.w > 0 && onMobileLayout_)
    {
        const bool inMob = mx >= mobileRect_.x && mx < mobileRect_.x + mobileRect_.w &&
                           my >= mobileRect_.y && my < mobileRect_.y + mobileRect_.h;
        if (e.type == SDL_MOUSEMOTION)
        {
            mobileHover_ = inMob;
        }
        else if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT && inMob)
        {
            mobileArmed_ = true;
            consumed = true;
        }
        else if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT)
        {
            const bool fire = mobileArmed_ && inMob;
            mobileArmed_ = false;
            if (inMob) consumed = true;
            if (fire)
            {
                Log("[SYS] 边距调节按钮 点击 → 打开移动端边距调节界面\n");
                onMobileLayout_();
                return true;
            }
        }
    }

    // ---- 音量滑块 ----
    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT)
    {
        if (mx >= sliderRect_.x && mx < sliderRect_.x + sliderRect_.w &&
            my >= sliderRect_.y && my < sliderRect_.y + sliderRect_.h)
        {
            sliderDrag_ = true;
            const int rel = mx - (sliderRect_.x + 3);
            SetSliderValue(rel * 127 / std::max(1, sliderRect_.w - 10));
            consumed = true;
        }
        else if (IsInWindow(mx, my))
        {
            if (!consumed) KeepPendingDrag();   // 空白处：这一下照样能拖窗（滑块那一片前面已吃掉，不会拖）
            consumed = true;      // 窗口内空白左键吃掉，别落到地图
        }
    }
    else if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT)
    {
        if (sliderDrag_) { sliderDrag_ = false; consumed = true; }
    }
    else if (e.type == SDL_MOUSEMOTION && sliderDrag_)
    {
        const int rel = mx - (sliderRect_.x + 3);
        SetSliderValue(rel * 127 / std::max(1, sliderRect_.w - 10));
        consumed = true;
    }

    // 鼠标路径真正点中某个控件的时刻：手指兜底靠它判断"这一下已经被鼠标路径处理过了"，
    //   否则安卓（触摸→鼠标合成完整）会一次点击触发两遍（最明显就是退出游戏按钮/复选框）。
    if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT && consumed && IsInWindow(mx, my))
    {
        const int id = HitControl(mx, my);
        if (id >= 0) { lastClickId_ = id; lastClickTick_ = SDL_GetTicks(); }
    }

    return consumed;
}

// ==================== 手指点击兜底（iOS / 安卓） ====================
// 背景：iOS 真机上 SDL 的触摸→鼠标合成常常只发 MOUSEBUTTONDOWN 不发 UP，
//   而本窗所有按钮都是"抬起才触发"（对齐 lua 按钮:左键弹起）。
//   结果就是「边距调节」/复选框/退出 在手机上怎么点都没反应；
//   更糟的是基类把手指点一下当成"双击关窗"的第一下，第二次点直接把窗口关掉。
//   这里让落在控件上的手指自己走一遍：按下记账 → 抬起登记 → Update 里延迟执行。

int SystemWindow::HitControl(int mx, int my) const
{
    auto inRect = [&](const SDL_Rect& r) {
        return r.w > 0 && mx >= r.x && mx < r.x + r.w && my >= r.y && my < r.y + r.h;
    };
    if (mobileRect_.w > 0 && onMobileLayout_ && inRect(mobileRect_)) return 10;
    if (quitRect_.w   > 0 && onQuit_         && inRect(quitRect_))   return 11;
    // 分辨率下拉框：展开时列表在最上层，先于下面的开关判定
    if (resOpen_)
    {
        const int it = ResItemAt(mx, my);
        if (it >= 0) return 60 + it;
    }
    if (resBox_.w > 0 && inRect(resBox_)) return 40;
    for (size_t i = 0; i < checks_.size(); ++i)
        if (checks_[i] && checks_[i]->HitTest(mx, my)) return 20 + (int)i;
    if (fullscreenCheck_ && fullscreenCheck_->HitTest(mx, my)) return 51;
    if (windowedCheck_   && windowedCheck_->HitTest(mx, my))   return 52;
    if (launcherCheck_ && launcherCheck_->HitTest(mx, my)) return 50;
    if (closeBtn_ && closeBtn_->HitTest(mx, my)) return 30;
    if (inRect(sliderRect_)) return 31;
    return -1;
}

void SystemWindow::FireControl(int id)
{
    if (id == 10) { if (onMobileLayout_) onMobileLayout_(); return; }
    if (id == 11) { if (onQuit_) onQuit_(); return; }
    if (id == 30) { Close(); return; }
    if (id == 31) return;                       // 滑块：手指拖动里已经实时生效
    if (id >= 20 && id < 30)
    {
        const int i = id - 20;
        if (i < (int)checks_.size() && checks_[i])
            checks_[i]->SetSelected(!checks_[i]->Selected(), true);   // fire=true → 走 OnToggle 同一入口
        return;
    }
    if (id == 40) { resOpen_ = !resOpen_; resArm_ = -1; return; }          // 展开/收起下拉框
    if (id >= 60 && id < 60 + kResCount) { SelectResolution(id - 60, true); return; }
    if (id == 50 && launcherCheck_) { OnToggleLauncher(!launcherCheck_->Selected()); return; }
    if (id == 51 && fullscreenCheck_) { OnToggleFullscreen(!fullscreenCheck_->Selected()); return; }
    if (id == 52 && windowedCheck_)   { OnToggleWindowed(!windowedCheck_->Selected()); return; }
}

void SystemWindow::SetSliderValueFromX(int mx)
{
    const int rel = mx - (sliderRect_.x + 3);
    SetSliderValue(rel * 127 / std::max(1, sliderRect_.w - 10));
}

bool SystemWindow::HandleFingerDrag(const SDL_Event& e, int screenW, int screenH)
{
    if (!IsOpen() || screenW <= 0 || screenH <= 0) return false;

    const int x = (int)(e.tfinger.x * (float)screenW + 0.5f);
    const int y = (int)(e.tfinger.y * (float)screenH + 0.5f);

    if (e.type == SDL_FINGERDOWN)
    {
        fingerBtn_    = -1;
        fingerPendBtn_ = -1;
        const int id = HitControl(x, y);
        if (id >= 0)
        {
            fingerBtn_    = id;
            fingerStartX_ = x;
            fingerStartY_ = y;
            if (id == 31) SetSliderValueFromX(x);        // 滑块：按下就跳到手指位置
            return true;                                  // 吃掉：别让基类判双击关窗/开始拖窗
        }
        return UIWindow::HandleFingerDrag(e, screenW, screenH);
    }

    if (e.type == SDL_FINGERMOTION && fingerBtn_ >= 0)
    {
        const int dx = x - fingerStartX_;
        const int dy = y - fingerStartY_;
        if (dx > -20 && dx < 20 && dy > -20 && dy < 20)
        {
            if (fingerBtn_ == 31) SetSliderValueFromX(x);
            return true;                                  // 还在"点一下"的容差内
        }
        fingerBtn_ = -1;                                  // 拖走了：放弃点击，交回基类挪窗
        return UIWindow::HandleFingerDrag(e, screenW, screenH);
    }

    if (e.type == SDL_FINGERUP && fingerBtn_ >= 0)
    {
        const int id = fingerBtn_;
        fingerBtn_ = -1;
        if (id == 31) return true;                        // 滑块不用再触发一次
        if (HitControl(x, y) == id)
        {
            fingerPendBtn_ = id;
            fingerUpTick_  = SDL_GetTicks();
            if (fingerUpTick_ == 0) fingerUpTick_ = 1;
        }
        return true;
    }

    return UIWindow::HandleFingerDrag(e, screenW, screenH);
}

void SystemWindow::Update()
{
    if (!IsOpen() || fingerPendBtn_ < 0) return;
    const Uint32 now = SDL_GetTicks();
    if (now - fingerUpTick_ < 150) return;      // 先给"触摸→鼠标"合成的那条路 150ms
    const int id = fingerPendBtn_;
    fingerPendBtn_ = -1;
    // 鼠标路径刚刚已经点过同一个控件（安卓的合成是完整的）→ 不重复执行
    if (lastClickId_ == id && (now - lastClickTick_) < 600) return;
    Log("[SYS] 手指兜底触发控件 id=%d（鼠标路径没处理这一下）\n", id);
    FireControl(id);
}
