#include "ui/ReincarnPickWindow.h"

#include <algorithm>
#include <cstdio>

#include "core/Reincarn.hpp"
#include "res/HeroAnim.h"
#include "res/Image.h"
#include "ui/RichText.h"
#include "ui/TextRender.h"
#include "ui/UiDraw.h"
#include "utils.hpp"

namespace
{
const int kW = 566, kH = 465;
const int kRegionX = 50, kRegionY = 56;
const int kCellW = 67, kCellH = 80;
const int kColX[2] = { 15, 90 };
const int kRowY[3] = { 23, 113, 203 };

bool LoadWas(Was& w, SDL_Renderer* r, const char* rel)
{
    return w.Load(r, ResDataPathGbk(rel).c_str());
}
} // namespace

ReincarnPickWindow::~ReincarnPickWindow()
{
    for (auto& f : faces_)
        if (f.img) f.img->Release();
    faces_.clear();
    if (altBg_) { altBg_->Release(); altBg_ = nullptr; }
    delete desc_;
    desc_ = nullptr;
}

bool ReincarnPickWindow::Init(SDL_Renderer* r, int screenW, int screenH, Mode mode)
{
    renderer_ = r;
    screenW_ = screenW;
    screenH_ = screenH;
    mode_ = mode;
    LoadAssets();
    desc_ = new RichText();
    desc_->SetRenderer(r);
    desc_->SetFont(13, false);
    desc_->SetWidth(222);
    CenterOn(screenW, screenH);
    return true;
}

void ReincarnPickWindow::LoadAssets()
{
    if (!renderer_ || assetsLoaded_) return;
    LoadWas(panelBase_, renderer_, "gires4/经典红木/窗口底图/普通界面底.tcp");
    LoadWas(panelFlower_, renderer_, "gires4/经典红木/窗口底图/普通界面花.tcp");
    LoadWas(btnWas_, renderer_, "gires4/经典红木/元件按钮/按钮.tcp");
    LoadWas(tagWas_, renderer_, "gires4/经典红木/元件按钮/标签.tcp");
    LoadWas(tagBarWas_, renderer_, "gires4/经典红木/元件按钮/标签栏底图.tcp");
    LoadWas(radioWas_, renderer_, "gires4/经典红木/元件按钮/单选框.tcp");
    LoadWas(selectWas_, renderer_, "gires4/通用/红色选择框56.tcp");
    LoadWas(animBoxWas_, renderer_, "gires4/经典红木/元件按钮/动画展示框.tcp");
    LoadWas(multiBoxWas_, renderer_, "gires4/经典红木/元件按钮/多行文本框.tcp");
    LoadWas(customTabWas_, renderer_, "ui/0x00000041.tcp");
    closeLoaded_ = LoadWas(closeWas_, renderer_, "gires4/经典红木/窗口底图/关闭按钮.tcp");
    if (mode_ == Mode::Reselect)
    {
        altBg_ = Image::CreateFromFile(ResDataPathGbk("ui/zzzh.png").c_str());
        if (!altBg_) Log("[REINCPICK] 缺 ui/zzzh.png，重选窗口回落经典红木底色\n");
    }
    assetsLoaded_ = true;
}

void ReincarnPickWindow::CenterOn(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    windowX = (screenW - kW) / 2;
    windowY = (screenH - kH) / 2;
    if (windowX < 0) windowX = 0;
    if (windowY < 0) windowY = 0;
}

void ReincarnPickWindow::OnMove()
{
    if (desc_) desc_->SetWidth(222);
}

int ReincarnPickWindow::VisibleCount() const
{
    int n = 3;
    if (turn_ >= 3) n = 5;
    else if (turn_ >= 1) n = 4;
    if (race_ == 4) n = std::min(n, 3);
    return n;
}

void ReincarnPickWindow::OpenWith(int turn, int screenW, int screenH)
{
    turn_ = turn;
    race_ = 1;
    sex_ = 1;
    for (int r = 0; r < 5; ++r)
        for (int s = 0; s < 3; ++s)
            pick_[r][s] = 0;
    CenterOn(screenW, screenH);
    ReloadAvatars();
    Open();
    Activate();
    Log("[REINCPICK] 打开 %s turn=%d 外形候选=%zu\n",
        mode_ == Mode::RaceChange ? "转种族" : "转生重选", turn_, avatarsForShow_.size());
}

