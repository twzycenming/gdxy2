#pragma once
// ============================================================================
//  ConfirmDialog -- 通用确认 / 提示弹窗（模态），一个模块吃 lua 两套原典：
//
//  ① Confirm（双按钮）  = lua-Client\界面\窗口\界面\确认窗口.lua
//       窗口 534x144，底图 gires2/0x768937BB.tcp 拉伸 534x144（确认窗口.lua:6-10）
//       富文本控件 (18,38,496,65)（确认窗口.lua:19）
//       小按钮「确定」(150,100) / 「取消」(344,100)（确认窗口.lua:21/34）
//       小按钮素材 gires2/0x2BD1DEF7.tcp（3 帧 46x24，自定义.lua:428）
//       文字：F16 粗体 色(187,165,75)，居中 +1px（资源.lua:89 取按钮精灵）
//       位置 (屏宽/2-200, 屏高/2-80)（确认窗口.lua:41，引擎.宽度2 = 宽度//2）
//       键盘：Enter / 小键盘 Enter = 确定（确认窗口.lua:28）
//
//  ② Notice（单按钮）   = lua-Client\界面\通用弹窗.lua「退出确认」
//       窗口 373x124，同一底图拉伸（通用弹窗.lua:15）
//       富文本控件 (10,5,295,50)，文本里的超链接可点 → SDL.OpenURL（通用弹窗.lua:21-24）
//       大按钮「确定」(154,92)（通用弹窗.lua:46），素材 gires4/经典红木/元件按钮/按钮.tcp（3 帧 85x24）
//       位置 (屏宽/2-168, 屏高/2-100)（通用弹窗.lua:60）
//
//  lua 用协程 yield 等结果，这里没有协程 → 回调式：
//      ConfirmDialog dlg;  dlg.Init(r, W, H);
//      dlg.Ask("确定要取消任务吗？", [&]{ 放弃任务(); });          // 双按钮
//      dlg.Notify("确定要退出游戏吗？", [&]{ running = false; });  // 单按钮
//  事件循环最前面：if (dlg.HandleEvent(e)) continue;   // 模态，吞掉所有鼠标/键盘
//  渲染最后一步：  dlg.Render();
// ============================================================================

#include <SDL2/SDL.h>
#include <string>
#include <functional>

#include "ui/RichText.h"

class Was;
class WasButton;

class ConfirmDialog
{
public:

    enum Style
    {
        Confirm,     // 534x144：确定 + 取消
        Notice       // 373x124：只有确定（lua 通用弹窗/退出确认）
    };

public:

    ConfirmDialog();
    ~ConfirmDialog();

    bool Init(SDL_Renderer* r, int screenW, int screenH);
    void Destroy();                          // 退出前释放贴图（必须在 SDL_DestroyRenderer 之前）
    void Resize(int screenW, int screenH);   // 窗口改大小：重算居中位置

    // lua 窗口层:确认窗口(s) → 返回 true 走「确定」分支
    void Ask(const std::string& text,
             std::function<void()> onOk,
             std::function<void()> onCancel = nullptr,
             const std::string& okText = "确定",
             const std::string& cancelText = "取消");

    // lua 通用弹窗:弹出(v)：单按钮提示（NPC 对话、退出游戏提示都走这个）
    void Notify(const std::string& text,
                std::function<void()> onOk = nullptr,
                const std::string& okText = "确定");

    void Close(bool ok);                     // 关掉并触发对应回调（ok=true → onOk）

    bool IsOpen() const { return open_; }
    Style CurrentStyle() const { return style_; }
    const std::string& Text() const { return textRaw_; }
    int  OkCount() const { return okCount_; }         // 自测用：点过几次确定
    int  CancelCount() const { return cancelCount_; } // 自测用：点过几次取消

    void Update(float dt);
    void Render();

    // 模态：打开期间鼠标/键盘事件全部吞掉（点框外也不穿透）
    bool HandleEvent(const SDL_Event& e);

    // 指针层：按钮/文本超链接 → 手指(c)，其余箭头
    bool HoverFinger(int mx, int my) const;
    bool HitTest(int mx, int my) const { return open_ && InRect(rect_, mx, my); }

protected:

    static bool InRect(const SDL_Rect& r, int mx, int my)
    {
        return mx >= r.x && mx < r.x + r.w && my >= r.y && my < r.y + r.h;
    }

private:

    void Layout();
    bool HitLink(int mx, int my, std::string* out) const;
    void DrawLabel(WasButton* btn, const std::string& label);

    SDL_Renderer* r_ = nullptr;
    int screenW_ = 0, screenH_ = 0;
    bool loaded_ = false;
    bool open_ = false;

    Style     style_ = Confirm;
    SDL_Rect  rect_{ 0, 0, 0, 0 };
    SDL_Rect  textBox_{ 0, 0, 0, 0 };
    int       textX_ = 0, textY_ = 0;

    Was* base_ = nullptr;        // gires2/0x768937BB.tcp（拉伸）
    WasButton* okSmall_ = nullptr;      // 小按钮 46x24「确定」
    WasButton* cancelSmall_ = nullptr;  // 小按钮 46x24「取消」
    WasButton* okBig_ = nullptr;        // 大按钮 85x24「确定」

    RichText text_;
    std::string textRaw_;
    std::string okText_ = "确定";
    std::string cancelText_ = "取消";

    std::function<void()> onOk_;
    std::function<void()> onCancel_;

    int okCount_ = 0;
    int cancelCount_ = 0;
};
