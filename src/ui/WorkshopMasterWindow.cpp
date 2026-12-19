#include "ui/WorkshopMasterWindow.h"

#include <algorithm>
#include <cstdio>
#include <random>

#include "core/DatabaseInit.hpp"
#include "ui/UiDraw.h"
#include "utils.hpp"

namespace
{
const int kW = 456;
const int kH = 511;

const char* kShopNames[6] = { "步摇坊", "湛卢坊", "七巧坊", "生莲坊", "同心坊", "炼器坊" };
const char* kShopParts[6] = { "帽子", "武器", "衣服", "鞋子", "项链", "" };
const int kRankNeed[8] = { 8, 24, 40, 56, 72, 88, 104, 999 };
const int kTimesValues[4] = { 1, 5, 10, 50 };
const char* kTimesText[4] = { "1次", "5次", "10次", "50次" };

int RandRange(int lo, int hi)
{
    static std::mt19937 g(std::random_device{}());
    std::uniform_int_distribution<int> d(lo, hi);
    return d(g);
}

bool LoadWas(Was& w, SDL_Renderer* r, const char* rel)
{
    return w.Load(r, ResDataPathGbk(rel).c_str());
}

SDL_Texture* FrameTex(Was& w)
{
    const WasFrame* f = w.GetFrame(0);
    return f ? f->tex : nullptr;
}

void Stretch(SDL_Renderer* r, SDL_Texture* tex, int x, int y, int w, int h)
{
    if (!r || !tex || w <= 0 || h <= 0) return;
    SDL_Rect d{ x, y, w, h };
    UiDraw::Blit(r, tex, nullptr, &d);
}

std::string Num(long long v)
{
    char b[32];
    snprintf(b, sizeof b, "%lld", v);
    return b;
}

} // namespace

WorkshopMasterWindow::~WorkshopMasterWindow() = default;

bool WorkshopMasterWindow::Init(SDL_Renderer* r, int screenW, int screenH)
{
    renderer_ = r;
    screenW_ = screenW;
    screenH_ = screenH;
    LoadAssets();
    CenterOn(screenW, screenH);
    return true;
}

void WorkshopMasterWindow::LoadAssets()
{
    if (!renderer_ || assetsLoaded_) return;
    LoadWas(panelBase_, renderer_, "gires4/经典红木/窗口底图/普通界面底.tcp");
    LoadWas(panelFlower_, renderer_, "gires4/经典红木/窗口底图/普通界面花.tcp");
    LoadWas(boxWas_, renderer_, "gires4/经典红木/元件按钮/多行文本框.tcp");
    LoadWas(titleWas_, renderer_, "gires4/经典红木/元件按钮/列表框标题.tcp");
    LoadWas(smallBtn_, renderer_, "gires4/经典红木/元件按钮/小按钮.tcp");
    LoadWas(closeWas_, renderer_, "gires4/经典红木/窗口底图/关闭按钮.tcp");
    assetsLoaded_ = true;

    closeBtn_ = std::make_unique<WasButton>();
    closeBtn_->InitFromSprite(renderer_, &closeWas_);
    closeBtn_->SetFrameForState(0, 0, 0, 0);
    closeBtn_->SetStretch(true, 0);
    closeBtn_->OnPress = [this]() { Close(); };

    auto MakeBtn = [this](std::unique_ptr<WasButton>& b, const char* text,
                          int x, int y, std::function<void()> fn) {
        b = std::make_unique<WasButton>();
        b->InitFromSprite(renderer_, &smallBtn_);
        b->SetStretch(true, 0);
        b->SetFrameForState(0, 0, 0, 0);
        b->SetText(text, 12, SDL_Color{ 255, 235, 170, 255 }, true, TextAlign::Center);
        b->SetBounds(windowX + x, windowY + y, 60, 24);
        b->OnPress = std::move(fn);
    };
    MakeBtn(profBtn_, "提升熟练", 305, 253, [this]() { ActionProficiency(); });
    MakeBtn(levelBtn_, "提升等级", 305, 352, [this]() { ActionLevel(); });
    MakeBtn(rankBtn_, "提升段位", 305, 448, [this]() { ActionRank(); });
}

void WorkshopMasterWindow::SetRole(RoleInfo* role)
{
    role_ = role;
    if (IsOpen()) Reload();
}

void WorkshopMasterWindow::CenterOn(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    windowX = (screenW - kW) / 2;
    windowY = (screenH - kH) / 2;
    if (windowX < 0) windowX = 0;
    if (windowY < 0) windowY = 0;
    LayoutControls();
}

