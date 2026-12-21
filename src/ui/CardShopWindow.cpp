#include "ui/CardShopWindow.h"
#include "InputScale.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "core/ItemLibrary.hpp"
#include "core/WorkshopStore.hpp"
#include "ui/UiDraw.h"
#include "res/Image.h"
#include "utils.hpp"

namespace
{
const int kW = 722, kH = 465;
const int kListX = 52, kListY = 108, kListW = 452, kListH = 334;
const int kRowH = 22;
const int kInfoX = 516, kInfoY = 50, kInfoW = 185, kInfoH = 200;
const int kIconX = 520, kIconY = 262, kIconSize = 50;
const int kQtyX = 646, kQtyY = 284, kQtyW = 53, kQtyH = 22;
const int kPriceY = 344, kTotalY = 368, kCashY = 392;
const char* kKinds[] = { "抗性", "物理", "强法" };

bool LoadWas(Was& w, SDL_Renderer* r, const char* rel)
{
    return w.Load(r, ResDataPathGbk(rel).c_str());
}

SDL_Texture* FrameTex(Was& w)
{
    const WasFrame* f = w.GetFrame(0);
    return f ? f->tex : nullptr;
}

void Box(SDL_Renderer* r, int x, int y, int w, int h)
{
    UiDraw::Fill(r, x, y, w, h, 32, 22, 14, 220);
    UiDraw::Frame(r, x, y, w, h, 150, 120, 72);
}

} // namespace

CardShopWindow::~CardShopWindow()
{
    // icons_ 是 unique_ptr 容器：clear() 自动 delete，不能调 Image::Release() 二次 delete
    icons_.clear();
}

bool CardShopWindow::Init(SDL_Renderer* r, int screenW, int screenH)
{
    renderer_ = r;
    screenW_ = screenW;
    screenH_ = screenH;
    LoadAssets();
    CenterOn(screenW, screenH);
    desc_.SetRenderer(r);
    desc_.SetFont(13, false);
    desc_.SetWidth(kInfoW - 10);
    return true;
}

void CardShopWindow::LoadAssets()
{
    if (!renderer_ || assetsLoaded_) return;
    LoadWas(panelBase_, renderer_, "gires4/经典红木/窗口底图/普通界面底.tcp");
    LoadWas(panelFlower_, renderer_, "gires4/经典红木/窗口底图/普通界面花.tcp");
    LoadWas(textBox_, renderer_, "gires4/经典红木/元件按钮/多行文本框.tcp");
    LoadWas(listTitle_, renderer_, "gires4/经典红木/元件按钮/列表框标题.tcp");
    LoadWas(cellWas_, renderer_, "gires4/经典红木/元件按钮/物品栏-格子.tcp");
    LoadWas(radioWas_, renderer_, "gires4/经典红木/元件按钮/单选框.tcp");
    LoadWas(smallBtn_, renderer_, "gires4/经典红木/元件按钮/小按钮.tcp");
    LoadWas(closeWas_, renderer_, "gires4/经典红木/窗口底图/关闭按钮.tcp");
    LoadWas(tipWas_, renderer_, "gires4/经典红木/元件按钮/透明框_2.tcp");
    assetsLoaded_ = true;

    closeBtn_ = std::make_unique<WasButton>();
    closeBtn_->InitFromSprite(renderer_, &closeWas_);
    closeBtn_->SetFrameForState(0, 0, 0, 0);
    closeBtn_->SetStretch(true, 0);
    closeBtn_->OnPress = [this]() { Close(); };

    queryBtn_ = std::make_unique<WasButton>();
    queryBtn_->InitFromSprite(renderer_, &smallBtn_);
    queryBtn_->SetFrameForState(0, 0, 0, 0);
    queryBtn_->SetStretch(true, 0);
    queryBtn_->OnPress = [this]() { RebuildList(); };

    buyBtn_ = std::make_unique<WasButton>();
    buyBtn_->InitFromSprite(renderer_, &smallBtn_);
    buyBtn_->SetFrameForState(0, 0, 0, 0);
    buyBtn_->SetStretch(true, 0);
    buyBtn_->OnPress = [this]() {
        if (!role_ || selected_ < 0 || selected_ >= (int)filtered_.size()) return;
        const TransformCardDef* c = filtered_[selected_];
        if (qty_ <= 0) { if (OnToast) OnToast("#Y请输入正确的数量"); return; }
        const std::string err = CardStore::Buy(*role_, kind_, c->name, qty_);
        if (!err.empty()) { if (OnToast) OnToast(err); return; }
        if (OnToast)
        {
            char b[128];
            snprintf(b, sizeof b, "#Y你扣除了%lld两银子", (long long)c->price * qty_);
            OnToast(b);
        }
        qty_ = 1;
        qtyText_ = "1";
        if (OnChanged) OnChanged();
        Reload();
    };
}

