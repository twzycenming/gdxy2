#include "ui/SplitWindow.h"

#include "ui/UiDraw.h"
#include "TextRender.h"
#include "utils.hpp"

#include <algorithm>
#include <cstdio>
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

} // namespace

SplitWindow::SplitWindow() = default;

SplitWindow::~SplitWindow()
{
    plusBtn_.reset();
    minusBtn_.reset();
    okBtn_.reset();
    closeBtn_.reset();
    panelWas_.Destroy();
    plusWas_.Destroy();
    minusWas_.Destroy();
    okWas_.Destroy();
    closeWas_.Destroy();
}

bool SplitWindow::Init(SDL_Renderer* r, int screenW, int screenH)
{
    renderer = r;
    screenW_ = screenW;
    screenH_ = screenH;
    if ((screenW_ <= 0 || screenH_ <= 0) && renderer)
        SDL_GetRendererOutputSize(renderer, &screenW_, &screenH_);

    // 背景：lua 用 ui/cf.png（该图在解包 data 里缺），用同一套红木透明框兜底
    std::vector<uint8_t> bytes;
    const char* bgRel = "ui/cf.png";
    if (!ReadLooseRes(bgRel, bytes))
    {
        bgRel = "gires4/经典红木/元件按钮/透明框_2.tcp";
        Log("[SPLIT] ui/cf.png 缺失，背景改用 %s（九宫拉伸到 281x403）\n", bgRel);
        ReadLooseRes(bgRel, bytes);
    }
    if (!bytes.empty())
        panelWas_.LoadFromMemory(renderer, bytes.data(), bytes.size());

    const WasFrame* pf = panelWas_.GetFrame(0);
    panelTex_  = pf ? pf->tex : nullptr;
    panelTexW_ = panelWas_.GetWidth();
    panelTexH_ = panelWas_.GetHeight();

    // +/- 按钮：lua 是 gires/0xB6843921.tcp / 0x8BD9DE87.tcp（解包里没有），
    // 用属性窗同款 微调右/左.tcp（11x15、3 帧：常态/按下/经过）
    if (ReadLooseRes("gires4/经典红木/元件按钮/微调右.tcp", bytes))
        plusWas_.LoadFromMemory(renderer, bytes.data(), bytes.size());
    if (ReadLooseRes("gires4/经典红木/元件按钮/微调左.tcp", bytes))
        minusWas_.LoadFromMemory(renderer, bytes.data(), bytes.size());

    if (plusWas_.GetWidth() > 0)
    {
        plusBtn_ = std::make_unique<WasButton>();
        plusBtn_->InitFromSprite(renderer, &plusWas_);
        plusBtn_->OnClick = [this]() { SetValue(CurrentValue() + 1); };
    }
    if (minusWas_.GetWidth() > 0)
    {
        minusBtn_ = std::make_unique<WasButton>();
        minusBtn_->InitFromSprite(renderer, &minusWas_);
        minusBtn_->OnClick = [this]() { SetValue(CurrentValue() - 1); };
    }

    // 确定：lua 创建小按钮('确定按钮', 130, 37, '确定')
    if (ReadLooseRes("gires4/经典红木/元件按钮/小按钮.tcp", bytes))
        okWas_.LoadFromMemory(renderer, bytes.data(), bytes.size());
    if (okWas_.GetWidth() > 0)
    {
        okBtn_ = std::make_unique<WasButton>();
        okBtn_->InitFromSprite(renderer, &okWas_);
        okBtn_->OnClick = [this]() { Confirm(); };
    }

    // 关闭：窗口右上角（lua 模态窗没画关闭按钮，这里给一个，避免只能用 ESC）
    if (ReadLooseRes("ui/gban.tcp", bytes) && closeWas_.LoadFromMemory(renderer, bytes.data(), bytes.size()))
    {
        closeBtn_ = std::make_unique<WasButton>();
        closeBtn_->InitFromSprite(renderer, &closeWas_);
        closeBtn_->OnClick = [this]() { Close(); };
    }

    Log("[SPLIT] 背景=%s %dx%d 纹理=%d 加=%dx%d 减=%dx%d 确定=%dx%d\n",
        bgRel, panelTexW_, panelTexH_, panelTex_ ? 1 : 0,
        plusWas_.GetWidth(), plusWas_.GetHeight(),
        minusWas_.GetWidth(), minusWas_.GetHeight(),
        okWas_.GetWidth(), okWas_.GetHeight());
    inited_ = true;
    return true;
}

