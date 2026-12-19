#include "ui/PetAdoptWindow.h"

#include "res/HeroAnim.h"
#include "ui/MultiSelectButton.h"
#include "ui/UiDraw.h"
#include "ui/TextRender.h"
#include "utils.hpp"

#include <algorithm>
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

// lua 宠物领养.lua 的 _介绍（12 生肖）
const char* kIntro[12] = {
    "生肖鼠\n十二生肖里最精明能干的动物，知识丰富充满智慧，既有魅力又充满侵略性。",
    "生肖牛\n稳重.辛勤.诚恳.沉默寡言，是最嘉的完成者和执行者，强大而持久的耐力是牛的优点，但也不可掩饰牛也略微显得缓慢和极端固执。",
    "生肖虎\n威猛而充满创造力，特立独行不拘于常规，特别拥有自我意识，老虎似乎天生就有赚钱的运气和本能。",
    "生肖兔\n优雅而高贵.对艺术.音乐.历史和文学都有强烈的兴趣。他们喜欢和平安静。但这并不意味兔子是一种软弱可欺的动物。",
    "生肖龙\n具有权威性.对任何事物都充满热情.而且似乎永不之疲倦，他们的身上有散发着健康的气息和无穷的精力。",
    "生肖蛇\n美丽的生物，他们都比较孤芳自赏。当然,蛇也确实漂亮和聪明。它们多半控制欲比较强。 ",
    "生肖马\n追求自由的动物，可能会有点独断专行。马的学习能力也非常强。不过这也导致马有时候可能三心二意。",
    "生肖羊\n最具有创造力。不过他们通常都需要有人催逼才能成功。在天赋之下羊又可以承担巨大的工作量，即使是枯燥而漫长的工作也能完成。",
    "生肖猴\n稳定而且正直，又有点女子气。总是受人喜爱。而最令人欣赏的是猴解决问题的能力。他们多半对什么都很有兴趣。",
    "生肖鸡\n比较夸张.喜欢追随时尚和流行。热爱修饰。虽然看起来比较另类，其实鸡是很保守的。它们喜欢尝试各种东西。",
    "生肖狗\n是正义的代名词，他们考虑周详。聪明有信心.诚实.忠心.勇于献身。对于主人有着最忠诚的个性。狗最擅长契而不舍的完成一件事",
    "生肖猪\n强壮而温和.吸引人而诚实。不善言辞，但很喜欢舒适的生活。但猪总是相当精明。而且它们也确实有令人羡慕的好运气。"
};

} // namespace

PetAdoptWindow::PetAdoptWindow() = default;

PetAdoptWindow::~PetAdoptWindow()
{
    closeBtn_.reset();
    adoptBtn_.reset();
    DestroyAnims();
    panelWas_.Destroy();
    selectWas_.Destroy();
}

void PetAdoptWindow::DestroyAnims()
{
    for (int i = 0; i < 12; ++i)
    {
        if (anims_[i])
        {
            anims_[i]->anims[0].Destroy();
            delete anims_[i];
            anims_[i] = nullptr;
        }
    }
}

bool PetAdoptWindow::Init(SDL_Renderer* r, int screenW, int screenH)
{
    r_ = r;
    screenW_ = screenW;
    screenH_ = screenH;

    std::vector<uint8_t> buf;
    if (!ReadLooseRes("gires2/0x8A700B0A.tcp", buf)) return false;
    if (!panelWas_.LoadFromMemory(r, buf.data(), buf.size())) return false;

    if (!ReadLooseRes("gires3/button/领养选择框.tcp", buf)) return false;
    if (!selectWas_.LoadFromMemory(r, buf.data(), buf.size())) return false;

    closeBtn_.reset(new MultiSelectButton());
    closeBtn_->Init(r, MultiSelectButton::Style::Button,
                    "gires4/经典红木/窗口底图/关闭按钮.tcp", "", "", 23, 23);
    closeBtn_->OnClick = [this]() { Close(); };

    adoptBtn_.reset(new MultiSelectButton());
    adoptBtn_->Init(r, MultiSelectButton::Style::Button,
                    "gires4/经典红木/元件按钮/按钮.tcp", "领  养", "", 86, 24);
    adoptBtn_->OnClick = [this]() {
        if (OnAdopt) OnAdopt(selected_);
        Close();
    };

    desc_.SetRenderer(r);
    desc_.SetFont(15, false);
    desc_.SetWidth(130);
    desc_.SetLineSpacing(2);
    desc_.SetText(kIntro[0]);

    windowX = (screenW > 0) ? (screenW - kPanelW) / 2 : 0;
    windowY = (screenH > 0) ? (screenH - kPanelH) / 2 : 0;

    Layout();
    return true;
}

void PetAdoptWindow::CenterOn(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    windowX = (screenW - kPanelW) / 2;
    windowY = (screenH - kPanelH) / 2;
    Layout();
}

void PetAdoptWindow::Toggle(int screenW, int screenH)
{
    if (IsOpen())
    {
        Close();
        return;
    }
    CenterOn(screenW, screenH);
    SetSelected(1);
    Open();
}

