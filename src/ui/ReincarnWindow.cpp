#include "ui/ReincarnWindow.h"

#include <cstdio>
#include <cstdlib>

#include "core/Reincarn.hpp"
#include "res/Image.h"
#include "ui/UiDraw.h"
#include "ui/TextRender.h"
#include "utils.hpp"

namespace
{
const int kW = 566, kH = 465;
const int kRegionX = 50, kRegionY = 56;
const int kCellW = 67, kCellH = 80;
const int kColX[2] = { 15, 90 };
const int kRowY[3] = { 23, 113, 203 };

// lua 转生窗口.lua:16 _说明（只保留文本质，头像动画略）
const char* kDesc[] = {
    "",
    "逍遥生#r【种族】人【性别】男#r【武器】扇或剑#r一袭白衫一把铁扇或一柄长剑,凭此三物而走遍江湖。",
    "剑侠客#r【种族】人【性别】男#r【武器】剑或锤#r潇洒倜傥，风度不凡。",
    "猛壮士#r【种族】人【性别】男#r【武器】斧头或拳套#r豪迈而不拘小节，讲义气重情谊。",
    "俏千金#r【种族】人【性别】女#r【武器】刀或枪#r出身于富贵之家，却不喜欢养尊处优。",
    "飞燕女#r【种族】人【性别】女#r【武器】钩或鞭#r从小被异人带进深山修炼武艺。",
    "英女侠#r【种族】人【性别】女#r【武器】刀或棒#r名士之女，贤淑端庄。",
    "巨魔王#r【种族】魔【性别】男#r【武器】刀或枪#r魔族之子，以庞大身形及天生神力著称。",
    "夺命妖#r【种族】魔【性别】男#r【武器】刀或幡#r有阴间「夺命杀手」之称。",
    "虎头怪#r【种族】魔【性别】男#r【武器】棒或枪#r足智多谋，力量与智慧的结合体。",
    "狐美人#r【种族】魔【性别】女#r【武器】爪或鞭#r天生对动物有着特别的感情。",
    "骨精灵#r【种族】魔【性别】女#r【武器】棒或剑#r不死白骨吸取天地养分多年所化。",
    "小蛮妖#r【种族】魔【性别】女#r【武器】钩或刀#r刁蛮任性，性格泼辣。",
    "神天兵#r【种族】仙【性别】男#r【武器】枪或锤#r昔日殷商守城将，一身殉国千古闻。",
    "龙战将#r【种族】仙【性别】男#r【武器】棒或爪#r身经百战的天界神将。",
    "智圣仙#r【种族】仙【性别】男#r【武器】拂尘或剑#r修道多年的神仙。",
    "舞天姬#r【种族】仙【性别】女#r【武器】飘带或棒#r美貌、优雅而高贵。",
    "精灵仙#r【种族】仙【性别】女#r【武器】拳套或环#r精灵调皮，爱恶作剧。",
    "玄剑娥#r【种族】仙【性别】女#r【武器】枪或剑#r神将之后，自小习武。",
};

std::string DescOf(int shape)
{
    if (shape >= 1 && shape <= 18) return kDesc[shape];
    switch (shape)
    {
    case 40: return "飞剑侠#r【种族】人【性别】男#r【武器】剑或拳套#r行走江湖多年，现退隐江湖。";
    case 41: return "燕山雪#r【种族】人【性别】女#r【武器】剑或刀#r使得一手绝世剑法。";
    case 42: return "逆天魔#r【种族】魔【性别】男#r【武器】枪或斧#r吸取日月精华，潜心修行千年。";
    case 43: return "媚灵狐#r【种族】魔【性别】女#r【武器】刀或环#r千年灵狐，吸天地灵气。";
    case 44: return "武尊神#r【种族】仙【性别】男#r【武器】枪或爪#r天神之子，自幼在天宫勤修仙术。";
    case 45: return "玄天姬#r【种族】仙【性别】女#r【武器】飘带或环#r云鬓峨峨冰玉骨。";
    case 50: return "纯阳子#r【种族】人【性别】男#r【武器】扇或书#r风流倜傥一秀才，后因奇遇修行得道。";
    case 51: return "红拂女#r【种族】人【性别】女#r【武器】鞭或剑#r风尘三侠之一，以女流之身修武入道。";
    case 52: return "混天魔#r【种族】魔【性别】男#r【武器】刀或斧#r天庭诞生之前就存在的混世魔王。";
    case 53: return "九尾狐#r【种族】魔【性别】女#r【武器】爪或钩#r狐修千年得一尾，此妖共有九尾。";
    case 54: return "紫薇神#r【种族】仙【性别】男#r【武器】剑或幡#r北极中天紫薇大帝，斗部诸神之首。";
    case 55: return "霓裳仙#r【种族】仙【性别】女#r【武器】飘带或灯笼#r玉皇大帝之女，娇柔之状。";
    case 60: return "猎魂引#r【种族】鬼【性别】男#r【武器】枪或拳套#r生时打猎为生。";
    case 61: return "无涯子#r【种族】鬼【性别】男#r【武器】幡或书#r生前是容貌俊秀的皇子。";
    case 62: return "祭剑魂#r【种族】鬼【性别】男#r【武器】刀或剑#r兵器饮血越多，意识越强烈。";
    case 63: return "夜溪灵#r【种族】鬼【性别】女#r【武器】灯笼或环#r幽冥地府阴阳河中水灯化成的小鬼仙。";
    case 64: return "幽梦影#r【种族】鬼【性别】女#r【武器】环或飘带#r生于深宅大院，才名四起。";
    case 65: return "墨衣行#r【种族】鬼【性别】女#r【武器】鞭或钩#r生前是武艺高强的江湖女子。";
    }
    return "";
}

bool LoadWas(Was& w, SDL_Renderer* r, const char* rel)
{
    return w.Load(r, ResDataPathGbk(rel).c_str());
}
} // namespace

