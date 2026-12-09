#include "ui/MultiSelectButton.h"

#include "ui/UiDraw.h"
#include "ui/TextRender.h"
#include "utils.hpp"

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

// lua 创建我的多选按钮2：__res.F14 置颜色(187,165,75) 置大小(16) 粗体
const SDL_Color kSelLabelColor{ 187, 165, 75, 255 };

// lua 选中态叠加的 √（取按钮精灵(..., '√')）：白底框上画一个绿勾
const SDL_Color kCheckColor{ 40, 200, 40, 255 };

} // namespace

MultiSelectButton::~MultiSelectButton()
{
    Destroy();
}

bool MultiSelectButton::Init(SDL_Renderer* r, Style style, const char* tcpRel,
                             const std::string& onLabel, const std::string& offLabel,
                             int w, int h)
{
    Destroy();
    r_ = r;
    style_ = style;
    onLabel_ = onLabel;
    offLabel_ = offLabel;
    selected_ = false;
    hover_ = pressed_ = false;
    enabled_ = true;
    visible_ = true;
    spriteTopLeft_ = false;

    std::vector<uint8_t> buf;
    if (!ReadLooseRes(tcpRel, buf)) return false;
    if (!was_.LoadFromMemory(r, buf.data(), buf.size())) return false;

    frameCount_ = was_.GetFrameCount();
    if (frameCount_ <= 0) frameCount_ = 1;

    const WasFrame* f0 = was_.GetFrame(0);
    if (!f0 || !f0->tex) return false;

    if (style_ == Style::Checkbox)
    {
        // lua 创建多选按钮(name,x,y,30,28)：命中盒 30x28，精灵本体 19x19 居中
        minW_ = 30;
        minH_ = 28;
        rect_.w = (w > 0) ? w : minW_;
        rect_.h = (h > 0) ? h : minH_;
    }
    else
    {
        // lua 取拉伸精灵_宽度帧(...,w)：高度取素材高度
        rect_.w = (w > 0) ? w : f0->width;
        rect_.h = (h > 0) ? h : f0->height;
    }

    // 小按钮.tcp 原生 117x23；红木小按钮在 lua 里被拉伸到 w x 17
    if (style_ == Style::SmallButton || style_ == Style::SmallToggle)
    {
        rect_.w = (w > 0) ? w : f0->width;
        rect_.h = (h > 0) ? h : 17;
    }
    return true;
}

void MultiSelectButton::Destroy()
{
    was_.Destroy();
    frameCount_ = 1;
    r_ = nullptr;
}

void MultiSelectButton::SetBounds(int x, int y, int w, int h)
{
    rect_.x = x;
    rect_.y = y;
    if (w > 0) rect_.w = w;
    if (h > 0) rect_.h = h;
}

void MultiSelectButton::SetLabels(const std::string& onLabel, const std::string& offLabel)
{
    onLabel_ = onLabel;
    offLabel_ = offLabel;
}

void MultiSelectButton::SetSelected(bool on, bool fire)
{
    if (selected_ == on) return;
    selected_ = on;
    if (fire && OnToggle) OnToggle(selected_);
}

bool MultiSelectButton::HitTest(int mx, int my) const
{
    if (!visible_) return false;
    return mx >= rect_.x && mx < rect_.x + rect_.w &&
           my >= rect_.y && my < rect_.y + rect_.h;
}

bool MultiSelectButton::HandleEventAt(const SDL_Event& e, int mx, int my)
{
    if (!visible_) return false;

    if (e.type == SDL_MOUSEMOTION)
    {
        hover_ = HitTest(mx, my);
        return false;
    }

    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT)
    {
        if (HitTest(mx, my))
        {
            pressed_ = true;
            lastHoldTick_ = SDL_GetTicks();
            if (enabled_ && OnPress) OnPress();
            return true;
        }
        pressed_ = false;
        return false;
    }

    if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT)
    {
        const bool wasPressed = pressed_;
        pressed_ = false;
        lastHoldTick_ = 0;
        if (wasPressed && HitTest(mx, my))
        {
            if (!enabled_) return true;
            if (style_ == Style::Button || style_ == Style::SmallButton)
            {
                if (OnClick) OnClick();
            }
            else
            {
                SetSelected(!selected_, true);
            }
            return true;       // lua 按钮：在控件上弹起吃掉事件
        }
        return false;
    }

    return false;
}

void MultiSelectButton::Update()
{
    // 无逐帧动画：多选按钮素材是静态精灵（duoxuank 1 帧 / 按钮 3 帧状态）
    // 但按住连点需要逐帧推进：按下后每 50ms 回调一次 OnHold。
    if (!pressed_ || !enabled_ || !visible_ || !OnHold) return;
    const uint32_t now = SDL_GetTicks();
    if (now - lastHoldTick_ < 50) return;
    lastHoldTick_ = now;
    OnHold();
}