void CardShopWindow::SetRole(RoleInfo* role)
{
    role_ = role;
    if (IsOpen()) Reload();
}

void CardShopWindow::CenterOn(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    windowX = (screenW - kW) / 2;
    windowY = (screenH - kH) / 2;
    if (windowX < 0) windowX = 0;
    if (windowY < 0) windowY = 0;
    LayoutControls();
}

void CardShopWindow::LayoutControls()
{
    if (closeBtn_)
    {
        closeBtn_->SetBounds(windowX + kW - 26, windowY + 1, 24, 25);
        closeBtn_->SetDrawRect(windowX + kW - 26, windowY + 1,
                               closeWas_.GetWidth() > 0 ? closeWas_.GetWidth() : 24,
                               closeWas_.GetHeight() > 0 ? closeWas_.GetHeight() : 23);
    }
    if (queryBtn_) queryBtn_->SetBounds(windowX + 209, windowY + 26, 60, 22);
    if (buyBtn_) buyBtn_->SetBounds(windowX + 581, windowY + 419, 60, 22);
}

void CardShopWindow::OnMove()
{
    LayoutControls();
}

void CardShopWindow::Toggle(int screenW, int screenH)
{
    if (IsOpen()) { Close(); return; }
    CenterOn(screenW, screenH);
    qty_ = 1;
    qtyText_ = "1";
    focus_ = 0;
    Reload();
    Open();
    Activate();
}

void CardShopWindow::Reload()
{
    search_.clear();
    scroll_ = 0;
    selected_ = -1;
    RebuildList();
}

void CardShopWindow::RebuildList()
{
    all_.clear();
    filtered_.clear();
    int n = 0;
    const TransformCardDef* t = CardStore::Table(kind_, &n);
    for (int i = 0; i < n; ++i) all_.push_back(&t[i]);
    for (const TransformCardDef* c : all_)
    {
        if (!search_.empty() && search_ != c->name) continue;
        filtered_.push_back(c);
    }
    scroll_ = 0;
    if (!filtered_.empty()) Select(0);
    else selected_ = -1;
}

void CardShopWindow::Select(int index)
{
    if (index < 0 || index >= (int)filtered_.size()) { selected_ = -1; return; }
    selected_ = index;
    qty_ = 1;
    qtyText_ = "1";
    desc_.SetText(DescText(*filtered_[index]));
}

std::string CardShopWindow::DescText(const TransformCardDef& c) const
{
    std::string s = "#W普通变身卡#r#Y【功效】变换造型";
    char b[128];
    snprintf(b, sizeof b, "#r#W【等级】#Y%d#r#W【亲和力】#Y%d#r#W【种类】#Y%s",
             c.level, c.affinity, c.type);
    s += b;
    const char* names[4] = { "气血", "法力", "攻击", "速度" };
    const int vals[4] = { c.hp, c.mp, c.ap, c.sp };
    for (int i = 0; i < 4; ++i)
    {
        if (vals[i] == 0) continue;
        snprintf(b, sizeof b, "#r#Y%s%+d%%", names[i], vals[i]);
        s += b;
    }
    int na = 0;
    const TransformCardAttr* a = CardStore::Attrs(c, &na);
    for (int i = 0; i < na; ++i)
    {
        const char* k = a[i].key;
        if (!strcmp(k, "HP") || !strcmp(k, "MP") || !strcmp(k, "AP") || !strcmp(k, "SP")) continue;
        snprintf(b, sizeof b, "#r#G%s：%d%%", k, a[i].value);
        s += b;
    }
    return s;
}