void WorkshopMasterWindow::LayoutControls()
{
    if (closeBtn_)
    {
        closeBtn_->SetBounds(windowX + kW - 26, windowY + 1, 24, 25);
        closeBtn_->SetDrawRect(windowX + kW - 26, windowY + 1,
                               closeWas_.GetWidth() > 0 ? closeWas_.GetWidth() : 24,
                               closeWas_.GetHeight() > 0 ? closeWas_.GetHeight() : 23);
    }
    struct B { WasButton* b; int x, y; } bs[] = {
        { profBtn_.get(), 305, 253 }, { levelBtn_.get(), 305, 352 }, { rankBtn_.get(), 305, 448 }
    };
    for (auto& v : bs)
        if (v.b) v.b->SetBounds(windowX + v.x, windowY + v.y, 60, 24);
}

void WorkshopMasterWindow::OnMove()
{
    LayoutControls();
}

void WorkshopMasterWindow::Toggle(int screenW, int screenH)
{
    if (IsOpen()) { Close(); return; }
    CenterOn(screenW, screenH);
    selected_ = 0;
    times_ = 1;
    Reload();
    Open();
    Activate();
}

void WorkshopMasterWindow::Reload()
{
    shops_.clear();
    if (!role_) { silver_ = stamina_ = 0; return; }
    WorkshopStore::Load(*role_, shops_, true);
    silver_ = WorkshopStore::Silver(*role_);
    stamina_ = WorkshopStore::Stamina(*role_);
    if (selected_ >= (int)shops_.size()) selected_ = 0;
}

const WorkshopStore::Entry* WorkshopMasterWindow::Cur() const
{
    if (selected_ < 0 || selected_ >= (int)shops_.size()) return nullptr;
    return &shops_[selected_];
}

void WorkshopMasterWindow::ActionProficiency()
{
    if (!role_) return;
    std::string msg, err = WorkshopStore::RaiseProficiency(*role_, shops_, selected_, times_, &msg);
    if (!err.empty())
    {
        if (OnToast) OnToast(err);
        return;
    }
    Reload();
    if (OnToast) OnToast(msg);
    if (OnChanged) OnChanged();
}

void WorkshopMasterWindow::ActionLevel()
{
    if (!role_) return;
    std::string msg, err = WorkshopStore::RaiseLevel(*role_, shops_, selected_, &msg);
    if (!err.empty())
    {
        if (OnToast) OnToast(err);
        return;
    }
    Reload();
    if (OnToast) OnToast(msg);
    if (OnChanged) OnChanged();
}

void WorkshopMasterWindow::ActionRank()
{
    if (!role_) return;
    std::string msg, err = WorkshopStore::RaiseRank(*role_, shops_, selected_, &msg);
    if (!err.empty())
    {
        if (OnToast) OnToast(err);
        return;
    }
    Reload();
    if (OnToast) OnToast(msg);
    if (OnChanged) OnChanged();
}

void WorkshopMasterWindow::Render()
{
    if (!IsOpen() || !renderer_) return;
    DrawPanel();
    DrawShops();
    DrawStats();
    DrawButtons();
    DrawTimesCombo();
    if (closeBtn_) closeBtn_->Render();
}

void WorkshopMasterWindow::DrawPanel()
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

    // lua 初始化：右侧数值格底（102×23），上 3 / 中 3 / 下 2 / 底 2
    SDL_Texture* box = FrameTex(boxWas_);
    if (box)
    {
        for (int i = 0; i < 3; ++i) Stretch(renderer_, box, windowX + 285, windowY + 90 + i * 21, 102, 23);
        for (int i = 0; i < 3; ++i) Stretch(renderer_, box, windowX + 285, windowY + 187 + i * 21, 102, 23);
        for (int i = 0; i < 2; ++i) Stretch(renderer_, box, windowX + 285, windowY + 307 + i * 21, 102, 23);
        for (int i = 0; i < 2; ++i) Stretch(renderer_, box, windowX + 285, windowY + 404 + i * 21, 102, 23);
    }

    TextStyle st;
    st.size = 16;
    st.bold = true;
    st.align = TextAlign::Center;
    st.color = SDL_Color{ 187, 165, 75, 255 };
    TextRender::Get().DrawIn("加入作坊", SDL_Rect{ windowX, windowY + 7, kW, 18 }, st);

    // 左侧作坊框 / 右侧数据框
    if (box)
    {
        Stretch(renderer_, box, windowX + 19, windowY + 36, 200, 446);
        Stretch(renderer_, box, windowX + 222, windowY + 36, 198, 446);
    }
    else
    {
        UiDraw::Fill(renderer_, windowX + 19, windowY + 36, 200, 446, 30, 20, 14, 220);
        UiDraw::Fill(renderer_, windowX + 222, windowY + 36, 198, 446, 30, 20, 14, 220);
        UiDraw::Frame(renderer_, windowX + 19, windowY + 36, 200, 446, 110, 88, 55);
        UiDraw::Frame(renderer_, windowX + 222, windowY + 36, 198, 446, 110, 88, 55);
    }
}

