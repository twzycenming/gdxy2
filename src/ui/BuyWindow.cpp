// ============================================================================
//  BuyWindow.cpp -- 确认购买（lua 界面\窗口\商城\确定购买.lua）
// ============================================================================

#include "ui/BuyWindow.h"

#include "TextRender.h"
#include "core/ItemLibrary.hpp"
#include "core/ShopLibrary.hpp"
#include "ui/UiDraw.h"
#include "ui/NoticeWindow.h"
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

const SDL_Color kGold  { 187, 165, 75, 255 };
const SDL_Color kText  { 240, 230, 190, 255 };
const SDL_Color kGray  { 157, 157, 157, 255 };
const SDL_Color kGreen {  90, 240,  90, 255 };
const SDL_Color kWhite { 255, 255, 255, 255 };

// 与商城同一套 #G/#W/#Y 分段绘制
void DrawMarkup(SDL_Renderer* r, const std::string& s, int x, int y, int size, bool bold, SDL_Color defColor)
{
    SDL_Color cur = defColor;
    std::string buf;
    int cx = 0;
    auto flush = [&]() {
        if (buf.empty()) return;
        TextStyle st;
        st.size = size;
        st.bold = bold;
        st.color = cur;
        st.shadow = true;
        TextRender::Get().Draw(buf, x + cx, y, st);
        cx += TextRender::Get().Width(buf, size, bold);
        buf.clear();
    };
    for (size_t i = 0; i < s.size(); )
    {
        if (s[i] == '#' && i + 1 < s.size())
        {
            const char n = s[i + 1];
            SDL_Color nc = cur;
            bool hit = true;
            if      (n == 'G') nc = kGreen;
            else if (n == 'W') nc = kWhite;
            else if (n == 'Y') nc = SDL_Color{255,230,90,255};
            else if (n == 'R') nc = SDL_Color{255,90,90,255};
            else if (n == 'B') nc = SDL_Color{120,200,255,255};
            else if (n == '#') { buf += '#'; i += 2; continue; }
            else hit = false;
            if (hit) { flush(); cur = nc; i += 2; continue; }
        }
        buf += s[i];
        ++i;
    }
    flush();
}
} // namespace

BuyWindow::BuyWindow() = default;

BuyWindow::~BuyWindow()
{
    panelWas_.Destroy();
    flowerWas_.Destroy();
    inputWas_.Destroy();
    splitterWas_.Destroy();
    midBtnWas_.Destroy();
    closeWas_.Destroy();
    if (iconImg_) { iconImg_->Release(); iconImg_ = nullptr; }
    iconTex_ = nullptr;
    if (boxImg_) { boxImg_->Release(); boxImg_ = nullptr; }
    boxTex_ = nullptr;
}

bool BuyWindow::Init(SDL_Renderer* r, int screenW, int screenH)
{
    renderer = r;
    if ((screenW <= 0 || screenH <= 0) && renderer)
        SDL_GetRendererOutputSize(renderer, &screenW, &screenH);

    std::vector<uint8_t> bytes;
    auto loadWas = [&](const char* rel, Was& was) {
        bytes.clear();
        if (ReadLooseRes(rel, bytes)) return was.LoadFromMemory(renderer, bytes.data(), bytes.size());
        Log("[BUY] 素材缺失: %s\n", rel);
        return false;
    };

    loadWas("gires4/经典红木/窗口底图/普通界面花.tcp", flowerWas_);
    loadWas("gires4/经典红木/窗口底图/普通界面底.tcp", panelWas_);
    loadWas("gires4/经典红木/元件按钮/多行文本框.tcp", inputWas_);
    loadWas("gires4/经典红木/元件按钮/界面分割横3.tcp", splitterWas_);
    loadWas("gires4/经典红木/元件按钮/按钮.tcp", midBtnWas_);
    loadWas("gires4/经典红木/窗口底图/关闭按钮.tcp", closeWas_);

    // message_box.tga：lua 用 取拉伸图像_宽高，这里用 Image 直接读 TGA
    boxImg_ = Image::CreateFromFile(ResDataPathGbk("gires/main/message_box.tga").c_str());
    if (boxImg_)
    {
        boxTex_ = boxImg_->AcquireTexture(renderer);
        boxW_ = boxImg_->GetWidth();
        boxH_ = boxImg_->GetHeight();
    }
    else
    {
        Log("[BUY] gires/main/message_box.tga 缺失，面板用纯色兜底\n");
    }

    Log("[BUY] 素材 底=%dx%d 输入框=%dx%d 分割=%dx%d 中按钮=%dx%d message_box=%dx%d\n",
        panelWas_.GetWidth(), panelWas_.GetHeight(),
        inputWas_.GetWidth(), inputWas_.GetHeight(),
        splitterWas_.GetWidth(), splitterWas_.GetHeight(),
        midBtnWas_.GetWidth(), midBtnWas_.GetHeight(),
        boxW_, boxH_);

    Layout();

    // 关闭 / 确认购买统一用 WasButton（命中、悬停、点击状态集中维护）
    closeBtn_ = std::make_unique<WasButton>();
    closeBtn_->InitFromSprite(renderer, &closeWas_);
    closeBtn_->SetFrameForState(0, 0, 0, 0);
    closeBtn_->SetStretch(true, 0);                 // 原图直贴
    closeBtn_->OnPress = [this]() { Close(); };

    confirmBtn_ = std::make_unique<WasButton>();
    confirmBtn_->InitFromSprite(renderer, &midBtnWas_);
    confirmBtn_->SetFrameForState(0, 0, 0, 0);
    confirmBtn_->SetStretch(true, 10);              // 中按钮九宫拉伸 100×mbH
    confirmBtn_->SetText("确认购买", 15, kGold, true, TextAlign::Center);
    confirmBtn_->OnPress = [this]() { Confirm(); };

    Layout();
    return true;
}