void ReincarnPickWindow::ReloadAvatars()
{
    avatarsForShow_ = Reincarn::AvatarsForChange(race_, sex_, turn_);
    if (avatarsForShow_.empty()) return;
    int& pick = pick_[race_][sex_];
    if (pick < 0) pick = 0;
    if (pick >= (int)avatarsForShow_.size()) pick = (int)avatarsForShow_.size() - 1;
    shape_ = avatarsForShow_[pick];

    for (auto& f : faces_)
        if (f.img) f.img->Release();
    faces_.clear();
    for (int sh : avatarsForShow_)
    {
        Face f;
        f.shape = sh;
        char p[96];
        std::snprintf(p, sizeof p, "photo/face/%d.tga", sh);
        f.img = Image::CreateFromFile(ResDataPathGbk(p).c_str());
        if (!f.img) Log("[REINCPICK] 缺头像 %s\n", p);
        faces_.push_back(f);
    }
    if (desc_) desc_->SetText(Reincarn::DescOf(shape_));
    LoadPreviewAnim();
}

// lua 转种族窗口:置模型(n)：动画1 = 外形 n 的 attack 循环，动画2 = 外形 n+a 的 attack 循环
void ReincarnPickWindow::LoadPreviewAnim()
{
    anim1_.reset();
    anim2_.reset();
    if (mode_ != Mode::RaceChange || !renderer_ || shape_ <= 0) return;
    int a = 18;
    if (shape_ > 18 && shape_ < 60) a = 0;
    else if (shape_ >= 60) a = 6;
    auto make = [&](int sh, std::unique_ptr<HeroAnim>& out) {
        auto h = std::make_unique<HeroAnim>();
        h->mRenderer = renderer_;
        h->LoadFromMemory(renderer_, sh, false);
        h->SetDirection(0);            // lua 动作默认方向 = 1（第一个方向组）
        h->LoadAction(renderer_, sh, HeroAnim::Action::Attack);
        h->SetIgnoreTransform(true);   // UI 内预览，不跟随地图缩放
        h->PlayOnce(HeroAnim::Action::Attack, HeroAnim::Action::Attack);
        out = std::move(h);
    };
    make(shape_, anim1_);
    make(shape_ + a, anim2_);
}

void ReincarnPickWindow::Update()
{
    if (!IsOpen()) return;
    auto step = [](std::unique_ptr<HeroAnim>& h) {
        if (!h) return;
        if (h->Update())   // lua 置循环(true)：attack 播完立即重播
            h->PlayOnce(HeroAnim::Action::Attack, HeroAnim::Action::Attack);
    };
    step(anim1_);
    step(anim2_);
}

int ReincarnPickWindow::TabAt(int mx, int my) const
{
    const int hitH = (mode_ == Mode::Reselect && customTabWas_.GetFrame(0)) ? 25 : 41;
    if (my < windowY + 24 || my >= windowY + 24 + hitH) return -1;
    for (int i = 0; i < 4; ++i)
    {
        const int x = windowX + 66 + i * 89;
        if (mx >= x && mx < x + 80) return i + 1;
    }
    return -1;
}

int ReincarnPickWindow::GenderAt(int mx, int my) const
{
    if (my < windowY + 311 || my >= windowY + 325) return -1;
    if (mx >= windowX + 25 && mx < windowX + 39) return 1;
    if (mx >= windowX + 104 && mx < windowX + 118) return 2;
    return -1;
}

int ReincarnPickWindow::AvatarAt(int mx, int my) const
{
    for (int i = 0; i < (int)faces_.size() && i < 6; ++i)
    {
        const int col = i % 2;
        const int row = i / 2;
        const int x = windowX + kRegionX + kColX[col];
        const int y = windowY + kRegionY + kRowY[row];
        if (mx >= x && mx < x + kCellW && my >= y && my < y + kCellH) return i;
    }
    return -1;
}