void MultiSelectButton::DrawLabel(const std::string& text, int dx, int dy) const
{
    if (text.empty()) return;

    TextStyle st;
    // lua 红木小按钮 F13（13 号、常规）；红木中/多选按钮 F14（16 号粗体）
    // 现金/师贡是 创建我的多选按钮5：F14 常规字号，文字中心 y=-4（比居中高 4px）
    if (style_ == Style::SmallToggle)
    {
        st.size = 14;
        st.bold = false;
    }
    else
    {
        st.size = IsSmall() ? 13 : 16;
        st.bold = !IsSmall();
    }
    st.color = kSelLabelColor;
    st.shadow = (style_ == Style::SmallToggle) ? false : !IsSmall();

    int tw = 0, th = 0;
    TextRender::Get().Measure(text, st.size, st.bold, &tw, &th);
    const int px = rect_.x + (rect_.w - tw) / 2 + dx;
    const int py = rect_.y + (rect_.h - th) / 2 + dy +
                   ((style_ == Style::SmallToggle) ? -4 : 0);
    TextRender::Get().Draw(text, px, py, st);
}

void MultiSelectButton::Render()
{
    if (!visible_ || !r_) return;
    const WasFrame* f0 = was_.GetFrame(0);
    if (!f0 || !f0->tex) return;

    if (style_ == Style::Checkbox)
    {
        // lua 多选框两种素材：
        //   ui/duoxuank.tcp            1 帧 19x19，选中靠叠加 √
        //   水墨书卷/元件按钮/多选框.tcp 2 帧 19x18，帧2 是选中态（自带 √）
        const int idx = (selected_ && frameCount_ > 1) ? 1 : 0;
        const WasFrame* f = was_.GetFrame(idx);
        if (!f || !f->tex) f = f0;
        if (!f || !f->tex) return;

        // lua 置中心(0,0)：精灵贴控件左上角；默认仍居中（系统设置那批沿用旧布局）
        const int sx = spriteTopLeft_ ? rect_.x : rect_.x + (rect_.w - f->width) / 2;
        const int sy = spriteTopLeft_ ? rect_.y : rect_.y + (rect_.h - f->height) / 2;
        const SDL_Rect dst{ sx, sy, f->width, f->height };
        UiDraw::Blit(r_, f->tex, nullptr, &dst);

        if (selected_ && frameCount_ <= 1)
        {
            // lua 选中正常精灵 = 取按钮精灵('ui/duoxuank.tcp',1,'√')
            TextStyle st;
            st.size = 14;
            st.bold = true;
            st.color = kCheckColor;
            st.shadow = false;
            int tw = 0, th = 0;
            TextRender::Get().Measure("\xE2\x88\x9A", st.size, st.bold, &tw, &th);   // √
            TextRender::Get().Draw("\xE2\x88\x9A", sx + (f->width - tw) / 2,
                                   sy + (f->height - th) / 2 - 1, st);
        }
        return;
    }

    // lua 竖排物品栏标签：0x56F796BC.tcp 4 帧 15x49
    //   帧1 常态 / 帧2 按下 / 帧3 经过 / 选中正常=帧2
    if (style_ == Style::Tab)
    {
        int idx = 0;
        if (selected_)      idx = (frameCount_ > 1) ? 1 : 0;
        else if (pressed_)  idx = (frameCount_ > 1) ? 1 : 0;
        else if (hover_)    idx = (frameCount_ > 2) ? 2 : 0;
        const WasFrame* ft = was_.GetFrame(idx);
        if (!ft || !ft->tex) ft = f0;
        if (!ft || !ft->tex) return;
        const SDL_Rect dst{ rect_.x, rect_.y, rect_.w, rect_.h };
        UiDraw::Blit(r_, ft->tex, nullptr, &dst);
        return;
    }

    // TextButton：lua 取拉伸精灵_宽度帧(按钮.tcp, 帧, w, 文字)
    //   帧 1 正常 / 2 按下 / 3 经过
    const int idx = pressed_ ? (frameCount_ > 1 ? 1 : 0)
                  : (hover_   ? (frameCount_ > 2 ? 2 : 0)
                              : 0);
    const WasFrame* f = was_.GetFrame(idx);
    if (!f || !f->tex) f = f0;
    if (!f || !f->tex) return;

    // 小按钮.tcp 只有 23 高，拉伸到 17 时九宫格边角要收窄
    const int slice = IsSmall() ? 4 : 8;
    UiDraw::NineSlice(r_, f->tex, f->width, f->height,
                      rect_.x, rect_.y, rect_.w, rect_.h, slice);

    // 选中显示 offLabel、未选中显示 onLabel（lua 正常精灵=选中文案，选中正常精灵=未选中文案）
    std::string label;
    if (style_ == Style::SmallButton || style_ == Style::Button)
        label = onLabel_;
    else
        label = selected_ ? offLabel_ : onLabel_;
    DrawLabel(label, pressed_ ? -1 : 0, pressed_ ? -1 : 0);
}