SDL_Texture* CardShopWindow::IconTexture(const std::string& name, int fallbackId)
{
    int id = fallbackId;
    if (const ItemDef* def = ItemByName(name.c_str())) id = def->id;
    if (id <= 0) return nullptr;
    auto it = icons_.find(id);
    if (it != icons_.end()) return it->second ? it->second->AcquireTexture(renderer_) : nullptr;
    if (iconMissing_.count(id)) return nullptr;
    const ItemDef* def = ItemByName(name.c_str());
    if (!def) { iconMissing_[id] = true; return nullptr; }
    std::string rel = ItemIconRelPath(def->id);
    Image* img = rel.empty() ? nullptr : Image::CreateFromFile(ResDataPathGbk(rel.c_str()).c_str());
    if (!img || !img->AcquireTexture(renderer_))
    {
        delete img;
        iconMissing_[id] = true;
        return nullptr;
    }
    icons_[id] = std::unique_ptr<Image>(img);
    return img->AcquireTexture(renderer_);
}

void CardShopWindow::DrawPanel()
{
    SDL_Texture* base = FrameTex(panelBase_);
    SDL_Texture* flower = FrameTex(panelFlower_);
    if (flower)
    {
        SDL_Rect src{ 0, 0, std::min(kW - 6, panelFlower_.GetWidth()),
                      std::min(kH - 3, panelFlower_.GetHeight()) };
        SDL_Rect dst{ windowX + 3, windowY, kW - 6, kH - 3 };
        UiDraw::Blit(renderer_, flower, &src, &dst);
    }
    if (base)
        UiDraw::NineSliceTiled(renderer_, base, panelBase_.GetWidth(), panelBase_.GetHeight(),
                               windowX, windowY, kW, kH, 110, 110, 50, 50, 45);
    else
    {
        UiDraw::Fill(renderer_, windowX, windowY, kW, kH, 42, 28, 18, 245);
        UiDraw::Frame(renderer_, windowX, windowY, kW, kH, 190, 160, 110);
    }
    TextStyle st;
    st.size = 16;
    st.bold = true;
    st.align = TextAlign::Center;
    st.color = SDL_Color{ 187, 165, 75, 255 };
    TextRender::Get().DrawIn("变身卡", SDL_Rect{ windowX, windowY + 7, kW, 18 }, st);
}

void CardShopWindow::DrawTabs()
{
    for (int i = 0; i < 3; ++i)
    {
        const int x = windowX + 89 + i * 59;
        const int y = windowY + 61;
        const bool on = kind_ == i;
        if (FrameTex(radioWas_))
        {
            const WasFrame* f = radioWas_.GetFrame(on ? 1 : 0);
            if (f && f->tex)
            {
                SDL_Rect dst{ x, y, 16, 16 };
                UiDraw::Blit(renderer_, f->tex, nullptr, &dst);
            }
        }
        else
        {
            UiDraw::Fill(renderer_, x, y, 16, 16, 50, 38, 24, 220);
            UiDraw::Frame(renderer_, x, y, 16, 16, 190, 160, 100);
            if (on) UiDraw::Fill(renderer_, x + 4, y + 4, 8, 8, 220, 190, 90, 255);
        }
        TextStyle st;
        st.size = 13;
        st.color = SDL_Color{ 240, 225, 185, 255 };
        TextRender::Get().Draw(kKinds[i], x + 20, y + 1, st);
    }
}