bool ReincarnPickWindow::IsInWindow(int mx, int my) const
{
    return IsOpen() && mx >= windowX && mx < windowX + kW &&
           my >= windowY && my < windowY + kH;
}

bool ReincarnPickWindow::IsDragArea(int mx, int my) const
{
    return IsInWindow(mx, my);
}

bool ReincarnPickWindow::HandleEvent(const SDL_Event& e)
{
    if (!IsOpen()) return false;
    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT)
    {
        const int x = e.button.x, y = e.button.y;
        if (closeLoaded_ && x >= windowX + kW - 26 && x < windowX + kW - 2 &&
            y >= windowY + 2 && y < windowY + 26)
        {
            Close();
            if (OnClosed) OnClosed();
            return true;
        }
        if (x >= windowX + 350 && x < windowX + 420 && y >= windowY + 393 && y < windowY + 418)
        {
            if (OnConfirm) OnConfirm(race_, sex_, shape_);
            return true;
        }
        const int tab = TabAt(x, y);
        if (tab > 0)
        {
            race_ = tab;
            ReloadAvatars();
            return true;
        }
        const int g = GenderAt(x, y);
        if (g > 0)
        {
            sex_ = g;
            ReloadAvatars();
            return true;
        }
        const int a = AvatarAt(x, y);
        if (a >= 0 && a < (int)avatarsForShow_.size())
        {
            pick_[race_][sex_] = a;
            shape_ = avatarsForShow_[a];
            if (desc_) desc_->SetText(Reincarn::DescOf(shape_));
            LoadPreviewAnim();
            return true;
        }
    }
    // 空白处左键交给 UIWindow（待命拖窗）、右键交给 UIWindow（关窗）
    if (UIWindow::HandleEvent(e)) return true;
    if (e.type == SDL_MOUSEMOTION) return IsInWindow(e.motion.x, e.motion.y);
    return false;
}

void ReincarnPickWindow::DrawPanel()
{
    const bool classic = (mode_ == Mode::RaceChange) || !altBg_;
    if (altBg_)
    {
        SDL_Texture* t = altBg_->AcquireTexture(renderer_);
        if (t)
        {
            SDL_Rect dst{ windowX, windowY, kW, kH };
            UiDraw::Blit(renderer_, t, nullptr, &dst);
        }
    }
    if (classic)
    {
        SDL_Texture* flower = panelFlower_.GetFrame(0) ? panelFlower_.GetFrame(0)->tex : nullptr;
        if (flower)
        {
            SDL_Rect src{ 0, 0, std::min(kW - 6, panelFlower_.GetWidth()),
                          std::min(kH - 3, panelFlower_.GetHeight()) };
            SDL_Rect dst{ windowX + 3, windowY, kW - 6, kH - 3 };
            UiDraw::Blit(renderer_, flower, &src, &dst);
        }
        SDL_Texture* base = panelBase_.GetFrame(0) ? panelBase_.GetFrame(0)->tex : nullptr;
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
        const char* title = mode_ == Mode::RaceChange ? "转换种族" : "转生重选";
        TextRender::Get().DrawIn(title, SDL_Rect{ windowX, windowY + 7, kW, 18 }, st);
    }
    if (mode_ == Mode::RaceChange)
    {
        // 标签栏底图 (43,58) 宽 492 / 动画展示框 (286,249) / 多行文本框 (395,249)
        SDL_Texture* bar = tagBarWas_.GetFrame(0) ? tagBarWas_.GetFrame(0)->tex : nullptr;
        if (bar)
            UiDraw::NineSlice(renderer_, bar, tagBarWas_.GetWidth(), tagBarWas_.GetHeight(),
                              windowX + 43, windowY + 58, 492, tagBarWas_.GetHeight(), 10);
        DrawPreviewBoxes();
        // 竖排 "武器预览" (257,278,15,80)
        TextStyle vst;
        vst.size = 14;
        vst.color = SDL_Color{ 240, 230, 190, 255 };
        const std::string vt = "武器预览";
        int vi = 0;
        for (size_t i = 0; i < vt.size(); )
        {
            unsigned char c = (unsigned char)vt[i];
            int n = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
            if (i + n > vt.size()) n = 1;
            std::string ch = vt.substr(i, n);
            TextRender::Get().DrawIn(ch, SDL_Rect{ windowX + 257, windowY + 278 + vi * 16, 15, 16 }, vst);
            vi++;
            i += n;
        }
    }
}