void SplitWindow::Layout()
{
    windowX = (screenW_ - kPanelW) / 2;
    windowY = (screenH_ - kPanelH) / 2;

    LayoutWidgets();
}

// 只按当前 windowX/windowY 摆子控件（拖动时用，不重新居中）
void SplitWindow::LayoutWidgets()
{
    if (minusBtn_) minusBtn_->SetPosition(windowX + 81, windowY + 40);
    if (plusBtn_)  plusBtn_->SetPosition(windowX + 100, windowY + 40);
    if (okBtn_)    okBtn_->SetPosition(windowX + 130, windowY + 37);
    if (closeBtn_) closeBtn_->SetPosition(windowX + kPanelW - 26, windowY + 2);
}

void SplitWindow::OnMove()
{
    LayoutWidgets();
}

void SplitWindow::OpenFor(int maxCount)
{
    maxCount_ = std::max(1, maxCount);
    value_    = 1;
    focused_  = true;

    // 数量输入框：统一 TextBox（同聊天框 / 商城数量框）
    // lua: 输入:置焦点(true); 输入.最大值 = n; 输入:清空()
    if (!countBox_ && renderer)
    {
        countBox_ = std::make_unique<TextBox>(TextRender::Get().Font(14),
                                              SDL_Color{ 255, 255, 255, 255 }, 60, 18, 2);
        countBox_->SetDigitsOnly(true);
        countBox_->SetMaxLength(3);      // 叠加上限最大 999
    }
    if (countBox_)
    {
        countBox_->SetText("");
        countBox_->SetFocused(true);     // 打开即聚焦（lua 置焦点(true)）
    }

    Layout();
    Open();
    Log("[SPLIT] 打开拆分窗口 上限=%d 位置=(%d,%d) 输入框=统一TextBox\n",
        maxCount_, windowX, windowY);
}

int SplitWindow::CurrentValue() const
{
    int v = 1;
    if (countBox_)
    {
        const std::string& s = countBox_->GetText();
        v = s.empty() ? 1 : atoi(s.c_str());
    }
    else
    {
        v = value_;
    }
    if (v < 1) v = 1;
    if (v > maxCount_) v = maxCount_;
    return v;
}

void SplitWindow::SetValue(int v)
{
    value_ = std::max(1, std::min(maxCount_, v));
    if (countBox_)
    {
        countBox_->SetText(std::to_string(value_));
        countBox_->SetFocused(true);     // 用 +/- 调数量后保持输入态
    }
}

void SplitWindow::Confirm()
{
    const int v = CurrentValue();
    Log("[SPLIT] 确定拆分 数量=%d（上限 %d）\n", v, maxCount_);
    if (countBox_) countBox_->SetFocused(false);
    Close();
    if (OnConfirm) OnConfirm(v);
}

bool SplitWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kPanelW &&
           my >= windowY && my < windowY + kPanelH;
}

bool SplitWindow::IsDragArea(int mx, int my) const
{
    // 只有顶部标题区可拖，别把输入框/按钮拖走
    return IsInWindow(mx, my) && my < windowY + 36 &&
           !(mx >= windowX + 21 && mx < windowX + 81);
}

bool SplitWindow::HandleEvent(const SDL_Event& e)
{
    if (!IsOpen()) return false;

    bool consumed = UIWindow::HandleEvent(e);

    // 模态：所有鼠标事件都吃掉，别让底下的窗口/地图跟着响应
    if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP)
        consumed = true;

    if (minusBtn_) consumed |= minusBtn_->HandleEvent(e);
    if (plusBtn_)  consumed |= plusBtn_->HandleEvent(e);
    if (okBtn_)    consumed |= okBtn_->HandleEvent(e);
    if (closeBtn_) consumed |= closeBtn_->HandleEvent(e);

    // 点输入框 (21,42,60,18) → 聚焦交给 TextBox 定位光标；点别处则失焦
    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT && countBox_)
    {
        const int mx = e.button.x, my = e.button.y;
        if (mx >= windowX + 21 && mx < windowX + 81 &&
            my >= windowY + 42 && my < windowY + 60)
        {
            countBox_->SetFocused(true);
            countBox_->HandleEvent(e);
            Layout();
            return true;
        }
        countBox_->SetFocused(false);
    }

    // 键盘：回车确定 / ESC 关闭 / ↑↓± 调数量，其余（数字、退格、方向、粘贴…）交给 TextBox
    if (e.type == SDL_KEYDOWN)
    {
        SDL_Keycode k = e.key.keysym.sym;
        if (k == SDLK_RETURN || k == SDLK_KP_ENTER) { Confirm(); return true; }
        if (k == SDLK_ESCAPE)
        {
            if (countBox_) countBox_->SetFocused(false);
            Close();
            return true;
        }
        if (k == SDLK_UP || k == SDLK_PLUS || k == SDLK_KP_PLUS)  { SetValue(CurrentValue() + 1); return true; }
        if (k == SDLK_DOWN || k == SDLK_MINUS || k == SDLK_KP_MINUS) { SetValue(CurrentValue() - 1); return true; }
    }

    // 文字输入/编辑统一走 TextBox（不再自写 数字键 + TEXTINPUT 双份逻辑）
    if (countBox_ && countBox_->HandleEvent(e))
        consumed = true;

    Layout();
    return consumed;
}