void CardShopWindow::DrawList()
{
    Box(renderer_, windowX + kListX, windowY + kListY - 23, kListW, kListH + 23);
    const char* heads[5] = { "卡名", "种类", "亲和", "价格", "五行" };
    const int xs[5] = { 5, 120, 167, 209, 289 };
    TextStyle h;
    h.size = 13;
    h.bold = true;
    h.color = SDL_Color{ 255, 232, 150, 255 };
    for (int i = 0; i < 5; ++i)
        TextRender::Get().Draw(heads[i], windowX + kListX + xs[i], windowY + 86, h);

    SDL_Rect clip{ windowX + kListX, windowY + kListY, kListW, kListH };
    SDL_RenderSetClipRect(renderer_, &clip);
    const int rows = kListH / kRowH;
    for (int r = 0; r < rows; ++r)
    {
        const int idx = scroll_ + r;
        if (idx >= (int)filtered_.size()) break;
        const TransformCardDef* c = filtered_[idx];
        const int y = windowY + kListY + r * kRowH;
        if (idx == selected_)
        {
            UiDraw::Fill(renderer_, clip.x, y, clip.w, kRowH, 92, 76, 45, 190);
        }
        else if (r % 2)
            UiDraw::Fill(renderer_, clip.x, y, clip.w, kRowH, 48, 36, 22, 80);

        TextStyle st;
        st.size = 13;
        st.color = SDL_Color{ 235, 228, 205, 255 };
        char name[64];
        snprintf(name, sizeof name, "%s卡", c->name);
        TextRender::Get().Draw(name, clip.x + xs[0], y + 3, st);
        TextRender::Get().Draw(c->type, clip.x + xs[1], y + 3, st);
        snprintf(name, sizeof name, "%d", c->affinity);
        TextRender::Get().Draw(name, clip.x + xs[2], y + 3, st);
        snprintf(name, sizeof name, "%d", c->price);
        TextRender::Get().Draw(name, clip.x + xs[3], y + 3, st);
        std::string five;
        int na = 0;
        const TransformCardAttr* a = CardStore::Attrs(*c, &na);
        for (int i = 0; i < na; ++i)
        {
            const char* k = a[i].key;
            if (!strcmp(k, "金") || !strcmp(k, "木") || !strcmp(k, "水") || !strcmp(k, "火") || !strcmp(k, "土"))
            {
                snprintf(name, sizeof name, "%s %d  ", k, a[i].value);
                five += name;
            }
        }
        TextRender::Get().Draw(five, clip.x + xs[4], y + 3, st);
    }
    SDL_RenderSetClipRect(renderer_, nullptr);

    // 滚动条
    if ((int)filtered_.size() > rows)
    {
        const int track = kListH - 8;
        const int bar = std::max(24, track * rows / (int)filtered_.size());
        int maxScroll = (int)filtered_.size() - rows;
        const int pos = maxScroll > 0 ? (track - bar) * scroll_ / maxScroll : 0;
        UiDraw::Fill(renderer_, windowX + kListX + kListW - 6, windowY + kListY, 5, track, 30, 22, 14, 220);
        UiDraw::Fill(renderer_, windowX + kListX + kListW - 6, windowY + kListY + pos, 5, bar, 180, 150, 80, 255);
    }
}

void CardShopWindow::DrawInfo()
{
    Box(renderer_, windowX + kInfoX, windowY + kInfoY, kInfoW, kInfoH);
    if (!filtered_.empty() && selected_ >= 0 && selected_ < (int)filtered_.size())
        desc_.Draw(renderer_, windowX + kInfoX + 5, windowY + kInfoY + 5);

    Box(renderer_, windowX + kIconX, windowY + kIconY, kIconSize, kIconSize);
    if (!filtered_.empty() && selected_ >= 0 && selected_ < (int)filtered_.size())
    {
        SDL_Texture* icon = IconTexture(filtered_[selected_]->name, 0);
        if (icon)
        {
            SDL_Rect dst{ windowX + kIconX + 2, windowY + kIconY + 2, kIconSize - 4, kIconSize - 4 };
            UiDraw::Blit(renderer_, icon, nullptr, &dst);
        }
    }
}