void ReincarnPickWindow::DrawPreviewBoxes()
{
    auto drawBox = [&](Was& w, int x, int y, int ww, int hh) {
        SDL_Texture* tex = w.GetFrame(0) ? w.GetFrame(0)->tex : nullptr;
        if (tex)
            UiDraw::NineSlice(renderer_, tex, w.GetWidth(), w.GetHeight(), x, y, ww, hh, 8);
        else
            UiDraw::Frame(renderer_, x, y, ww, hh, 170, 145, 100);
    };
    drawBox(animBoxWas_, windowX + 286, windowY + 249, 98, 132);
    drawBox(multiBoxWas_, windowX + 395, windowY + 249, 98, 132);
    // lua 转种族窗口:显示：动画1 @ (275+60, 300+50)，动画2 @ (385+60, 300+50)
    if (anim1_) anim1_->Render(renderer_, windowX + 335, windowY + 350);
    if (anim2_) anim2_->Render(renderer_, windowX + 445, windowY + 350);
}

void ReincarnPickWindow::DrawTabs()
{
    static const char* names[4] = { "人族", "魔族", "仙族", "鬼族" };
    const bool custom = (mode_ == Mode::Reselect && customTabWas_.GetFrame(0));
    SDL_Texture* tab = tagWas_.GetFrame(0) ? tagWas_.GetFrame(0)->tex : nullptr;
    SDL_Texture* ctab = custom ? customTabWas_.GetFrame(0)->tex : nullptr;
    for (int i = 0; i < 4; ++i)
    {
        const int x = windowX + 66 + i * 89;
        const int y = windowY + 24;
        const bool on = (race_ == i + 1);
        if (custom && ctab)
        {
            // lua 创建自定义小标签按钮：选中 80×25 @ y；未选中 80×20 @ y+5，文字黑色
            const int drawY = y + (on ? 0 : 5);
            const int drawH = on ? 25 : 20;
            UiDraw::NineSlice(renderer_, ctab, customTabWas_.GetWidth(), customTabWas_.GetHeight(),
                              x, drawY, 80, drawH, 8);
            TextStyle st;
            st.size = 14;
            st.bold = true;
            st.align = TextAlign::Center;
            st.color = SDL_Color{ 8, 4, 8, 255 };
            TextRender::Get().DrawIn(names[i], SDL_Rect{ x, y, 80, 25 }, st);
            continue;
        }
        // lua 创建标签按钮：选中 80×41 @ y；未选中 80×32 @ y+6（置中心(0,-6)）
        const int drawY = y + (on ? 0 : 6);
        const int drawH = on ? 41 : 32;
        if (tab)
            UiDraw::NineSlice(renderer_, tab, tagWas_.GetWidth(), tagWas_.GetHeight(),
                              x, drawY, 80, drawH, 10);
        else
        {
            UiDraw::Fill(renderer_, x, drawY, 80, drawH, on ? 110 : 70, on ? 78 : 52, 40, 235);
            UiDraw::Frame(renderer_, x, drawY, 80, drawH, 190, 160, 110);
        }
        TextStyle st;
        st.size = 16;
        st.bold = true;
        st.align = TextAlign::Center;
        st.color = SDL_Color{ 187, 165, 75, 255 };
        TextRender::Get().DrawIn(names[i], SDL_Rect{ x, drawY, 80, 41 }, st);
    }
}