void WorkshopMasterWindow::DrawShops()
{
    TextStyle st;
    st.size = 13;
    st.color = SDL_Color{ 230, 210, 160, 255 };
    for (int k = 0; k < 5; ++k)
    {
        const int y = windowY + 57 + k * 67;
        const bool sel = (k == selected_);
        UiDraw::Fill(renderer_, windowX + 23, y, 192, 65,
                     sel ? 82 : 0, sel ? 58 : 0, sel ? 30 : 0, sel ? 235 : 0);
        if (sel)
            UiDraw::Frame(renderer_, windowX + 23, y, 192, 65, 220, 190, 110);
        else
            UiDraw::Frame(renderer_, windowX + 23, y, 192, 65, 90, 70, 45);

        std::string name = kShopNames[k];
        if (kShopParts[k][0]) name += "(" + std::string(kShopParts[k]) + ")";
        TextRender::Get().Draw(name, windowX + 74, y + 7, st);

        const WorkshopStore::Entry* e = (k < (int)shops_.size()) ? &shops_[k] : nullptr;
        st.size = 12;
        st.color = SDL_Color{ 187, 165, 75, 255 };
        TextRender::Get().Draw("段位:" + Num(e ? e->rank : 0), windowX + 74, y + 30, st);
        TextRender::Get().Draw("等级:" + Num(e ? e->level : 0), windowX + 74, y + 45, st);
    }
}

void WorkshopMasterWindow::DrawStats()
{
    const WorkshopStore::Entry* e = Cur();
    if (!e) return;

    TextStyle st;
    st.size = 14;
    st.color = SDL_Color{ 255, 235, 170, 255 };
    TextRender::Get().Draw(kShopNames[selected_], windowX + 285, windowY + 44, st);

    st.size = 12;
    st.color = SDL_Color{ 190, 175, 140, 255 };
    const char* part = kShopParts[selected_];
    TextRender::Get().Draw(part[0] ? ("(可炼化" + std::string(part) + ")") : "", windowX + 290, windowY + 70, st);

    struct Row { const char* label; std::string value; int y; };
    Row rows[] = {
        { "段位", Num(e->rank), 92 },
        { "等级", Num(e->level), 114 },
        { "熟练", Num(e->proficiency), 136 },
        { "次数", "", 192 },
        { "体力", Num(times_ * 20) + "/" + Num(stamina_), 214 },
        { "金钱", Num((long long)times_ * 100000), 236 },
        { "熟练", Num((e->level + 1) * 2), 310 },
        { "金钱", Num((long long)(e->level + 1) * 250), 332 },
        { "等级", Num(kRankNeed[std::min<int>((int)e->rank, 7)]) + "/" + Num(e->level), 407 },
        { "金钱", Num((long long)kRankNeed[std::min<int>((int)e->rank, 7)] * 250000), 428 },
    };
    for (const auto& r : rows)
    {
        TextRender::Get().Draw(r.label, windowX + 252, windowY + r.y, st);
        if (!r.value.empty())
            TextRender::Get().DrawIn(r.value, SDL_Rect{ windowX + 285, windowY + r.y, 100, 16 }, st);
    }
}