void BuyWindow::Layout()
{
    // lua 置坐标((引擎.宽度 - 396)//2, (引擎.高度 - 502)//2)
    int sw = 0, sh = 0;
    SDL_GetRendererOutputSize(renderer, &sw, &sh);
    windowX = (sw - kPanelW) / 2;
    windowY = (sh - kPanelH) / 2;
    if (windowY < 0) windowY = 0;

    LayoutWidgets();
}

// 只按当前 windowX/windowY 摆子控件（拖动时用，不重新居中）
void BuyWindow::LayoutWidgets()
{
    if (closeBtn_)
    {
        closeBtn_->SetBounds(windowX + kPanelW - 25, windowY, 30, 25);
        closeBtn_->SetDrawRect(windowX + kPanelW - 25, windowY,
                               closeWas_.GetWidth() > 0 ? closeWas_.GetWidth() : 24,
                               closeWas_.GetHeight() > 0 ? closeWas_.GetHeight() : 23);
    }
    if (confirmBtn_)
    {
        const int mbH = midBtnWas_.GetHeight() > 0 ? midBtnWas_.GetHeight() : 25;
        confirmBtn_->SetBounds(windowX + 148, windowY + 437, 100, std::max(25, mbH));
    }
}

void BuyWindow::OnMove()
{
    LayoutWidgets();
}

void BuyWindow::OpenFor(const char* utf8Name, int price, long long xianyu, int cat, int index)
{
    name_  = utf8Name ? utf8Name : "";
    price_ = price;
    count_ = 1;
    xianyu_ = xianyu;
    cat_ = cat;
    index_ = index;
    toast_.clear();

    // lua: 刷新商品 → self.图标 = r.图标120（120x120 原尺寸，不拉伸）
    iconItemId_ = -1;
    const ItemDef* def = ItemByName(name_.c_str());
    if (def) iconItemId_ = def->id;

    if (iconTex_) { iconImg_->Release(); iconImg_ = nullptr; iconTex_ = nullptr; }
    if (iconItemId_ > 0)
    {
        const std::string rel = ItemIconRelPath(iconItemId_);
        iconImg_ = Image::CreateFromFile(ResDataPathGbk(rel.c_str()).c_str());
        if (iconImg_) iconTex_ = iconImg_->AcquireTexture(renderer);
        else Log("[BUY] 图标缺失: %s\n", rel.c_str());
    }

    // 数量输入框：和主程序底部聊天框同一个 TextBox（数字模式 / 最长 2 位 / 带光标竖线）
    if (!qtyBox_ && renderer)
    {
        qtyBox_ = std::make_unique<TextBox>(TextRender::Get().Font(14),
                                            SDL_Color{ 255, 255, 255, 255 }, 135, 15, 2);
        qtyBox_->SetDigitsOnly(true);
        qtyBox_->SetMaxLength(2);       // 99 上限 → 最多两位
    }
    if (qtyBox_)
    {
        qtyBox_->SetText("1");
        qtyBox_->SetFocused(false);
    }

    Layout();
    Open();
    Log("[BUY] 打开确认购买 商品=%s 价格=%d 仙玉=%lld 分类=%d 序号=%d\n",
        name_.c_str(), price_, xianyu_, cat_, index_);
}