ReincarnWindow::~ReincarnWindow()
{
    for (auto& f : faces_)
        if (f.img) f.img->Release();
    faces_.clear();
}

bool ReincarnWindow::Init(SDL_Renderer* r, int screenW, int screenH)
{
    renderer_ = r;
    screenW_ = screenW;
    screenH_ = screenH;
    LoadAssets();
    desc_.SetRenderer(r);
    desc_.SetFont(13, false);
    desc_.SetWidth(222);
    CenterOn(screenW, screenH);
    return true;
}

void ReincarnWindow::LoadAssets()
{
    if (!renderer_ || assetsLoaded_) return;
    LoadWas(panelBase_, renderer_, "gires4/经典红木/窗口底图/普通界面底.tcp");
    LoadWas(panelFlower_, renderer_, "gires4/经典红木/窗口底图/普通界面花.tcp");
    LoadWas(btnWas_, renderer_, "gires4/经典红木/元件按钮/按钮.tcp");
    LoadWas(radioWas_, renderer_, "gires4/经典红木/元件按钮/单选框.tcp");
    LoadWas(selectWas_, renderer_, "gires4/通用/红色选择框56.tcp");
    closeLoaded_ = LoadWas(closeWas_, renderer_, "gires4/经典红木/窗口底图/关闭按钮.tcp");
    assetsLoaded_ = true;
}

void ReincarnWindow::CenterOn(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    windowX = (screenW - kW) / 2;
    windowY = (screenH - kH) / 2;
    if (windowX < 0) windowX = 0;
    if (windowY < 0) windowY = 0;
    LayoutControls();
}

void ReincarnWindow::LayoutControls()
{
    desc_.SetWidth(222);
}

void ReincarnWindow::OnMove()
{
    LayoutControls();
}

void ReincarnWindow::OpenWith(int turn, int screenW, int screenH)
{
    turn_ = turn;
    race_ = 1;
    sex_ = 1;
    CenterOn(screenW, screenH);
    ReloadAvatars();
    Open();
    Activate();
    Log("[REINC] 打开转生窗口 turn=%d 外形候选=%zu\n", turn_, avatars_.size());
}

void ReincarnWindow::ReloadAvatars()
{
    avatars_ = Reincarn::AvatarsFor(race_, sex_, turn_);
    if (avatars_.empty()) return;
    shape_ = avatars_[0];

    for (auto& f : faces_)
        if (f.img) f.img->Release();
    faces_.clear();
    for (int sh : avatars_)
    {
        Face f;
        f.shape = sh;
        char p[96];
        snprintf(p, sizeof p, "photo/face/%d.tga", sh);
        f.img = Image::CreateFromFile(ResDataPathGbk(p).c_str());
        if (!f.img) Log("[REINC] 缺头像 %s\n", p);
        faces_.push_back(f);
    }
    desc_.SetText(DescOf(shape_));
}

int ReincarnWindow::TabAt(int mx, int my) const
{
    if (my < windowY + 24 || my >= windowY + 49) return -1;
    for (int i = 0; i < 4; ++i)
    {
        const int x = windowX + 66 + i * 89;
        if (mx >= x && mx < x + 80) return i + 1;
    }
    return -1;
}

int ReincarnWindow::GenderAt(int mx, int my) const
{
    if (my < windowY + 311 || my >= windowY + 325) return -1;
    if (mx >= windowX + 25 && mx < windowX + 39) return 1;     // 男
    if (mx >= windowX + 104 && mx < windowX + 118) return 2;   // 女
    return -1;
}

int ReincarnWindow::AvatarAt(int mx, int my) const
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

bool ReincarnWindow::IsInWindow(int mx, int my) const
{
    return IsOpen() && mx >= windowX && mx < windowX + kW &&
           my >= windowY && my < windowY + kH;
}

bool ReincarnWindow::IsDragArea(int mx, int my) const
{
    return IsInWindow(mx, my) && my >= windowY && my < windowY + 24;
}

