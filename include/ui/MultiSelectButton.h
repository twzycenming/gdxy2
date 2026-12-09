#pragma once
// ============================================================================
//  MultiSelectButton.h -- lua "多选按钮" 的 C++ 实现（多个界面共用）
//
//  lua 侧（lua-Client\界面\自定义.lua）：
//    创建我的多选按钮(name,x,y)    : 创建多选按钮(name,x,y,30,28)
//      正常精灵 ui/duoxuank.tcp（1 组 1 帧 19x19，没有选中帧）
//      选中正常精灵 取按钮精灵('ui/duoxuank.tcp',1,'√')  ← 选中态靠叠加 √ 文字
//      检查透明 = 检查点，获得鼠标 → 鼠标层:手指形状()
//    创建我的多选按钮2(name,x,y,选中,未选中,w=85)
//      gires4/经典红木/元件按钮/按钮.tcp 第 1/2/3 帧拉伸到宽 w，
//      文字 __res.F14（颜色 187,165,75，16 号粗体），选中/未选中各一张文字图
//
//  本类两种形态：
//    Style::Checkbox    —— lua 创建我的多选按钮（19x19 白框 + √，命中盒 30x28）
//    Style::TextButton  —— lua 创建我的多选按钮2（红木按钮拉伸 + 两套文案互换）
//
//  行为对齐 lua GUI 控件：
//    · SetSelected(v, fire)  —— fire=false 时只改选中态、不触发 选中事件
//      （lua 打开窗口时 置选中(v,false) 就是同步显示，不回调）
//    · OnToggle(bool)        —— lua 选中事件(是否选中)
// ============================================================================

#include <SDL2/SDL.h>
#include <functional>
#include <string>
#include <vector>

#include "res/Was.h"

class MultiSelectButton
{
public:
    enum class Style
    {
        Checkbox = 0,    // ui/duoxuank.tcp + √ 叠加
        TextButton,      // 红木按钮.tcp 拉伸 + 选中/未选中文案
        Button,          // 红木按钮.tcp 拉伸 + 单一文案（lua 创建大按钮 / 红木中按钮）
        SmallButton,     // 小按钮.tcp 拉伸到 17 高 + 单一文案（lua 创建红木小按钮）
        SmallToggle,     // 小按钮.tcp 拉伸 + 选中/未选中文案（lua 创建我的多选按钮5）
        Tab              // 0x56F796BC.tcp 原生 15x49 竖标签（lua 创建单选按钮）
    };

    MultiSelectButton() = default;
    ~MultiSelectButton();

    // tcpRel：Checkbox 固定传 "ui/duoxuank.tcp"；
    //         TextButton 传 "gires4/经典红木/元件按钮/按钮.tcp"
    // onLabel/offLabel：TextButton 用（选中时显示 offLabel，未选中显示 onLabel）
    // w/h：TextButton 的目标宽高（w=0 时用素材宽度）；Checkbox 的命中盒（默认 30x28）
    bool Init(SDL_Renderer* r, Style style, const char* tcpRel,
              const std::string& onLabel = std::string(),
              const std::string& offLabel = std::string(),
              int w = 0, int h = 0);

    void Destroy();

    void SetBounds(int x, int y, int w = 0, int h = 0);
    const SDL_Rect& GetRect() const { return rect_; }

    // lua 置选中(v, 是否触发事件)
    void SetSelected(bool on, bool fire = false);
    bool Selected() const { return selected_; }

    void SetEnabled(bool on) { enabled_ = on; }
    bool Enabled() const { return enabled_; }

    void SetVisible(bool on) { visible_ = on; }
    bool Visible() const { return visible_; }

    // lua 多选按钮:置中心(0,0)：精灵按控件左上角贴，不再在 30x28 命中盒里居中。
    // 小地图的过滤多选框用的是这种贴法（精灵紧贴控件原点，文字紧接在右边）。
    void SetSpriteTopLeft(bool on = true) { spriteTopLeft_ = on; }
    bool SpriteTopLeft() const { return spriteTopLeft_; }

    // 换文案（TextButton 用；例如宠物窗 观看/隐藏 随状态换）
    void SetLabels(const std::string& onLabel, const std::string& offLabel);

    bool HitTest(int mx, int my) const;

    // 返回 true = 事件被本控件吃掉（和 WasButton::HandleEventAt 同口径）
    bool HandleEventAt(const SDL_Event& e, int mx, int my);

    void Update();
    void Render();

    // 拖动窗口后刷新子控件坐标（由窗口 Layout() 调用 SetBounds 即可，不强制用这个）
    void Offset(int dx, int dy) { rect_.x += dx; rect_.y += dy; }

    // lua 选中事件(是否选中)
    std::function<void(bool)> OnToggle;
    // Style::Button 的点击（lua 按钮:左键弹起）
    std::function<void()> OnClick;
    // 按住连点：按下时触发 OnPress，按住期间每 50ms 调一次 OnHold
    std::function<void()> OnPress;
    std::function<void()> OnHold;

private:
    SDL_Renderer*        r_ = nullptr;
    Was                  was_;
    int                  frameCount_ = 1;
    Style                style_ = Style::Checkbox;

    std::string          onLabel_;
    std::string          offLabel_;

    SDL_Rect             rect_{ 0, 0, 0, 0 };
    int                  minW_ = 30, minH_ = 28;   // Checkbox 命中盒（lua 30x28）

    bool                 selected_ = false;
    bool                 enabled_ = true;
    bool                 visible_ = true;
    bool                 hover_ = false;
    bool                 pressed_ = false;
    bool                 spriteTopLeft_ = false;
    uint32_t             lastHoldTick_ = 0;

    void DrawLabel(const std::string& text, int dx, int dy) const;
    bool IsSmall() const { return style_ == Style::SmallButton || style_ == Style::SmallToggle; }
};