void BuyWindow::ShowToast(const std::string& msg, int ms)
{
    // lua 口径：窗口层:提示窗口(str) → 屏幕中央公共提示弹窗（+ sound/addon/sysmsg.wav）
    (void)ms;
    toast_.clear();
    toastUntil_ = 0;
    if (msg.empty()) return;
    Log("[BUY] 提示: %s\n", msg.c_str());
    NoticeWindow::Get().Add(msg);
}

void BuyWindow::RefreshAfterPurchase(long long xianyu)
{
    xianyu_ = xianyu;
}

void BuyWindow::SetCount(int v)
{
    count_ = std::max(1, std::min(99, v));     // lua 数量输入.最大值 = 99
    if (qtyBox_)
    {
        qtyBox_->SetText(std::to_string(count_));
        qtyBox_->SetFocused(true);             // 用 ↑↓ 调数量时保持输入态
    }
}

int BuyWindow::Count() const
{
    int v = 1;
    if (qtyBox_)
    {
        const std::string& s = qtyBox_->GetText();
        v = s.empty() ? 1 : atoi(s.c_str());
    }
    else
    {
        v = count_;
    }
    return std::max(1, std::min(99, v));
}

int BuyWindow::Consume() const { return price_ * Count(); }

void BuyWindow::Confirm()
{
    const int n = Count();
    Log("[BUY] 确认购买 %s × %d 消耗=%d 仙玉(现有 %lld)\n",
        name_.c_str(), n, Consume(), xianyu_);
    if (OnConfirm) OnConfirm(cat_, index_, n);
}

bool BuyWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kPanelW &&
           my >= windowY && my < windowY + kPanelH;
}

bool BuyWindow::IsDragArea(int mx, int my) const
{
    // 全窗空白可拖（lua 窗口口径）；按钮/数量输入框会认领按下，不会拖走窗口
    return IsInWindow(mx, my);
}

bool BuyWindow::HandleEvent(const SDL_Event& e)
{
    if (!IsOpen()) return false;

    bool consumed = UIWindow::HandleEvent(e);

    // 模态：鼠标事件全吃
    if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP)
        consumed = true;

    // 悬停状态交给 WasButton
    if (e.type == SDL_MOUSEMOTION)
    {
        if (closeBtn_)   closeBtn_->HandleEventAt(e, e.motion.x, e.motion.y);
        if (confirmBtn_) confirmBtn_->HandleEventAt(e, e.motion.x, e.motion.y);
        return consumed;
    }

    if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT)
    {
        if (closeBtn_)   closeBtn_->HandleEventAt(e, e.button.x, e.button.y);
        if (confirmBtn_) confirmBtn_->HandleEventAt(e, e.button.x, e.button.y);
        return true;
    }

    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT)
    {
        const int mx = e.button.x, my = e.button.y;

        // 关闭按钮 / 确认购买：统一由 WasButton 命中（OnPress 与原来的左键按下行为一致）
        bool hit = false;
        if (closeBtn_)   hit |= closeBtn_->HandleEventAt(e, mx, my);
        if (confirmBtn_) hit |= confirmBtn_->HandleEventAt(e, mx, my);
        if (hit)
            return true;

        // 数量输入框 (162,326,144,22)：交给 TextBox 处理（焦点 + 光标定位）
        if (qtyBox_ &&
            mx >= windowX + 162 && mx < windowX + 162 + 144 &&
            my >= windowY + 326 && my < windowY + 326 + 22)
        {
            qtyBox_->SetFocused(true);
            qtyBox_->HandleEvent(e);       // TextBox 用 bounds_ 判断命中并定位光标
            Log("[BUY] 数量输入框 聚焦（当前文本 %s）\n", qtyBox_->GetText().c_str());
            return true;
        }
        if (qtyBox_) qtyBox_->SetFocused(false);
    }

    // 键盘：回车确认 / ESC 关闭 / ↑↓ 调数量，其余（数字、退格、左右、粘贴…）交给 TextBox
    if (e.type == SDL_KEYDOWN)
    {
        SDL_Keycode k = e.key.keysym.sym;
        if (k == SDLK_RETURN || k == SDLK_KP_ENTER) { Confirm(); return true; }
        if (k == SDLK_ESCAPE) { Close(); return true; }
        if (k == SDLK_UP || k == SDLK_PLUS || k == SDLK_KP_PLUS) { SetCount(Count() + 1); return true; }
        if (k == SDLK_DOWN || k == SDLK_MINUS || k == SDLK_KP_MINUS) { SetCount(Count() - 1); return true; }
    }

    // 文字输入/编辑（同聊天框那套 TextBox）
    if (qtyBox_ && qtyBox_->HandleEvent(e))
        return true;

    return consumed;
}

