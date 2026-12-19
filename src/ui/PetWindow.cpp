#include "ui/PetWindow.h"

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

} // namespace

PetWindow::PetWindow() = default;

PetWindow::~PetWindow()
{
    watchBtn_.reset(); feedBtn_.reset(); refineBtn_.reset(); stallBtn_.reset();
    summonBtn_.reset(); renameBtn_.reset(); mountBtn_.reset(); artifactBtn_.reset();
    closeBtn_.reset(); nameBox_.reset();
    panelWas_.Destroy();
}

bool PetWindow::Init(SDL_Renderer* r, int screenW, int screenH)
{
    r_ = r;
    screenW_ = screenW;
    screenH_ = screenH;

    std::vector<uint8_t> buf;
    if (!ReadLooseRes("gires2/0xEB279C62.tcp", buf)) return false;
    if (!panelWas_.LoadFromMemory(r, buf.data(), buf.size())) return false;

    closeBtn_.reset(new MultiSelectButton());
    closeBtn_->Init(r, MultiSelectButton::Style::Button,
                    "gires4/经典红木/窗口底图/关闭按钮.tcp", "", "", 23, 23);
    closeBtn_->OnClick = [this]() { Close(); };

    // 观看 = lua 创建我的多选按钮2('观看按钮',27,170,'观 看','隐 藏',86)
    watchBtn_.reset(new MultiSelectButton());
    watchBtn_->Init(r, MultiSelectButton::Style::TextButton,
                    "gires4/经典红木/元件按钮/按钮.tcp", "观 看", "隐 藏", 86, 24);
    watchBtn_->OnToggle = [this](bool on)
    {
        info_.watching = on;
        if (OnWatch) OnWatch(on);     // lua: __rpc:宠物_观看(_数据.nid, not self.是否选中)
    };

    auto makeBig = [&](const char* text) -> std::unique_ptr<MultiSelectButton> {
        std::unique_ptr<MultiSelectButton> b(new MultiSelectButton());
        b->Init(r, MultiSelectButton::Style::Button,
                "gires4/经典红木/元件按钮/按钮.tcp", text, "", 85, 24);
        return b;
    };

    feedBtn_   = makeBig("喂  养");  feedBtn_->OnClick   = [this]() { if (OnFeed) OnFeed(); };
    refineBtn_ = makeBig("炼  妖");  refineBtn_->OnClick = [this]() { if (OnRefine) OnRefine(); };
    stallBtn_  = makeBig("摆  摊");  stallBtn_->OnClick  = [this]() { if (OnStall) OnStall(); };
    summonBtn_ = makeBig("召唤兽");  summonBtn_->OnClick = [this]() { if (OnSummon) OnSummon(); };
    renameBtn_ = makeBig("更改名称");
    renameBtn_->OnClick = [this]()
    {
        const std::string n = nameBox_ ? nameBox_->GetText() : std::string();
        if (OnRename) OnRename(n);
    };
    mountBtn_  = makeBig("坐  骑");  mountBtn_->OnClick  = [this]() { if (OnMount) OnMount(); };
    artifactBtn_ = makeBig("法  宝");
    artifactBtn_->OnClick = [this]() { if (OnArtifact) OnArtifact(); };

    TTF_Font* f = TextRender::Get().Font(14, false);
    nameBox_.reset(new TextBox(f, SDL_Color{ 255, 255, 255, 255 }, 88, 15));
    nameBox_->SetMaxLength(16);
    nameBox_->SetFocused(false);

    const WasFrame* f0 = panelWas_.GetFrame(0);
    windowX = (screenW > 0 && f0) ? (screenW - f0->width) / 2 : 0;
    windowY = (screenH > 0 && f0) ? (screenH - f0->height) / 2 : 0;

    Layout();
    return true;
}

void PetWindow::CenterOn(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    windowX = (screenW - kPanelW) / 2;
    windowY = (screenH - kPanelH) / 2;
    Layout();
}

void PetWindow::Toggle(int screenW, int screenH)
{
    if (IsOpen())
    {
        Close();
        return;
    }
    CenterOn(screenW, screenH);
    Open();
}

void PetWindow::Layout()
{
    // Init 之前（启动时窗口尺寸变化会先调 CenterOn → Layout）控件全是空的，
    // 这里必须整体短路：以前直接解引用 watchBtn_ 会在进游戏那一刻崩住。
    if (!watchBtn_) return;

    if (closeBtn_)
        closeBtn_->SetBounds(windowX + kPanelW - 26, windowY + 1, 23, 23);

    // 左侧 k=1..4：y = 170 + k*31 - 31
    watchBtn_->SetBounds(windowX + 27, windowY + 170, 86, 24);
    feedBtn_->SetBounds(windowX + 27, windowY + 201, 85, 24);
    refineBtn_->SetBounds(windowX + 27, windowY + 232, 85, 24);
    stallBtn_->SetBounds(windowX + 27, windowY + 263, 85, 24);

    // 右侧 k=5..8：y = 170 + (k-4)*31 - 31
    summonBtn_->SetBounds(windowX + 150, windowY + 170, 85, 24);
    renameBtn_->SetBounds(windowX + 150, windowY + 201, 85, 24);
    mountBtn_->SetBounds(windowX + 150, windowY + 232, 85, 24);
    artifactBtn_->SetBounds(windowX + 150, windowY + 263, 85, 24);

    if (nameBox_) nameBox_->SetPosition(windowX + 156, windowY + 44);
}