void CardShopWindow::DrawInputs()
{
    Box(renderer_, windowX + 47, windowY + 25, 160, 24);
    TextStyle st;
    st.size = 13;
    st.color = SDL_Color{ 255, 255, 255, 255 };
    const std::string shown = focus_ == 1 ? search_ : (search_.empty() ? "卡名" : search_);
    TextRender::Get().Draw(shown, windowX + 90, windowY + 30, st);

    Box(renderer_, windowX + kQtyX, windowY + kQtyY, kQtyW, kQtyH);
    TextRender::Get().Draw(focus_ == 2 ? qtyText_ : std::to_string(qty_),
                           windowX + kQtyX + 8, windowY + kQtyY + 4, st);

    st.color = SDL_Color{ 240, 225, 185, 255 };
    const char* labels[3] = { "单价", "总额", "现金" };
    const int ys[3] = { kPriceY, kTotalY, kCashY };
    for (int i = 0; i < 3; ++i)
        TextRender::Get().Draw(labels[i], windowX + 522, windowY + ys[i], st);

    if (!filtered_.empty() && selected_ >= 0 && selected_ < (int)filtered_.size())
    {
        const TransformCardDef* c = filtered_[selected_];
        char b[64];
        snprintf(b, sizeof b, "%d", c->price);
        TextRender::Get().Draw(b, windowX + 564, windowY + kPriceY, st);
        snprintf(b, sizeof b, "%lld", (long long)c->price * qty_);
        TextRender::Get().Draw(b, windowX + 564, windowY + kTotalY, st);
        snprintf(b, sizeof b, "%lld", role_ ? WorkshopStore::Silver(*role_) : 0);
        TextRender::Get().Draw(b, windowX + 564, windowY + kCashY, st);
    }
}

void CardShopWindow::DrawTooltip()
{
    // 列表右侧保持 lua 的信息区，不另做悬浮提示。
}

void CardShopWindow::Render()
{
    if (!IsOpen() || !renderer_) return;
    DrawPanel();
    DrawTabs();
    DrawList();
    DrawInfo();
    DrawInputs();

    if (FrameTex(smallBtn_))
    {
        if (closeBtn_) closeBtn_->Render();
        if (queryBtn_) { queryBtn_->SetText("查询", 13, SDL_Color{ 255, 235, 170, 255 }, true, TextAlign::Center); queryBtn_->Render(); }
        if (buyBtn_) { buyBtn_->SetText("购买", 13, SDL_Color{ 255, 235, 170, 255 }, true, TextAlign::Center); buyBtn_->Render(); }
    }
    else
    {
        if (closeBtn_) closeBtn_->Render();
        UiDraw::Fill(renderer_, windowX + 209, windowY + 26, 60, 22, 92, 68, 42, 230);
        UiDraw::Fill(renderer_, windowX + 581, windowY + 419, 60, 22, 92, 68, 42, 230);
        TextStyle st; st.size = 13; st.align = TextAlign::Center; st.color = SDL_Color{ 255, 235, 170, 255 };
        TextRender::Get().DrawIn("查询", SDL_Rect{ windowX + 209, windowY + 26, 60, 22 }, st);
        TextRender::Get().DrawIn("购买", SDL_Rect{ windowX + 581, windowY + 419, 60, 22 }, st);
    }
}

int CardShopWindow::RowAt(int mx, int my) const
{
    if (mx < windowX + kListX || mx >= windowX + kListX + kListW) return -1;
    if (my < windowY + kListY || my >= windowY + kListY + kListH) return -1;
    const int r = (my - (windowY + kListY)) / kRowH;
    const int idx = scroll_ + r;
    return idx < (int)filtered_.size() ? idx : -1;
}

bool CardShopWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kW && my >= windowY && my < windowY + kH;
}