void BuyWindow::Render()
{
    if (!isOpen || !renderer) return;

    // 模态遮罩
    int sw = 800, sh = 600;
    SDL_GetRendererOutputSize(renderer, &sw, &sh);
    UiDraw::Fill(renderer, 0, 0, sw, sh, 0, 0, 0, 110);

    // 背景：普通界面花(0,0,w-6,h-3)@ (3,0) + 普通界面底 九宫
    SDL_Texture* flower = flowerWas_.GetFrame(0) ? flowerWas_.GetFrame(0)->tex : nullptr;
    if (flower)
    {
        SDL_Rect src{ 0, 0, kPanelW - 6, kPanelH - 3 };
        SDL_Rect dst{ windowX + 3, windowY, kPanelW - 6, kPanelH - 3 };
        UiDraw::Blit(renderer, flower, &src, &dst);
    }
    SDL_Texture* panel = panelWas_.GetFrame(0) ? panelWas_.GetFrame(0)->tex : nullptr;
    if (panel)
        // lua 资源.lua：普通界面底 p1=110,p2=110,p3=50,p4=50，左右中段从 y=45 起平铺
        UiDraw::NineSliceTiled(renderer, panel, panelWas_.GetWidth(), panelWas_.GetHeight(),
                               windowX, windowY, kPanelW, kPanelH, 110, 110, 50, 50, 45);
    else
    {
        UiDraw::Fill(renderer, windowX, windowY, kPanelW, kPanelH, 40, 28, 20, 245);
        UiDraw::Frame(renderer, windowX, windowY, kPanelW, kPanelH, 200, 170, 120);
    }

    // 标题「确认购买」
    TextStyle title;
    title.size = 22;
    title.bold = true;
    title.color = kGold;
    title.align = TextAlign::Center;
    TextRender::Get().DrawIn("确认购买", SDL_Rect{ windowX, windowY + 7, kPanelW, 26 }, title);

    // 两块 message_box 面板（340x170 @27,47；340x94 @27,217）
    // lua 取拉伸图像_宽高('gires/main/message_box.tga',...)：p=15 九宫平铺，不是整图缩放
    if (boxTex_)
    {
        UiDraw::NineSliceTiled(renderer, boxTex_, boxW_, boxH_,
                               windowX + 27, windowY + 47, 340, 170, 15, 15, 15, 15, 15);
        UiDraw::NineSliceTiled(renderer, boxTex_, boxW_, boxH_,
                               windowX + 27, windowY + 217, 340, 94, 15, 15, 15, 15, 15);
    }
    else
    {
        UiDraw::Fill(renderer, windowX + 27, windowY + 47, 340, 170, 20, 14, 10, 220);
        UiDraw::Fill(renderer, windowX + 27, windowY + 217, 340, 94, 20, 14, 10, 220);
    }

    // 商品图标 @ (x+130, y+80)，lua 用 图标120 原尺寸
    if (iconTex_)
    {
        SDL_Rect d{ windowX + 130, windowY + 80, iconImg_ ? iconImg_->GetWidth() : 120,
                    iconImg_ ? iconImg_->GetHeight() : 120 };
        UiDraw::Blit(renderer, iconTex_, nullptr, &d);
    }

    // 介绍文本 (27,60,333,18) F18「你确定购买#G名称#W吗？」
    {
        std::string s = "你确定购买#G" + name_ + "#W吗？";
        DrawMarkup(renderer, s, windowX + 27, windowY + 60, 18, false, kText);
    }

    // F14 灰字「暂无可用优惠」@ (149,244)
    TextStyle gray;
    gray.size = 14;
    gray.color = kGray;
    TextRender::Get().DrawIn("暂无可用优惠", SDL_Rect{ windowX + 149, windowY + 244, 120, 18 }, gray);

    // 单价文本 (27,288,333,18) F18「单价(原价)#G价格仙玉」
    {
        char buf[96];
        snprintf(buf, sizeof(buf), "单价(原价)#G%d仙玉", price_);
        DrawMarkup(renderer, buf, windowX + 27, windowY + 288, 18, false, kText);
    }

    // 两个分割线 @ (47,280) (47,422)，宽 296
    SDL_Texture* splitter = splitterWas_.GetFrame(0) ? splitterWas_.GetFrame(0)->tex : nullptr;
    if (splitter)
    {
        SDL_Rect s1{ windowX + 47, windowY + 280, 296, splitterWas_.GetHeight() };
        SDL_Rect s2{ windowX + 47, windowY + 422, 296, splitterWas_.GetHeight() };
        UiDraw::Blit(renderer, splitter, nullptr, &s1);
        UiDraw::Blit(renderer, splitter, nullptr, &s2);
    }

    // 三个 144x22 输入框底 @ (162,326)/(162,357)/(162,389)
    SDL_Texture* inp = inputWas_.GetFrame(0) ? inputWas_.GetFrame(0)->tex : nullptr;
    if (inp)
    {
        SDL_Rect i1{ windowX + 162, windowY + 326, 144, 22 };
        SDL_Rect i2{ windowX + 162, windowY + 357, 144, 22 };
        SDL_Rect i3{ windowX + 162, windowY + 389, 144, 22 };
        UiDraw::NineSlice(renderer, inp, inputWas_.GetWidth(), inputWas_.GetHeight(), i1.x, i1.y, i1.w, i1.h, 8);
        UiDraw::NineSlice(renderer, inp, inputWas_.GetWidth(), inputWas_.GetHeight(), i2.x, i2.y, i2.w, i2.h, 8);
        UiDraw::NineSlice(renderer, inp, inputWas_.GetWidth(), inputWas_.GetHeight(), i3.x, i3.y, i3.w, i3.h, 8);
    }
    else
    {
        UiDraw::Frame(renderer, windowX + 162, windowY + 326, 144, 22, 200, 170, 120);
        UiDraw::Frame(renderer, windowX + 162, windowY + 357, 144, 22, 200, 170, 120);
        UiDraw::Frame(renderer, windowX + 162, windowY + 389, 144, 22, 200, 170, 120);
    }

    // JMZ 字模（缺失→文字兜底）
    TextStyle lab;
    lab.size = 14;
    lab.bold = false;
    lab.color = kGold;
    TextRender::Get().DrawIn("购买数量", SDL_Rect{ windowX + 86, windowY + 328, 70, 20 }, lab);
    TextRender::Get().DrawIn("消耗仙玉", SDL_Rect{ windowX + 86, windowY + 359, 70, 20 }, lab);
    TextRender::Get().DrawIn("拥有仙玉", SDL_Rect{ windowX + 86, windowY + 390, 70, 20 }, lab);

    // 购买数量（数字输入 165,329,135,15 白字）：统一 TextBox，带光标竖线
    if (qtyBox_)
    {
        static Uint32 lastTick = 0;
        const Uint32 now = SDL_GetTicks();
        float dt = lastTick ? (now - lastTick) / 1000.0f : 0.016f;
        if (dt > 0.25f) dt = 0.25f;
        lastTick = now;

        qtyBox_->Update(dt);
        qtyBox_->Draw(renderer, windowX + 165, windowY + 329);
    }
    else
    {
        char buf[16];
        snprintf(buf, sizeof(buf), "%d", Count());
        TextStyle num;
        num.size = 14;
        num.bold = false;
        num.color = kWhite;
        num.align = TextAlign::Left;
        TextRender::Get().DrawIn(buf, SDL_Rect{ windowX + 165, windowY + 329, 135, 15 }, num);
    }

    // 消耗文本 (165,360,135,14) = 价格 * 数量
    {
        char buf[32];
        snprintf(buf, sizeof(buf), "%d", Consume());
        TextStyle v;
        v.size = 14;
        v.color = kText;
        TextRender::Get().DrawIn(buf, SDL_Rect{ windowX + 165, windowY + 360, 135, 14 }, v);
    }

    // 仙玉文本 (165,392,135,14)：银两颜色
    {
        char buf[32];
        snprintf(buf, sizeof(buf), "%lld", xianyu_);
        TextStyle v;
        v.size = 14;
        v.color = ShopMoneyColor(xianyu_);
        TextRender::Get().DrawIn(buf, SDL_Rect{ windowX + 165, windowY + 392, 135, 14 }, v);
    }

    // 中按钮「确认购买」 100 宽 @ (148,437)：统一 WasButton（九宫拉伸 + 文字）
    if (midBtnWas_.GetFrame(0))
    {
        confirmBtn_->Render();
    }
    else
    {
        const SDL_Rect& rc = confirmBtn_->GetRect();
        UiDraw::Fill(renderer, rc.x, rc.y, rc.w, rc.h, 70, 50, 30, 240);
        UiDraw::Frame(renderer, rc.x, rc.y, rc.w, rc.h, 200, 170, 120);
        TextStyle t;
        t.size = 15;
        t.bold = true;
        t.color = kGold;
        t.align = TextAlign::Center;
        TextRender::Get().DrawIn("确认购买", rc, t);
    }

    // 关闭按钮
    closeBtn_->Render();
}
