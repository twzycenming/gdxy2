#include "ui/ConfirmDialog.h"
#include "InputScale.h"

#include "ui/WasButton.h"
#include "ui/TextRender.h"
#include "ui/UiDraw.h"
#include "res/Was.h"
#include "utils.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>

#ifdef _WIN32
#include <windows.h>     // ShellExecuteA（文本超链接开系统浏览器）
#endif

namespace
{

bool ReadLooseRes(const char* rel, std::vector<uint8_t>& out)
{
    std::ifstream in(ResDataPathGbk(rel).c_str(), std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return !out.empty();
}

Was* LoadWas(SDL_Renderer* r, const char* rel)
{
    std::vector<uint8_t> bytes;
    if (!ReadLooseRes(rel, bytes)) { Log("[CONFIRM] 素材缺失 %s\n", rel); return nullptr; }
    Was* w = new Was();
    if (!w->LoadFromMemory(r, bytes.data(), bytes.size())) { delete w; return nullptr; }
    return w;
}

// lua 取拉伸精灵_宽高：目标矩形拉伸，不保比例
void DrawStretch(SDL_Renderer* r, Was* w, int x, int y, int dw, int dh)
{
    if (!r || !w) return;
    const WasFrame* f = w->GetFrame(0);
    if (!f || !f->tex || f->width <= 0 || f->height <= 0) return;
    SDL_Rect dst = { x, y, dw, dh };
    SDL_RenderCopy(r, f->tex, nullptr, &dst);
}

// 按钮文字色：lua 取按钮精灵里 F16 粗体 色(187,165,75)（资源.lua:96）
SDL_Color kLabelColor = { 187, 165, 75, 255 };

} // namespace

ConfirmDialog::ConfirmDialog()
{
}

ConfirmDialog::~ConfirmDialog()
{
    Destroy();
}

bool ConfirmDialog::Init(SDL_Renderer* r, int screenW, int screenH)
{
    if (loaded_) return true;
    r_ = r;
    screenW_ = screenW;
    screenH_ = screenH;

    base_ = LoadWas(r, "gires2/0x768937BB.tcp");
    if (!base_)
        Log("[CONFIRM] 底图 gires2/0x768937BB.tcp 加载失败，走 1px 边框兜底\n");

    okSmall_ = new WasButton();
    okSmall_->Init(r, ResDataPathGbk("gires2/0x2BD1DEF7.tcp").c_str());
    okSmall_->OnClick = [this]() { Close(true); };

    cancelSmall_ = new WasButton();
    cancelSmall_->Init(r, ResDataPathGbk("gires2/0x2BD1DEF7.tcp").c_str());
    cancelSmall_->OnClick = [this]() { Close(false); };

    okBig_ = new WasButton();
    okBig_->Init(r, ResDataPathGbk("gires4/经典红木/元件按钮/按钮.tcp").c_str());
    okBig_->OnClick = [this]() { Close(true); };

    text_.SetRenderer(r);
    text_.SetFont(14, false);
    text_.SetLineSpacing(2);
    text_.SetDefaultColor(0xFFFFFF);

    loaded_ = true;
    Log("[CONFIRM] 初始化 底图=%d 确认小按钮=%dx%d 提示大按钮=%dx%d\n",
        base_ ? 1 : 0,
        okSmall_ ? okSmall_->GetRect().w : 0, okSmall_ ? okSmall_->GetRect().h : 0,
        okBig_ ? okBig_->GetRect().w : 0, okBig_ ? okBig_->GetRect().h : 0);
    if (base_)
    {
        const WasFrame* f = base_->GetFrame(0);
        if (f)
        {
            int solidRows = 0;
            for (size_t y = 0; y < f->rowAlpha.size(); ++y) if (f->rowAlpha[y] > 0) ++solidRows;
            Log("[CONFIRM] 底图帧 %dx%d 有像素行=%d/%d\n",
                f->width, f->height, solidRows, (int)f->rowAlpha.size());
        }
    }
    return true;
}

void ConfirmDialog::Destroy()
{
    delete okSmall_;      okSmall_ = nullptr;
    delete cancelSmall_;  cancelSmall_ = nullptr;
    delete okBig_;        okBig_ = nullptr;
    delete base_;         base_ = nullptr;
    loaded_ = false;
    r_ = nullptr;
}

void ConfirmDialog::Resize(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    if (open_) Layout();
}

void ConfirmDialog::Layout()
{
    // 尺寸与位置照 lua：确认窗口 534x144 @ (宽/2-200, 高/2-80)
    //                 通用弹窗 373x124 @ (宽/2-168, 高/2-100)
    if (style_ == Notice)
    {
        rect_.w = 373; rect_.h = 124;
        rect_.x = screenW_ / 2 - 168;
        rect_.y = screenH_ / 2 - 100;
        textX_ = rect_.x + 10;
        textY_ = rect_.y + 5;
        textBox_.w = 295; textBox_.h = 50;
        text_.SetWidth(295);
        okBig_->SetBounds(rect_.x + 154, rect_.y + 92, 85, 24);
    }
    else
    {
        rect_.w = 534; rect_.h = 144;
        rect_.x = screenW_ / 2 - 200;
        rect_.y = screenH_ / 2 - 80;
        textX_ = rect_.x + 18;
        textY_ = rect_.y + 38;
        textBox_.w = 496; textBox_.h = 65;
        text_.SetWidth(496);
        okSmall_->SetBounds(rect_.x + 150, rect_.y + 100, 46, 24);
        cancelSmall_->SetBounds(rect_.x + 344, rect_.y + 100, 46, 24);
    }
    textBox_.x = textX_;
    textBox_.y = textY_;

    // 别跑出屏幕（lua 是按 800x600 写死的坐标，这里只做越界保护）
    if (rect_.x < 0) rect_.x = 0;
    if (rect_.y < 0) rect_.y = 0;
    if (rect_.x + rect_.w > screenW_) rect_.x = std::max(0, screenW_ - rect_.w);
    if (rect_.y + rect_.h > screenH_) rect_.y = std::max(0, screenH_ - rect_.h);
}

void ConfirmDialog::Ask(const std::string& text,
                        std::function<void()> onOk,
                        std::function<void()> onCancel,
                        const std::string& okText,
                        const std::string& cancelText)
{
    style_ = Confirm;
    textRaw_ = text;
    okText_ = okText;
    cancelText_ = cancelText;
    onOk_ = std::move(onOk);
    onCancel_ = std::move(onCancel);
    open_ = true;
    text_.SetText(text);
    Layout();
    Log("[CONFIRM] 打开 style=确认 %dx%d @ %d,%d 文本=%s\n",
        rect_.w, rect_.h, rect_.x, rect_.y, text.c_str());
}

void ConfirmDialog::Notify(const std::string& text,
                           std::function<void()> onOk,
                           const std::string& okText)
{
    style_ = Notice;
    textRaw_ = text;
    okText_ = okText;
    onOk_ = std::move(onOk);
    onCancel_ = nullptr;
    open_ = true;
    text_.SetText(text);
    Layout();
    Log("[CONFIRM] 打开 style=提示 %dx%d @ %d,%d 文本=%s\n",
        rect_.w, rect_.h, rect_.x, rect_.y, text.c_str());
}

void ConfirmDialog::Close(bool ok)
{
    if (!open_) return;
    open_ = false;

    std::function<void()> cb = ok ? onOk_ : onCancel_;
    onOk_ = nullptr;
    onCancel_ = nullptr;

    if (ok) ++okCount_; else ++cancelCount_;
    Log("[CONFIRM] 关闭 ok=%d style=%s\n", ok ? 1 : 0, style_ == Notice ? "提示" : "确认");

    if (cb) cb();
}

void ConfirmDialog::Update(float dt)
{
    if (!open_) return;
    text_.Update(dt);
    if (style_ == Notice) okBig_->Update();
    else { okSmall_->Update(); cancelSmall_->Update(); }
}

bool ConfirmDialog::HandleEvent(const SDL_Event& e)
{
    if (!open_ || !r_) return false;

    // 键盘：Enter / 小键盘 Enter = 确定（确认窗口.lua:28）；Esc = 取消
    if (e.type == SDL_KEYDOWN)
    {
        if (e.key.repeat == 0)
        {
            const SDL_Keycode k = e.key.keysym.sym;
            if (k == SDLK_RETURN || k == SDLK_KP_ENTER) { Close(true); return true; }
            if (k == SDLK_ESCAPE) { Close(false); return true; }
        }
        return true;    // 模态：其余按键也吞掉，别漏到聊天输入框
    }

    int mx = -1, my = -1;
    switch (e.type)
    {
    case SDL_MOUSEMOTION:   mx = e.motion.x;  my = e.motion.y;  break;
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP: mx = e.button.x;  my = e.button.y;  break;
    case SDL_MOUSEWHEEL:    inputs::Mouse(&mx, &my);       break;
    default: return false;   // 窗口事件等照放行
    }

    // 按钮（按下 / 抬起 / 移动都在按钮里处理，OnClick 在抬起到同一按钮时触发）
    if (style_ == Notice)
    {
        if (okBig_->HandleEventAt(e, mx, my)) return true;
    }
    else
    {
        if (okSmall_->HandleEventAt(e, mx, my)) return true;
        if (cancelSmall_->HandleEventAt(e, mx, my)) return true;
    }

    // 文本里的超链接（lua 通用弹窗: 文本:回调左键弹起 → SDL.OpenURL）
    if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT)
    {
        std::string link;
        if (HitLink(mx, my, &link) && !link.empty())
        {
            Log("[CONFIRM] 点文本链接: %s\n", link.c_str());
#ifdef _WIN32
            ShellExecuteA(nullptr, "open", link.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#else
            SDL_OpenURL(link.c_str());
#endif
            return true;
        }
    }

    return true;   // 模态：框外的点击也吞掉，不穿透给地图/战斗
}

bool ConfirmDialog::HitLink(int mx, int my, std::string* out) const
{
    if (!InRect(textBox_, mx, my)) return false;
    std::string link;
    if (!text_.HitLink(mx - textX_, my - textY_, &link) || link.empty()) return false;
    if (out) *out = link;
    return true;
}

bool ConfirmDialog::HoverFinger(int mx, int my) const
{
    if (!open_ || !r_) return false;
    if (style_ == Notice)
    {
        if (okBig_ && okBig_->HitTest(mx, my)) return true;
    }
    else
    {
        if (okSmall_ && okSmall_->HitTest(mx, my)) return true;
        if (cancelSmall_ && cancelSmall_->HitTest(mx, my)) return true;
    }
    std::string link;
    return HitLink(mx, my, &link);
}

void ConfirmDialog::DrawLabel(WasButton* btn, const std::string& label)
{
    if (!btn) return;
    const SDL_Rect& br = btn->GetRect();
    // lua 取按钮精灵：文字居中 + y 偏 +1；按下帧文字再 +1,+1（资源.lua:106 / 自定义.lua:436）
    int off = (btn->StateValue() == (int)WasButton::PRESSED) ? 1 : 0;
    TextStyle st;
    st.size = 16;
    st.bold = true;
    st.shadow = false;
    st.color = kLabelColor;
    const int tw = TextRender::Get().Width(label, st.size, st.bold);
    TextRender::Get().Draw(label, br.x + (br.w - tw) / 2 + off,
                           br.y + (br.h - st.size) / 2 + 1 + off, st);
}

void ConfirmDialog::Render()
{
    if (!open_ || !r_) return;

    // ① 底图拉伸（lua 取拉伸精灵_宽高）
    if (base_) DrawStretch(r_, base_, rect_.x, rect_.y, rect_.w, rect_.h);
    else
    {
        UiDraw::Fill(r_, rect_.x, rect_.y, rect_.w, rect_.h, 20, 18, 14, 235);
        UiDraw::Frame(r_, rect_.x, rect_.y, rect_.w, rect_.h, 187, 165, 75, 255);
    }

    // ② 富文本（控件矩形即裁剪区，lua 文本控件 h=65 / 50）
    {
        SDL_Rect clip = textBox_;
        SDL_RenderSetClipRect(r_, &clip);
        text_.Draw(r_, textX_, textY_);
        SDL_RenderSetClipRect(r_, nullptr);
    }

    // ③ 按钮 + 文字（一律走项目已有的 WasButton，不另写按钮逻辑）
    if (style_ == Notice)
    {
        okBig_->Render();
        DrawLabel(okBig_, okText_);
    }
    else
    {
        okSmall_->Render();
        DrawLabel(okSmall_, okText_);
        cancelSmall_->Render();
        DrawLabel(cancelSmall_, cancelText_);
    }
}