void WorkshopMasterWindow::DrawTimesCombo()
{
    TextStyle st;
    st.size = 12;
    st.align = TextAlign::Left;
    st.color = SDL_Color{ 255, 235, 170, 255 };

    // 文本组合本体（lua 288,189 100×20）
    UiDraw::Fill(renderer_, windowX + 288, windowY + 189, 100, 20, 32, 22, 14, 240);
    UiDraw::Frame(renderer_, windowX + 288, windowY + 189, 100, 20,
                  timesDrop_ ? 220 : 140, timesDrop_ ? 190 : 110, timesDrop_ ? 110 : 55);
    TextRender::Get().DrawIn(kTimesText[times_ == 1 ? 0 : times_ == 5 ? 1 : times_ == 10 ? 2 : 3],
                             SDL_Rect{ windowX + 294, windowY + 191, 70, 16 }, st);
    TextRender::Get().Draw("v", windowX + 371, windowY + 189, st);

    if (!timesDrop_) return;
    // 下拉 4 项，每项 100×20
    for (int i = 0; i < 4; ++i)
    {
        const int y = windowY + 209 + i * 20;
        const bool sel = (times_ == kTimesValues[i]);
        UiDraw::Fill(renderer_, windowX + 288, y, 100, 20, sel ? 78 : 32, sel ? 54 : 22, sel ? 26 : 14, 245);
        UiDraw::Frame(renderer_, windowX + 288, y, 100, 20, 140, 110, 55);
        TextRender::Get().DrawIn(kTimesText[i], SDL_Rect{ windowX + 294, y + 2, 70, 16 }, st);
    }
}

void WorkshopMasterWindow::DrawButtons()
{
    if (profBtn_) profBtn_->Render();
    if (levelBtn_) levelBtn_->Render();
    if (rankBtn_) rankBtn_->Render();
}

int WorkshopMasterWindow::ShopAt(int mx, int my) const
{
    for (int k = 0; k < 5; ++k)
    {
        const int y = windowY + 57 + k * 67;
        if (mx >= windowX + 23 && mx < windowX + 215 && my >= y && my < y + 65) return k;
    }
    return -1;
}

bool WorkshopMasterWindow::InTimesCombo(int mx, int my) const
{
    return mx >= windowX + 288 && mx < windowX + 388 &&
           my >= windowY + 189 && my < windowY + 209;
}

int WorkshopMasterWindow::TimesDropAt(int mx, int my) const
{
    if (!timesDrop_) return 0;
    if (mx < windowX + 288 || mx >= windowX + 388) return 0;
    for (int i = 0; i < 4; ++i)
    {
        const int y = windowY + 209 + i * 20;
        if (my >= y && my < y + 20) return kTimesValues[i];
    }
    return 0;
}

int WorkshopMasterWindow::TimesAt(int mx, int my) const
{
    return TimesDropAt(mx, my);
}

bool WorkshopMasterWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kW && my >= windowY && my < windowY + kH;
}

bool WorkshopMasterWindow::IsDragArea(int mx, int my) const
{
    // 全窗空白可拖（lua 窗口口径）
    return IsInWindow(mx, my);
}

bool WorkshopMasterWindow::HandleEvent(const SDL_Event& e)
{
    if (!IsOpen()) return false;
    if (UIWindow::HandleEvent(e)) return true;

    if (e.type == SDL_MOUSEMOTION)
    {
        if (closeBtn_) closeBtn_->HandleEventAt(e, e.motion.x, e.motion.y);
        if (profBtn_) profBtn_->HandleEventAt(e, e.motion.x, e.motion.y);
        if (levelBtn_) levelBtn_->HandleEventAt(e, e.motion.x, e.motion.y);
        if (rankBtn_) rankBtn_->HandleEventAt(e, e.motion.x, e.motion.y);
        return IsInWindow(e.motion.x, e.motion.y);
    }

    if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP)
    {
        if (closeBtn_ && closeBtn_->HandleEventAt(e, e.button.x, e.button.y)) return true;
        if (profBtn_ && profBtn_->HandleEventAt(e, e.button.x, e.button.y)) return true;
        if (levelBtn_ && levelBtn_->HandleEventAt(e, e.button.x, e.button.y)) return true;
        if (rankBtn_ && rankBtn_->HandleEventAt(e, e.button.x, e.button.y)) return true;

        if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT)
        {
            const int t = TimesAt(e.button.x, e.button.y);
            if (t > 0) { times_ = t; timesDrop_ = false; return true; }
            if (timesDrop_)
            {
                timesDrop_ = false;
                return true;   // 点在下拉外：只收起
            }
            if (InTimesCombo(e.button.x, e.button.y))
            {
                timesDrop_ = true;
                return true;
            }
            const int shop = ShopAt(e.button.x, e.button.y);
            if (shop >= 0) { selected_ = shop; return true; }
        }
        return IsInWindow(e.button.x, e.button.y);
    }
    return false;
}