void SplitWindow::Render()
{
    if (!isOpen || !renderer) return;

    // 模态遮罩
    int sw = screenW_, sh = screenH_;
    if (sw <= 0 || sh <= 0) SDL_GetRendererOutputSize(renderer, &sw, &sh);
    UiDraw::Fill(renderer, 0, 0, sw, sh, 0, 0, 0, 120);

    // 背景（lua: ui/cf.png 原图 281x403；解包缺图时用红木透明框九宫拉伸，
    //       透明框自身中心是透明的，所以先垫一层深色底保证可读）
    UiDraw::Fill(renderer, windowX, windowY, kPanelW, kPanelH, 34, 26, 20, 235);
    if (panelTex_)
        UiDraw::NineSlice(renderer, panelTex_, panelTexW_, panelTexH_,
                          windowX, windowY, kPanelW, kPanelH, 14);
    UiDraw::Frame(renderer, windowX, windowY, kPanelW, kPanelH, 200, 170, 120);

    // 标题："请输入拆分数量" @ (10,10)
    TextStyle title;
    title.size  = 14;
    title.bold  = true;
    title.color = SDL_Color{ 255, 240, 200, 255 };
    SDL_Rect tbox{ windowX + 10, windowY + 10, 240, 18 };
    TextRender::Get().DrawIn("请输入拆分数量", tbox, title);

    // 数字输入框 @ (21,42,60,18)
    SDL_Rect ibox{ windowX + 21, windowY + 42, 60, 18 };
    UiDraw::Fill(renderer, ibox.x, ibox.y, ibox.w, ibox.h, 0, 0, 0, 190);
    UiDraw::Frame(renderer, ibox.x, ibox.y, ibox.w, ibox.h, 210, 180, 130, 255);

    // 数字输入框 @ (21,42,60,18)：统一 TextBox（带光标竖线、支持退格/方向/粘贴）
    if (countBox_)
    {
        static Uint32 lastTickS = 0;
        const Uint32 now = SDL_GetTicks();
        float dt = lastTickS ? (now - lastTickS) / 1000.0f : 0.016f;
        if (dt > 0.25f) dt = 0.25f;
        lastTickS = now;

        countBox_->Update(dt);
        countBox_->Draw(renderer, ibox.x + 3, ibox.y + (ibox.h - 18) / 2);
    }
    else
    {
        char buf[16];
        snprintf(buf, sizeof(buf), "%d", CurrentValue());
        TextStyle num;
        num.size  = 14;
        num.bold  = true;
        num.color = SDL_Color{ 255, 255, 255, 255 };
        num.align = TextAlign::Center;
        TextRender::Get().DrawIn(buf, ibox, num);
    }

    // 按钮
    if (minusBtn_) minusBtn_->Render();
    if (plusBtn_)  plusBtn_->Render();
    if (okBtn_)
    {
        okBtn_->Render();
        TextStyle lab;
        lab.size  = 14;
        lab.bold  = true;
        lab.color = SDL_Color{ 255, 240, 200, 255 };
        lab.align = TextAlign::Center;
        SDL_Rect r = okBtn_->GetRect();
        TextRender::Get().DrawIn("确定", SDL_Rect{ r.x, r.y, r.w, r.h }, lab);
    }
    if (closeBtn_) closeBtn_->Render();
}