void ReincarnPickWindow::DrawGender()
{
    static const char* labels[4][2] = {
        { "男人", "女人" }, { "男魔", "女魔" }, { "男仙", "女仙" }, { "男鬼", "女鬼" }
    };
    const int r = std::max(1, std::min(4, race_)) - 1;
    for (int i = 0; i < 2; ++i)
    {
        const int x = windowX + (i == 0 ? 25 : 104);
        const int y = windowY + 311;
        const bool on = (sex_ == i + 1);
        if (radioWas_.GetFrame(on ? 1 : 0))
        {
            SDL_Rect src{ 0, 0, radioWas_.GetWidth(), radioWas_.GetHeight() };
            SDL_Rect dst{ x, y, 14, 14 };
            UiDraw::Blit(renderer_, radioWas_.GetFrame(on ? 1 : 0)->tex, &src, &dst);
        }
        else
            UiDraw::Frame(renderer_, x, y, 14, 14, on ? 220 : 150, on ? 190 : 130, 80);
        TextStyle st;
        st.size = 13;
        st.color = (mode_ == Mode::Reselect && altBg_) ? SDL_Color{ 8, 4, 8, 255 }
                                                      : SDL_Color{ 255, 255, 255, 255 };
        TextRender::Get().Draw(labels[r][i], x + 22, y, st);
    }
}

void ReincarnPickWindow::DrawAvatars()
{
    for (int i = 0; i < (int)faces_.size() && i < 6; ++i)
    {
        const int col = i % 2;
        const int row = i / 2;
        const int x = windowX + kRegionX + kColX[col];
        const int y = windowY + kRegionY + kRowY[row];
        if (i == pick_[race_][sex_] && selectWas_.GetFrame(0))
        {
            SDL_Rect src{ 0, 0, selectWas_.GetWidth(), selectWas_.GetHeight() };
            SDL_Rect dst{ x, y, kCellW, kCellH };
            UiDraw::Blit(renderer_, selectWas_.GetFrame(0)->tex, &src, &dst);
        }
        UiDraw::Frame(renderer_, x, y, kCellW, kCellH, 120, 100, 60);
        if (faces_[i].img)
        {
            SDL_Texture* t = faces_[i].img->AcquireTexture(renderer_);
            if (t)
            {
                SDL_Rect dst{ x + 2, y + 2, kCellW - 4, kCellH - 4 };
                SDL_RenderCopy(renderer_, t, nullptr, &dst);
            }
        }
    }
}

void ReincarnPickWindow::DrawInfo()
{
    if (desc_)
    {
        UiDraw::Fill(renderer_, windowX + 275, windowY + 78, 232, 140,
                     altBg_ ? 255 : 24, altBg_ ? 255 : 18, altBg_ ? 255 : 12,
                     altBg_ ? 210 : 180);
        desc_->Draw(renderer_, windowX + 275, windowY + 78);
    }

    if (btnWas_.GetFrame(0))
    {
        SDL_Rect src{ 0, 0, btnWas_.GetWidth(), btnWas_.GetHeight() };
        SDL_Rect dst{ windowX + 350, windowY + 393, 70, 25 };
        UiDraw::Blit(renderer_, btnWas_.GetFrame(0)->tex, &src, &dst);
    }
    else
        UiDraw::Fill(renderer_, windowX + 350, windowY + 393, 70, 25, 92, 68, 42, 230);
    {
        TextStyle st;
        st.size = 14;
        st.bold = true;
        st.align = TextAlign::Center;
        st.color = SDL_Color{ 187, 165, 75, 255 };
        const char* txt = mode_ == Mode::RaceChange ? "转种族" : "确  定";
        TextRender::Get().DrawIn(txt, SDL_Rect{ windowX + 350, windowY + 393, 70, 25 }, st);
    }

    if (closeLoaded_ && closeWas_.GetFrame(0))
    {
        SDL_Rect src{ 0, 0, closeWas_.GetWidth(), closeWas_.GetHeight() };
        SDL_Rect dst{ windowX + kW - 26, windowY + 2, 24, 24 };
        UiDraw::Blit(renderer_, closeWas_.GetFrame(0)->tex, &src, &dst);
    }
}

void ReincarnPickWindow::Render()
{
    if (!IsOpen() || !renderer_) return;
    DrawPanel();
    DrawTabs();
    DrawGender();
    DrawAvatars();
    DrawInfo();
}