bool ReincarnWindow::HandleEvent(const SDL_Event& e)
{
    if (!IsOpen()) return false;
    const int mx = e.motion.x, my = e.motion.y;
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
        // 确定
        if (x >= windowX + 350 && x < windowX + 420 && y >= windowY + 393 && y < windowY + 417)
        {
            if (OnConfirm) OnConfirm(shape_);
            return true;
        }
        const int tab = TabAt(x, y);
        if (tab > 0) { race_ = tab; ReloadAvatars(); return true; }
        const int g = GenderAt(x, y);
        if (g > 0) { sex_ = g; ReloadAvatars(); return true; }
        const int a = AvatarAt(x, y);
        if (a >= 0 && a < (int)avatars_.size())
        {
            shape_ = avatars_[a];
            desc_.SetText(DescOf(shape_));
            return true;
        }
        if (IsInWindow(x, y)) Activate();
    }
    (void)mx; (void)my;
    return IsInWindow(e.motion.x, e.motion.y);
}

void ReincarnWindow::DrawPanel()
{
    SDL_Texture* base = (panelBase_.GetFrame(0) ? panelBase_.GetFrame(0)->tex : nullptr);
    SDL_Texture* flower = (panelFlower_.GetFrame(0) ? panelFlower_.GetFrame(0)->tex : nullptr);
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
    TextRender::Get().DrawIn("转  生", SDL_Rect{ windowX, windowY + 7, kW, 18 }, st);
}

void ReincarnWindow::DrawTabs()
{
    static const char* names[4] = { "人族", "魔族", "仙族", "鬼族" };
    for (int i = 0; i < 4; ++i)
    {
        const int x = windowX + 66 + i * 89;
        const int y = windowY + 24;
        const bool on = (race_ == i + 1);
        if (btnWas_.GetFrame(0))
        {
            SDL_Rect src{ 0, 0, btnWas_.GetWidth(), btnWas_.GetHeight() };
            SDL_Rect dst{ x, y, 80, 25 };
            UiDraw::Blit(renderer_, btnWas_.GetFrame(0)->tex, &src, &dst);
        }
        else
            UiDraw::Fill(renderer_, x, y, 80, 25, on ? 110 : 70, on ? 78 : 52, 40, 235);
        TextStyle st;
        st.size = 13;
        st.align = TextAlign::Center;
        st.color = on ? SDL_Color{ 255, 235, 150, 255 } : SDL_Color{ 220, 205, 170, 255 };
        TextRender::Get().DrawIn(names[i], SDL_Rect{ x, y, 80, 25 }, st);
    }
}

void ReincarnWindow::DrawGender()
{
    static const char* labels[2] = { "男人", "女人" };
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
        st.color = SDL_Color{ 255, 255, 255, 255 };
        TextRender::Get().Draw(labels[i], x + 22, y, st);
    }
}

void ReincarnWindow::DrawAvatars()
{
    for (int i = 0; i < (int)faces_.size() && i < 6; ++i)
    {
        const int col = i % 2;
        const int row = i / 2;
        const int x = windowX + kRegionX + kColX[col];
        const int y = windowY + kRegionY + kRowY[row];
        if (faces_[i].shape == shape_ && selectWas_.GetFrame(0))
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

void ReincarnWindow::DrawInfo()
{
    UiDraw::Fill(renderer_, windowX + 275, windowY + 78, 232, 140, 24, 18, 12, 180);
    desc_.Draw(renderer_, windowX + 280, windowY + 82);

    // 确定 / 关闭
    if (btnWas_.GetFrame(0))
    {
        SDL_Rect src{ 0, 0, btnWas_.GetWidth(), btnWas_.GetHeight() };
        SDL_Rect dst{ windowX + 350, windowY + 393, 70, 24 };
        UiDraw::Blit(renderer_, btnWas_.GetFrame(0)->tex, &src, &dst);
    }
    else
        UiDraw::Fill(renderer_, windowX + 350, windowY + 393, 70, 24, 92, 68, 42, 230);
    {
        TextStyle st;
        st.size = 13;
        st.align = TextAlign::Center;
        st.color = SDL_Color{ 255, 235, 170, 255 };
        TextRender::Get().DrawIn("确  定", SDL_Rect{ windowX + 350, windowY + 393, 70, 24 }, st);
    }

    if (closeLoaded_ && closeWas_.GetFrame(0))
    {
        SDL_Rect src{ 0, 0, closeWas_.GetWidth(), closeWas_.GetHeight() };
        SDL_Rect dst{ windowX + kW - 26, windowY + 2, 24, 24 };
        UiDraw::Blit(renderer_, closeWas_.GetFrame(0)->tex, &src, &dst);
    }
}

void ReincarnWindow::Render()
{
    if (!IsOpen() || !renderer_) return;
    DrawPanel();
    DrawTabs();
    DrawGender();
    DrawAvatars();
    DrawInfo();
}