bool CardShopWindow::IsDragArea(int mx, int my) const
{
    // 全窗空白可拖（lua 窗口口径）；卡片/按钮会认领按下
    return IsInWindow(mx, my);
}

bool CardShopWindow::HandleEvent(const SDL_Event& e)
{
    if (!IsOpen()) return false;

    if (e.type == SDL_TEXTINPUT)
    {
        if (focus_ == 1) { search_ += e.text.text; RebuildList(); return true; }
        if (focus_ == 2)
        {
            for (const char* p = e.text.text; *p; ++p)
                if (*p >= '0' && *p <= '9' && qtyText_.size() < 5) qtyText_ += *p;
            qty_ = atoi(qtyText_.c_str());
            return true;
        }
        return false;
    }
    if (e.type == SDL_KEYDOWN)
    {
        if (focus_ == 1)
        {
            if (e.key.keysym.sym == SDLK_BACKSPACE && !search_.empty())
            {
                search_.pop_back();
                RebuildList();
            }
            else if (e.key.keysym.sym == SDLK_RETURN) RebuildList();
            return true;
        }
        if (focus_ == 2)
        {
            if (e.key.keysym.sym == SDLK_BACKSPACE)
            {
                if (!qtyText_.empty()) qtyText_.pop_back();
                qty_ = qtyText_.empty() ? 0 : atoi(qtyText_.c_str());
            }
            else if (e.key.keysym.sym == SDLK_RETURN) focus_ = 0;
            return true;
        }
    }

    if (e.type == SDL_MOUSEWHEEL)
    {
        int mx = 0, my = 0;
        inputs::Mouse(&mx, &my);
        if (!IsInWindow(mx, my)) return false;
        if (RowAt(mx, my) < 0) return false;
        const int rows = kListH / kRowH;
        const int maxScroll = std::max(0, (int)filtered_.size() - rows);
        scroll_ -= e.wheel.y;
        if (scroll_ < 0) scroll_ = 0;
        if (scroll_ > maxScroll) scroll_ = maxScroll;
        return true;
    }

    if (UIWindow::HandleEvent(e)) return true;

    if (e.type == SDL_MOUSEMOTION)
    {
        if (closeBtn_) closeBtn_->HandleEventAt(e, e.motion.x, e.motion.y);
        if (queryBtn_) queryBtn_->HandleEventAt(e, e.motion.x, e.motion.y);
        if (buyBtn_) buyBtn_->HandleEventAt(e, e.motion.x, e.motion.y);
        return IsInWindow(e.motion.x, e.motion.y);
    }

    if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP)
    {
        if (closeBtn_ && closeBtn_->HandleEventAt(e, e.button.x, e.button.y)) return true;
        if (queryBtn_ && queryBtn_->HandleEventAt(e, e.button.x, e.button.y)) return true;
        if (buyBtn_ && buyBtn_->HandleEventAt(e, e.button.x, e.button.y)) return true;

        if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT)
        {
            const int mx = e.button.x, my = e.button.y;
            for (int i = 0; i < 3; ++i)
            {
                const int x = windowX + 89 + i * 59, y = windowY + 61;
                if (mx >= x && mx < x + 50 && my >= y && my < y + 18)
                {
                    kind_ = i;
                    RebuildList();
                    return true;
                }
            }
            if (mx >= windowX + 47 && mx < windowX + 207 && my >= windowY + 25 && my < windowY + 50)
            {
                focus_ = 1;
                return true;
            }
            if (mx >= windowX + kQtyX && mx < windowX + kQtyX + kQtyW &&
                my >= windowY + kQtyY && my < windowY + kQtyY + kQtyH)
            {
                focus_ = 2;
                return true;
            }
            const int idx = RowAt(mx, my);
            if (idx >= 0) { Select(idx); return true; }
            focus_ = 0;
            return IsInWindow(mx, my);
        }
        return IsInWindow(e.button.x, e.button.y);
    }
    return false;
}