bool PetWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kPanelW &&
           my >= windowY && my < windowY + kPanelH;
}

bool PetWindow::IsDragArea(int mx, int my) const
{
    // 全窗空白可拖（lua 窗口口径）；名字输入框/按钮会认领按下
    return IsInWindow(mx, my);
}

void PetWindow::OnMove()
{
    Layout();
}

void PetWindow::SetInfo(const PetInfo& info)
{
    info_ = info;
    if (nameBox_)
    {
        nameBox_->SetText(info_.valid ? info_.name : std::string());
        nameBox_->SetFocused(false);
    }
    if (watchBtn_) watchBtn_->SetSelected(info_.watching, false);
    if (info_.shape > 0) EnsureAnim();
}

void PetWindow::EnsureAnim()
{
    if (animLoaded_ && animShape_ == info_.shape) return;
    anim_.anims[(int)HeroAnim::Action::Stand].Destroy();
    animLoaded_ = false;
    animShape_ = info_.shape;
    if (info_.shape <= 0 || !r_) return;
    animLoaded_ = anim_.LoadFromMemory(r_, info_.shape);
    if (animLoaded_)
        anim_.Play(HeroAnim::Action::Stand);
    else
        Log("[PET] 外形 %d 站立动画缺失\n", info_.shape);
}

void PetWindow::Update()
{
    if (animLoaded_) anim_.Update();
}

void PetWindow::DrawTexts()
{
    TextStyle st;
    st.size = 14;
    st.bold = false;
    st.color = SDL_Color{ 240, 230, 190, 255 };

    auto line = [&](const std::string& s, int y) {
        SDL_Rect box{ windowX + 156, windowY + y, 88, 15 };
        TextRender::Get().DrawIn(s, box, st);
    };

    if (!info_.valid)
    {
        line("-", 75);
        line("-", 106);
        line("-", 137);
        return;
    }
    line(std::to_string(info_.level), 75);
    line(std::to_string(info_.stamina) + "/" + std::to_string(info_.maxStamina), 106);
    line(std::to_string(info_.exp), 137);
}

void PetWindow::Render()
{
    if (!IsOpen() || !r_) return;

    const WasFrame* f0 = panelWas_.GetFrame(0);
    if (f0 && f0->tex)
    {
        const SDL_Rect dst{ windowX, windowY, f0->width, f0->height };
        UiDraw::Blit(r_, f0->tex, nullptr, &dst);
    }

    // lua 显示(x,y)：动画显示在 (x+60, y+125)
    if (animLoaded_) anim_.Render(r_, windowX + 60, windowY + 125);

    if (nameBox_) nameBox_->Draw(r_, windowX + 156, windowY + 44);

    DrawTexts();

    if (closeBtn_) closeBtn_->Render();
    watchBtn_->Render();
    feedBtn_->Render(); refineBtn_->Render(); stallBtn_->Render();
    summonBtn_->Render(); renameBtn_->Render(); mountBtn_->Render(); artifactBtn_->Render();
}

bool PetWindow::HandleEvent(const SDL_Event& e)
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

    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT)
    {
        if (nameBox_)
            nameBox_->SetFocused(mx >= windowX + 156 && mx < windowX + 244 &&
                                 my >= windowY + 44 && my < windowY + 59);
    }
    if (nameBox_) consumed |= nameBox_->HandleEvent(e);

    consumed |= closeBtn_->HandleEventAt(e, mx, my);
    consumed |= watchBtn_->HandleEventAt(e, mx, my);
    consumed |= feedBtn_->HandleEventAt(e, mx, my);
    consumed |= refineBtn_->HandleEventAt(e, mx, my);
    consumed |= stallBtn_->HandleEventAt(e, mx, my);
    consumed |= summonBtn_->HandleEventAt(e, mx, my);
    consumed |= renameBtn_->HandleEventAt(e, mx, my);
    consumed |= mountBtn_->HandleEventAt(e, mx, my);
    consumed |= artifactBtn_->HandleEventAt(e, mx, my);

    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT &&
        IsInWindow(mx, my))
    {
        if (!consumed) KeepPendingDrag();      // 空白处：这一下照样能拖窗
        consumed = true;                       // 窗口内空白左键吃掉
    }

    return consumed;
}