void PetAdoptWindow::OpenFor(int screenW, int screenH)
{
    CenterOn(screenW, screenH);
    SetSelected(1);
    Open();
}

void PetAdoptWindow::Layout()
{
    if (closeBtn_)
        closeBtn_->SetBounds(windowX + kPanelW - 26, windowY + 2, 23, 23);
    if (adoptBtn_)
        adoptBtn_->SetBounds(windowX + 369, windowY + 340, 86, 24);
}

bool PetAdoptWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kPanelW &&
           my >= windowY && my < windowY + kPanelH;
}

bool PetAdoptWindow::IsDragArea(int mx, int my) const
{
    // 全窗空白可拖（lua 窗口口径）
    return IsInWindow(mx, my);
}

void PetAdoptWindow::OnMove()
{
    Layout();
}

int PetAdoptWindow::SlotAt(int mx, int my) const
{
    for (int i = 1; i <= 12; ++i)
    {
        const int l = (i - 1) % 4 + 1;
        const int h = (i - 1) / 4 + 1;
        const int x = windowX + 30 + (l - 1) * 79;
        const int y = windowY + 48 + (h - 1) * 109;
        if (mx >= x && mx < x + 68 && my >= y && my < y + 100)
            return i;
    }
    return 0;
}

void PetAdoptWindow::SetSelected(int i)
{
    if (i < 1) i = 1;
    if (i > 12) i = 12;
    selected_ = i;
    desc_.SetText(kIntro[i - 1]);
    EnsureAnim(i);
}

void PetAdoptWindow::EnsureAnim(int i)
{
    if (!r_ || i < 1 || i > 12) return;
    if (anims_[i - 1]) return;
    if (animTried_[i - 1]) return;
    animTried_[i - 1] = true;

    HeroAnim* a = new HeroAnim();
    // lua：require('对象/基类/动作') {外形 = 4000 + i, 模型 = 'stand'}
    if (a->LoadFromMemory(r_, 4000 + i))
    {
        a->Play(HeroAnim::Action::Stand);
        anims_[i - 1] = a;
    }
    else
    {
        Log("[PETADOPT] 外形 %d 站立动画缺失\n", 4000 + i);
        delete a;
    }
}

void PetAdoptWindow::Update()
{
    // lua 按钮:更新(dt) 只更新当前选中格
    if (selected_ >= 1 && selected_ <= 12 && anims_[selected_ - 1])
        anims_[selected_ - 1]->Update();
}

void PetAdoptWindow::Render()
{
    if (!IsOpen() || !r_) return;

    const WasFrame* f0 = panelWas_.GetFrame(0);
    if (f0 && f0->tex)
    {
        const SDL_Rect dst{ windowX, windowY, f0->width, f0->height };
        UiDraw::Blit(r_, f0->tex, nullptr, &dst);
    }

    // 12 个格子的宠物动画（lua 每个单选按钮:显示 → 动画:显示(x+40, y+70)）
    for (int i = 1; i <= 12; ++i)
    {
        EnsureAnim(i);
        if (!anims_[i - 1]) continue;
        const int l = (i - 1) % 4 + 1;
        const int h = (i - 1) / 4 + 1;
        const int x = windowX + 30 + (l - 1) * 79;
        const int y = windowY + 48 + (h - 1) * 109;
        anims_[i - 1]->Render(r_, x + 40, y + 70);
    }

    // 选中框（lua 前显示：选中框:显示 在选中格，拉伸到 68x100）
    if (selected_ >= 1 && selected_ <= 12)
    {
        const WasFrame* sf = selectWas_.GetFrame(0);
        if (sf && sf->tex)
        {
            const int l = (selected_ - 1) % 4 + 1;
            const int h = (selected_ - 1) / 4 + 1;
            const SDL_Rect dst{ windowX + 30 + (l - 1) * 79, windowY + 48 + (h - 1) * 109, 68, 100 };
            UiDraw::Blit(r_, sf->tex, nullptr, &dst);
        }
    }

    // 介绍文本 (350,50,130,240)
    desc_.Draw(r_, windowX + 350, windowY + 50);

    if (adoptBtn_) adoptBtn_->Render();
    if (closeBtn_) closeBtn_->Render();
}

bool PetAdoptWindow::HandleEvent(const SDL_Event& e)
{
    bool consumed = UIWindow::HandleEvent(e);
    if (!IsOpen()) return consumed;

    int mx = 0, my = 0;
    if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP)
    {
        mx = e.button.x; my = e.button.y;
    }
    else if (e.type == SDL_MOUSEMOTION)
    {
        mx = e.motion.x; my = e.motion.y;
    }

    if (closeBtn_) consumed |= closeBtn_->HandleEventAt(e, mx, my);
    if (adoptBtn_) consumed |= adoptBtn_->HandleEventAt(e, mx, my);

    if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT)
    {
        const int slot = SlotAt(mx, my);
        if (slot > 0)
        {
            SetSelected(slot);
            return true;
        }
    }

    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT &&
        IsInWindow(mx, my))
    {
        if (!consumed) KeepPendingDrag();      // 空白处：这一下照样能拖窗
        consumed = true;
    }

    return consumed;
}
