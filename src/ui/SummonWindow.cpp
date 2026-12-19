#include "ui/SummonWindow.h"
#include "InputScale.h"

#include "ui/UiDraw.h"
#include "ui/TextRender.h"
#include "ui/NoticeWindow.h"
#include "core/MountControl.hpp"   // 坐骑管制加成（lua 召唤:刷新属性 末尾）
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

TextStyle ValueStyle()
{
    TextStyle st;
    st.size = 16;
    st.bold = true;
    st.color = SDL_Color{ 240, 230, 190, 255 };
    st.shadow = true;
    return st;
}

TextStyle ListStyle(bool selected)
{
    TextStyle st;
    st.size = 16;
    st.bold = false;
    st.color = selected ? SDL_Color{ 255, 235, 170, 255 }
                        : SDL_Color{ 245, 245, 245, 255 };
    st.shadow = true;
    return st;
}

const int kListX = 24;
const int kListY = 50;
const int kListW = 145;
const int kListH = 140;
const int kRowH = 20;

} // namespace

SummonWindow::SummonWindow() = default;

SummonWindow::~SummonWindow()
{
    if (panelImg_) { panelImg_->Release(); panelImg_ = nullptr; }
    closeBtn_.reset();
    activeBtn_.reset();
    watchBtn_.reset();
    renameBtn_.reset();
    releaseBtn_.reset();
    tameBtn_.reset();
    confirmBtn_.reset();
    recommendBtn_.reset();
    resetBtn_.reset();
    skillBtn_.reset();
    resistBtn_.reset();
    itemBtn_.reset();
    refineBtn_.reset();
    for (int i = 0; i < 4; ++i) { plus_[i].reset(); minus_[i].reset(); }
    nameBox_.reset();
    panelWas_.Destroy();
    plusWas_.Destroy();
    minusWas_.Destroy();
    neidanWas_.Destroy();
}

bool SummonWindow::Init(SDL_Renderer* r, int screenW, int screenH)
{
    r_ = r;
    screenW_ = screenW;
    screenH_ = screenH;
    if ((screenW_ <= 0 || screenH_ <= 0) && r)
        SDL_GetRendererOutputSize(r, &screenW_, &screenH_);

    if (!inited_)
    {
        std::vector<uint8_t> buf;
        // lua 界面\窗口\召唤\属性.lua:12：置精灵(__res:getspr('gires2/0x4924E353.tga'))
        //   旧实现在这里读了 0x4924E352.tcp（344x452 的老背景），标签行距与 lua 坐标对不上，
        //   造成「等级/忠诚/HP…」的标签与数值整体错行。这里改回 lua 的 tga。
        panelImg_ = Image::CreateFromFile(ResDataPathGbk("gires2/0x4924E353.tga").c_str());
        if (panelImg_)
        {
            panelImgW_ = panelImg_->GetWidth();
            panelImgH_ = panelImg_->GetHeight();
            Log("[SUMMONWIN] 背景 gires2/0x4924E353.tga %dx%d\n", panelImgW_, panelImgH_);
        }
        if (!panelImg_)
        {
            if (ReadLooseRes("gires2/0x4924E352.tcp", buf))
                panelWas_.LoadFromMemory(r, buf.data(), buf.size());
            if (!panelWas_.GetFrame(0))
                Log("[SUMMONWIN] 背景 gires2/0x4924E353.tga / 0x4924E352.tcp 均缺失，使用纯色兜底\n");
        }

        auto makeTextButton = [&](const char* on, const char* off, int w, int h) {
            std::unique_ptr<MultiSelectButton> b(new MultiSelectButton());
            b->Init(r, MultiSelectButton::Style::TextButton,
                    "gires4/经典红木/元件按钮/按钮.tcp", on, off, w, h);
            return b;
        };
        auto makeButton = [&](const char* text, int w, int h) {
            std::unique_ptr<MultiSelectButton> b(new MultiSelectButton());
            b->Init(r, MultiSelectButton::Style::Button,
                    "gires4/经典红木/元件按钮/按钮.tcp", text, "", w, h);
            return b;
        };
        // lua 界面\自定义.lua:454 创建红木小按钮：
        //   小按钮.tcp 三帧，拉伸到 w×17，F13 常规字、颜色(187,165,75)。
        auto makeSmallButton = [&](const char* text, int w) {
            std::unique_ptr<MultiSelectButton> b(new MultiSelectButton());
            b->Init(r, MultiSelectButton::Style::SmallButton,
                    "gires4/经典红木/元件按钮/小按钮.tcp", text, "", w, 17);
            return b;
        };

        closeBtn_.reset(new MultiSelectButton());
        closeBtn_->Init(r, MultiSelectButton::Style::Button,
                        "gires4/经典红木/窗口底图/关闭按钮.tcp", "", "", 23, 23);
        closeBtn_->OnClick = [this]() { Close(); };

        activeBtn_ = makeTextButton("参战", "待机", 60, 24);
        activeBtn_->OnToggle = [this](bool on)
        {
            if (const SummonStore::Summon* s = Current())
                if (OnSetActive) OnSetActive(s->nid, on);
        };
        watchBtn_ = makeTextButton("观看", "隐藏", 60, 24);
        watchBtn_->OnToggle = [this](bool on)
        {
            if (const SummonStore::Summon* s = Current())
                if (OnSetWatch) OnSetWatch(s->nid, on);
        };

        renameBtn_ = makeButton("改", 20, 20);
        renameBtn_->OnClick = [this]()
        {
            const SummonStore::Summon* s = Current();
            if (!s || !nameBox_) return;
            const std::string n = nameBox_->GetText();
            if (n == s->name)
            {
                ShowToast("#Y我现在就叫这个名字呀");
                return;
            }
            if (n.empty())
            {
                ShowToast("#Y名称不能为空");
                return;
            }
            if (OnRename) OnRename(s->nid, n);
        };
        releaseBtn_ = makeButton("放生", 34, 20);
        releaseBtn_->OnClick = [this]()
        {
            if (const SummonStore::Summon* s = Current())
                if (OnRelease) OnRelease(s->nid);
        };
        tameBtn_ = makeButton("驯养", 34, 20);
        tameBtn_->OnClick = [this]()
        {
            if (const SummonStore::Summon* s = Current())
                if (OnTame) OnTame(s->nid);
        };

        confirmBtn_ = makeSmallButton("确认加点", 60);
        confirmBtn_->OnClick = [this]() { ConfirmPoints(); };
        recommendBtn_ = makeSmallButton("推荐加点", 60);
        recommendBtn_->OnClick = [this]() { ShowToast("#Y推荐加点尚未开放"); };
        resetBtn_ = makeButton("洗点", 52, 24);
        resetBtn_->OnClick = [this]()
        {
            if (const SummonStore::Summon* s = Current())
                if (OnResetPoints) OnResetPoints(s->nid);
        };

        skillBtn_ = makeButton("技能", 60, 24);
        skillBtn_->OnClick = [this]()
        {
            if (const SummonStore::Summon* s = Current())
                if (OnOpenSkill) OnOpenSkill(s->nid);
        };
        resistBtn_ = makeButton("抗性", 60, 24);
        resistBtn_->OnClick = [this]()
        {
            if (const SummonStore::Summon* s = Current())
                if (OnOpenResist) OnOpenResist(s->nid);
        };
        itemBtn_ = makeButton("物品", 60, 24);
        itemBtn_->OnClick = [this]() { if (OnOpenItem) OnOpenItem(); };
        refineBtn_ = makeButton("炼妖", 60, 24);
        refineBtn_->OnClick = [this]() { if (OnOpenRefine) OnOpenRefine(); };

        // lua 界面\自定义.lua:1343 创建加按钮 / 创建减按钮：
        //   加 = gires4/经典红木/元件按钮/微调右.tcp
        //   减 = gires4/经典红木/元件按钮/微调左.tcp
        // WasButton::Init 走裸文件路径，这里统一用 ReadLooseRes 后 InitFromSprite，
        // 避免工作目录不是 data 时按钮全部读不到。
        std::vector<uint8_t> plusBuf, minusBuf;
        if (ReadLooseRes("gires4/经典红木/元件按钮/微调右.tcp", plusBuf))
            plusWas_.LoadFromMemory(r, plusBuf.data(), plusBuf.size());
        if (ReadLooseRes("gires4/经典红木/元件按钮/微调左.tcp", minusBuf))
            minusWas_.LoadFromMemory(r, minusBuf.data(), minusBuf.size());
        if (!plusWas_.GetFrame(0))  Log("[SUMMONWIN] 微调右.tcp 读取失败\n");
        if (!minusWas_.GetFrame(0)) Log("[SUMMONWIN] 微调左.tcp 读取失败\n");

        // lua 属性.lua:167 内丹列表 每行/每格的按钮：gires4/经典红木/元件按钮/内丹按钮.tcp（3 帧 15x15）
        std::vector<uint8_t> ndBuf;
        if (ReadLooseRes("gires4/经典红木/元件按钮/内丹按钮.tcp", ndBuf))
            neidanWas_.LoadFromMemory(r, ndBuf.data(), ndBuf.size());
        if (!neidanWas_.GetFrame(0)) Log("[SUMMONWIN] 内丹按钮.tcp 读取失败\n");

        for (int i = 0; i < 4; ++i)
        {
            plus_[i].reset(new WasButton());
            if (!plus_[i]->InitFromSprite(r, &plusWas_))
                Log("[SUMMONWIN] 微调右 初始化失败 i=%d\n", i + 1);
            plus_[i]->OnPress = [this, i]() {
                holdStart_[i] = SDL_GetTicks();
                holdLast_[i] = holdStart_[i];
                holdRepeat_[i] = false;
            };
            plus_[i]->OnHold = [this, i]() {
                const uint32_t now = SDL_GetTicks();
                if (holdStart_[i] && now - holdStart_[i] >= 500 &&
                    now - holdLast_[i] >= 100)
                {
                    holdLast_[i] = now;
                    holdRepeat_[i] = true;
                    AddPending(i);
                }
            };
            plus_[i]->OnClick = [this, i]() {
                if (!holdRepeat_[i]) AddPending(i);
                holdRepeat_[i] = false;
            };

            minus_[i].reset(new WasButton());
            if (!minus_[i]->InitFromSprite(r, &minusWas_))
                Log("[SUMMONWIN] 微调左 初始化失败 i=%d\n", i + 1);
            minus_[i]->OnPress = [this, i]() {
                holdStart_[i] = SDL_GetTicks();
                holdLast_[i] = holdStart_[i];
                holdRepeat_[i] = false;
            };
            minus_[i]->OnHold = [this, i]() {
                const uint32_t now = SDL_GetTicks();
                if (holdStart_[i] && now - holdStart_[i] >= 500 &&
                    now - holdLast_[i] >= 100)
                {
                    holdLast_[i] = now;
                    holdRepeat_[i] = true;
                    SubPending(i);
                }
            };
            minus_[i]->OnClick = [this, i]() {
                if (!holdRepeat_[i]) SubPending(i);
                holdRepeat_[i] = false;
            };
            plus_[i]->OnRelease = [this, i]() { holdStart_[i] = 0; };
            minus_[i]->OnRelease = [this, i]() { holdStart_[i] = 0; };
        }

        TTF_Font* f = TextRender::Get().Font(16, true);
        nameBox_.reset(new TextBox(f, SDL_Color{ 255, 255, 255, 255 }, 100, 18));
        nameBox_->SetMaxLength(14);
        nameBox_->SetFocused(false);

        inited_ = true;
    }

    windowX = 10;
    windowY = (screenH_ > 0) ? (screenH_ - 515) / 2 : 0;
    if (windowY < 0) windowY = 0;
    Layout();
    return true;
}

void SummonWindow::Toggle(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    if (IsOpen())
    {
        Close();
        return;
    }
    windowY = (screenH_ - 515) / 2;
    if (windowY < 0) windowY = 0;
    Layout();
    Open();
    Log("[SUMMONWIN] 打开 召唤兽=%d 只 选中=%d\n",
        (int)list_.size(), selected_);
}

void SummonWindow::CenterOn(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    windowX = 10;
    windowY = (screenH_ - 515) / 2;
    if (windowY < 0) windowY = 0;
    Layout();
}

void SummonWindow::Layout()
{
    if (!inited_) return;

    if (closeBtn_)
        closeBtn_->SetBounds(windowX + kPanelW - 26, windowY + 1, 23, 23);
    if (activeBtn_) activeBtn_->SetBounds(windowX + 284, windowY + 254, 60, 24);
    if (watchBtn_) watchBtn_->SetBounds(windowX + 219, windowY + 254, 60, 24);
    if (renameBtn_) renameBtn_->SetBounds(windowX + 168, windowY + 209, 20, 20);
    if (releaseBtn_) releaseBtn_->SetBounds(windowX + 154, windowY + 233, 34, 20);
    if (tameBtn_) tameBtn_->SetBounds(windowX + 154, windowY + 259, 34, 20);

    if (recommendBtn_) recommendBtn_->SetBounds(windowX + 225, windowY + 410, 60, 17);
    if (confirmBtn_) confirmBtn_->SetBounds(windowX + 290, windowY + 410, 60, 17);
    if (resetBtn_) resetBtn_->SetBounds(windowX + 225, windowY + 440, 52, 24);

    if (skillBtn_) skillBtn_->SetBounds(windowX + 272, windowY + 461, 60, 24);
    if (resistBtn_) resistBtn_->SetBounds(windowX + 193, windowY + 461, 60, 24);
    if (itemBtn_) itemBtn_->SetBounds(windowX + 36, windowY + 461, 60, 24);
    if (refineBtn_) refineBtn_->SetBounds(windowX + 115, windowY + 461, 60, 24);

    const int ys[4] = { 311, 336, 361, 386 };
    for (int i = 0; i < 4; ++i)
    {
        // lua 创建加/减按钮 不传宽高：直接取 微调右/左.tcp 的精灵尺寸（9x9）
        if (plus_[i]) plus_[i]->SetBounds(windowX + 340, windowY + ys[i], 9, 9);
        if (minus_[i]) minus_[i]->SetBounds(windowX + 329, windowY + ys[i], 9, 9);
    }

    if (nameBox_) nameBox_->SetPosition(windowX + 58, windowY + 210);
}

bool SummonWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kPanelW &&
           my >= windowY && my < windowY + kPanelH;
}

bool SummonWindow::IsDragArea(int mx, int my) const
{
    // 全窗空白可拖（lua 窗口口径）；关闭按钮/召唤列表/按钮自己认领按下
    return IsInWindow(mx, my);
}

void SummonWindow::OnMove()
{
    Layout();
}

const SummonStore::Summon* SummonWindow::Current() const
{
    if (selected_ < 0 || selected_ >= (int)list_.size()) return nullptr;
    return &list_[selected_];
}

SummonStore::Summon* SummonWindow::Current()
{
    if (selected_ < 0 || selected_ >= (int)list_.size()) return nullptr;
    return &list_[selected_];
}

void SummonWindow::SelectNid(const std::string& nid)
{
    for (int i = 0; i < (int)list_.size(); ++i)
    {
        if (list_[i].nid == nid)
        {
            selected_ = i;
            LoadSelection();
            return;
        }
    }
}

void SummonWindow::SetSummons(const std::vector<SummonStore::Summon>& list)
{
    const std::string keep = (selected_ >= 0 && selected_ < (int)list_.size())
        ? list_[selected_].nid : std::string();
    list_ = list;
    scroll_ = 0;
    selected_ = -1;

    if (!keep.empty())
    {
        for (int i = 0; i < (int)list_.size(); ++i)
            if (list_[i].nid == keep) { selected_ = i; break; }
    }
    if (selected_ < 0)
    {
        for (int i = 0; i < (int)list_.size(); ++i)
            if (list_[i].active) { selected_ = i; break; }
    }
    if (selected_ < 0 && !list_.empty()) selected_ = 0;

    if (selected_ >= 0)
    {
        const int maxScroll = std::max(0, (int)list_.size() - (kListH / kRowH));
        if (selected_ > maxScroll) scroll_ = std::min(selected_, maxScroll);
        LoadSelection();
    }
    else
    {
        pendingPotential_ = 0;
        if (nameBox_) nameBox_->SetText("");
        UpdateButtons();
    }
    Log("[SUMMONWIN] 刷新列表 只数=%d 选中=%d\n", (int)list_.size(), selected_);
}

void SummonWindow::LoadSelection()
{
    for (int i = 0; i < 4; ++i) pending_[i] = 0;
    if (const SummonStore::Summon* s = Current())
    {
        pendingPotential_ = s->potential;
        if (nameBox_)
        {
            nameBox_->SetText(s->name);
            nameBox_->SetFocused(false);
        }
        EnsureAnim();
        ApplyPendingStats();
    }
    else
    {
        pendingPotential_ = 0;
        preview_ = SummonStore::Stats{};
        if (nameBox_) nameBox_->SetText("");
    }

    if (activeBtn_ && Current())
        activeBtn_->SetSelected(Current()->active, false);
    if (watchBtn_ && Current())
        watchBtn_->SetSelected(Current()->watching, false);
    UpdateButtons();
}

void SummonWindow::EnsureAnim()
{
    const int shape = Current() ? Current()->shape : 0;
    const uint32_t dye = Current() ? (uint32_t)Current()->dyeColor : 0;
    if (animLoaded_ && animShape_ == shape && animDye_ == dye) return;
    anim_.anims[(int)HeroAnim::Action::Stand].Destroy();
    anim_.anims[(int)HeroAnim::Action::Attack].Destroy();
    animLoaded_ = false;
    animShape_ = shape;
    animDye_ = dye;
    if (shape <= 0 || !r_) return;
    animLoaded_ = anim_.LoadFromMemory(r_, shape, false, dye);
    if (animLoaded_)
        anim_.Play(HeroAnim::Action::Stand);
    else
        Log("[SUMMONWIN] 外形 %d 站立动画缺失\n", shape);
}

void SummonWindow::ApplyPendingStats()
{
    const SummonStore::Summon* s = Current();
    if (!s)
    {
        preview_ = SummonStore::Stats{};
        return;
    }

    SummonStore::Summon t = *s;
    t.gugen = s->gugen + pending_[0];
    t.ling  = s->ling  + pending_[1];
    t.li    = s->li    + pending_[2];
    t.min   = s->min   + pending_[3];
    t.potential = pendingPotential_;
    if (!SummonStore::ComputeStats(t, &preview_))
    {
        preview_.maxHp = s->maxHp;
        preview_.maxMp = s->maxMp;
    }
    // 坐骑管制：lua 召唤:刷新属性 末尾叠坐骑技能，窗口显示也应带加成（只影响显示，不写存档）
    if (roleId_ > 0)
    {
        MountControl::Bonus mb;
        if (MountControl::BonusFor(roleId_, 0, s->nid, &mb))
        {
            double hp = preview_.maxHp, mp = preview_.maxMp;
            double atk = preview_.atk, spd = preview_.speed;
            MountControl::ApplyToStats(mb, &hp, &mp, &atk, &spd);
            preview_.maxHp = (int)hp; preview_.maxMp = (int)mp;
            preview_.atk = (int)atk;  preview_.speed = (int)spd;
        }
    }
}

void SummonWindow::UpdateButtons()
{
    const bool has = Current() != nullptr;
    if (confirmBtn_)
        confirmBtn_->SetEnabled(has && (pending_[0] + pending_[1] + pending_[2] + pending_[3]) > 0);
    if (resetBtn_) resetBtn_->SetEnabled(has);
    if (recommendBtn_) recommendBtn_->SetEnabled(has);
    for (int i = 0; i < 4; ++i)
    {
        if (plus_[i]) plus_[i]->SetEnabled(has && pendingPotential_ > 0);
        if (minus_[i]) minus_[i]->SetEnabled(has && pending_[i] > 0);
    }
    if (activeBtn_) activeBtn_->SetEnabled(has);
    if (watchBtn_) watchBtn_->SetEnabled(has);
    if (renameBtn_) renameBtn_->SetEnabled(has);
    if (releaseBtn_) releaseBtn_->SetEnabled(has);
    if (tameBtn_) tameBtn_->SetEnabled(has);
    if (skillBtn_) skillBtn_->SetEnabled(has);
    if (resistBtn_) resistBtn_->SetEnabled(has);
}

void SummonWindow::AddPending(int i)
{
    if (i < 0 || i >= 4 || !Current() || pendingPotential_ <= 0) return;
    ++pending_[i];
    --pendingPotential_;
    ApplyPendingStats();
    UpdateButtons();
}

void SummonWindow::SubPending(int i)
{
    if (i < 0 || i >= 4 || !Current() || pending_[i] <= 0) return;
    --pending_[i];
    ++pendingPotential_;
    ApplyPendingStats();
    UpdateButtons();
}

void SummonWindow::ConfirmPoints()
{
    const SummonStore::Summon* s = Current();
    if (!s) return;
    const int total = pending_[0] + pending_[1] + pending_[2] + pending_[3];
    if (total <= 0) return;
    if (OnAddPoints)
        OnAddPoints(s->nid, pending_[0], pending_[1], pending_[2], pending_[3]);
}

bool SummonWindow::ListHit(int mx, int my, int* index) const
{
    if (mx < windowX + kListX || mx >= windowX + kListX + kListW) return false;
    if (my < windowY + kListY || my >= windowY + kListY + kListH) return false;
    const int row = (my - (windowY + kListY)) / kRowH;
    const int idx = scroll_ + row;
    if (idx < 0 || idx >= (int)list_.size()) return false;
    if (index) *index = idx;
    return true;
}

void SummonWindow::ShowToast(const std::string& text, int ms)
{
    // lua 口径：窗口层:提示窗口(str) → 屏幕中央公共提示弹窗（+ sound/addon/sysmsg.wav）
    (void)ms;
    toast_.clear();
    toastUntil_ = 0;
    if (text.empty()) return;
    NoticeWindow::Get().Add(text);
}

void SummonWindow::Update()
{
    if (animLoaded_) anim_.Update();
    // lua 属性.lua:361-364 每帧更新加减按钮：按住后连点
    for (int i = 0; i < 4; ++i)
    {
        if (plus_[i]) plus_[i]->Update();
        if (minus_[i]) minus_[i]->Update();
    }
}

void SummonWindow::DrawList()
{
    // lua 列表只有文字；这里垫一层半透明底，保证在模型/背景上可读
    UiDraw::Fill(r_, windowX + kListX, windowY + kListY, kListW, kListH,
                 20, 16, 12, 150);

    const int visible = kListH / kRowH;
    int first = scroll_;
    int last = std::min((int)list_.size(), first + visible);
    for (int i = first; i < last; ++i)
    {
        const int y = windowY + kListY + (i - first) * kRowH;
        const bool sel = (i == selected_);
        if (sel)
            UiDraw::Fill(r_, windowX + kListX, y,
                         kListW, kRowH, 0, 0, 190, 90);

        std::string text = list_[i].name;
        if (list_[i].watching) text = "(*)" + text;
        TextStyle st = ListStyle(sel);
        if (list_[i].active) st.color = SDL_Color{ 187, 165, 75, 255 };
        SDL_Rect box{ windowX + kListX + 4, y, kListW - 8, kRowH };
        TextRender::Get().DrawIn(text, box, st);
    }

    if ((int)list_.size() > visible)
    {
        const int trackX = windowX + kListX + kListW - 5;
        UiDraw::Fill(r_, trackX, windowY + kListY, 3, kListH, 80, 60, 40, 180);
        const int thumbH = std::max(12, kListH * visible / (int)list_.size());
        const int maxScroll = std::max(1, (int)list_.size() - visible);
        const int thumbY = windowY + kListY +
            (kListH - thumbH) * scroll_ / maxScroll;
        UiDraw::Fill(r_, trackX, thumbY, 3, thumbH, 210, 175, 100, 230);
    }
}

void SummonWindow::DrawFields()
{
    const SummonStore::Summon* s = Current();
    if (!s) return;

    TextStyle st = ValueStyle();
    auto field = [&](const std::string& text, int x, int y, int w, int h)
    {
        SDL_Rect box{ windowX + x, windowY + y, w, h };
        TextRender::Get().DrawIn(text, box, st);
    };

    char buf[128];
    std::snprintf(buf, sizeof(buf), "%d转%d", s->reincarn, s->level);
    field(buf, 60, 235, 100, 18);

    std::snprintf(buf, sizeof(buf), "%d", s->loyalty);
    field(buf, 60, 260, 100, 18);

    std::snprintf(buf, sizeof(buf), "%lld", (long long)s->intimacy);
    field(buf, 60, 286, 125, 20);

    const int curHp = (s->hp >= 0) ? std::min(s->hp, preview_.maxHp) : preview_.maxHp;
    std::snprintf(buf, sizeof(buf), "%d/%d", curHp, preview_.maxHp);
    field(buf, 58, 311, 138, 18);

    const int curMp = (s->mp >= 0) ? std::min(s->mp, preview_.maxMp) : preview_.maxMp;
    std::snprintf(buf, sizeof(buf), "%d/%d", curMp, preview_.maxMp);
    field(buf, 58, 336, 138, 18);

    std::snprintf(buf, sizeof(buf), "%d", preview_.atk);
    field(buf, 58, 361, 138, 18);

    std::snprintf(buf, sizeof(buf), "%d", preview_.speed);
    field(buf, 58, 386, 138, 18);

    std::snprintf(buf, sizeof(buf), "%lld", (long long)s->exp);
    field(buf, 58, 411, 138, 18);

    const int added[4] = { s->gugen + pending_[0], s->ling + pending_[1],
                           s->li + pending_[2], s->min + pending_[3] };
    const int ys[4] = { 311, 336, 361, 386 };
    const char* names[4] = { "根骨", "灵性", "力量", "敏捷" };
    (void)names;
    for (int i = 0; i < 4; ++i)
    {
        std::snprintf(buf, sizeof(buf), "%s%d", pending_[i] > 0 ? "#G" : "", added[i]);
        field(buf, 252, ys[i], 65, 18);
    }

    std::snprintf(buf, sizeof(buf), "%d", pendingPotential_);
    field(buf, 302, 286, 30, 18);
}

void SummonWindow::DrawNeidan()
{
    // lua 属性.lua:153 内丹列表 = 创建列表('内丹列表', 194, 80, 14, 60)
    //   每行 20 高，行内按钮 = 内丹按钮.tcp（15x15），点击 → 窗口层:打开内丹栏(携带者, i)
    const SummonStore::Summon* s = Current();
    if (!s || s->neidan.empty()) return;

    const WasFrame* f = neidanWas_.GetFrame(0);
    const int visible = 3;                    // 60 / 20
    for (int i = 0; i < (int)s->neidan.size() && i < visible; ++i)
    {
        const int x = windowX + 194;
        const int y = windowY + 80 + i * 20;
        if (f && f->tex)
        {
            SDL_Rect dst{ x, y, f->width, f->height };
            UiDraw::Blit(r_, f->tex, nullptr, &dst);
        }
        else
        {
            UiDraw::Fill(r_, x, y, 15, 15, 160, 60, 60, 220);
        }
    }

    // 悬停提示（lua r:创建按钮 → 置提示('#Y'..名称)）
    if (hoverNeidan_ >= 0 && hoverNeidan_ < (int)s->neidan.size())
    {
        const std::string& nm = s->neidan[hoverNeidan_].name;
        const int tw = TextRender::Get().Width(nm, 14, false);
        const int x = windowX + 194 - tw - 6;
        int y = windowY + 80 + hoverNeidan_ * 20;
        if (x < windowX + 4) y = windowY + 80 + hoverNeidan_ * 20 + 18;
        UiDraw::Fill(r_, x - 3, y - 2, tw + 6, 18, 0, 0, 0, 220);
        TextStyle ts;
        ts.size = 14;
        ts.color = SDL_Color{ 255, 255, 115, 255 };
        TextRender::Get().Draw(nm, x, y, ts);
    }
}

bool SummonWindow::NeidanHit(int mx, int my, int* index) const
{
    const SummonStore::Summon* s = Current();
    if (!s) return false;
    for (int i = 0; i < (int)s->neidan.size() && i < 3; ++i)
    {
        const int x = windowX + 194;
        const int y = windowY + 80 + i * 20;
        if (mx >= x && mx < x + 15 && my >= y && my < y + 20)
        {
            if (index) *index = i;
            return true;
        }
    }
    return false;
}

void SummonWindow::Render()
{
    if (!IsOpen() || !r_) return;

    const WasFrame* f = panelWas_.GetFrame(0);
    SDL_Texture* imgTex = (panelImg_ && r_) ? panelImg_->AcquireTexture(r_) : nullptr;
    if (imgTex)
    {
        SDL_Rect dst{ windowX, windowY, panelImgW_, panelImgH_ };
        UiDraw::Blit(r_, imgTex, nullptr, &dst);
    }
    else if (f && f->tex)
    {
        const SDL_Rect dst{ windowX, windowY, f->width, f->height };
        UiDraw::Blit(r_, f->tex, nullptr, &dst);
    }
    else
    {
        UiDraw::Fill(r_, windowX, windowY, kPanelW, kPanelH, 40, 30, 22, 240);
        UiDraw::Frame(r_, windowX, windowY, kPanelW, kPanelH, 200, 170, 120);
    }

    DrawList();

    if (animLoaded_)
        anim_.Render(r_, windowX + 280, windowY + 220);

    DrawFields();
    DrawNeidan();

    if (nameBox_)
        nameBox_->Draw(r_, windowX + 58, windowY + 210);

    if (closeBtn_) closeBtn_->Render();
    if (activeBtn_) activeBtn_->Render();
    if (watchBtn_) watchBtn_->Render();
    if (renameBtn_) renameBtn_->Render();
    if (releaseBtn_) releaseBtn_->Render();
    if (tameBtn_) tameBtn_->Render();
    if (recommendBtn_) recommendBtn_->Render();
    if (confirmBtn_) confirmBtn_->Render();
    if (resetBtn_) resetBtn_->Render();
    if (skillBtn_) skillBtn_->Render();
    if (resistBtn_) resistBtn_->Render();
    if (itemBtn_) itemBtn_->Render();
    if (refineBtn_) refineBtn_->Render();
    for (int i = 0; i < 4; ++i) { if (plus_[i]) plus_[i]->Render(); if (minus_[i]) minus_[i]->Render(); }
}

bool SummonWindow::HandleEvent(const SDL_Event& e)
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
    else if (e.type == SDL_MOUSEWHEEL)
    {
        inputs::Mouse(&mx, &my);
    }

    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT)
    {
        if (nameBox_)
            nameBox_->SetFocused(mx >= windowX + 58 && mx < windowX + 158 &&
                                 my >= windowY + 210 && my < windowY + 228);
    }
    if (nameBox_) consumed |= nameBox_->HandleEvent(e);

    if (e.type == SDL_MOUSEWHEEL)
    {
        if (mx >= windowX + kListX && mx < windowX + kListX + kListW &&
            my >= windowY + kListY && my < windowY + kListY + kListH)
        {
            const int visible = kListH / kRowH;
            const int maxScroll = std::max(0, (int)list_.size() - visible);
            scroll_ += (e.wheel.y < 0 ? 1 : -1);
            if (scroll_ < 0) scroll_ = 0;
            if (scroll_ > maxScroll) scroll_ = maxScroll;
            consumed = true;
        }
    }

    if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT)
    {
        int idx = -1;
        if (ListHit(mx, my, &idx))
        {
            // lua 召唤列表:左键弹起：Shift = 界面层:输入对象(t)，否则才选中这只召唤兽
            if ((SDL_GetModState() & KMOD_SHIFT) != 0 && idx >= 0 && idx < (int)list_.size())
            {
                const SummonStore::Summon& s = list_[idx];
                const std::string nm = !s.name.empty() ? s.name : s.originName;
                Log("[SUMMONWIN] Shift+左键 召唤 %s nid=%s → 插入聊天输入框\n",
                    nm.c_str(), s.nid.c_str());
                if (OnRequestSummonToChat) OnRequestSummonToChat(s.nid, nm);
            }
            else
            {
                selected_ = idx;
                LoadSelection();
            }
            consumed = true;
        }
        else if (NeidanHit(mx, my, &idx))
        {
            // lua 内丹按钮:左键弹起 → 窗口层:打开内丹栏(r.携带者, i)（i 是 1 基）
            if (const SummonStore::Summon* s = Current())
                if (OnOpenNeidan) OnOpenNeidan(s->nid, idx + 1);
            consumed = true;
        }
    }

    if (e.type == SDL_MOUSEMOTION)
    {
        int idx = -1;
        hoverNeidan_ = NeidanHit(mx, my, &idx) ? idx : -1;
    }

    consumed |= closeBtn_->HandleEventAt(e, mx, my);
    consumed |= activeBtn_->HandleEventAt(e, mx, my);
    consumed |= watchBtn_->HandleEventAt(e, mx, my);
    consumed |= renameBtn_->HandleEventAt(e, mx, my);
    consumed |= releaseBtn_->HandleEventAt(e, mx, my);
    consumed |= tameBtn_->HandleEventAt(e, mx, my);
    consumed |= recommendBtn_->HandleEventAt(e, mx, my);
    consumed |= confirmBtn_->HandleEventAt(e, mx, my);
    consumed |= resetBtn_->HandleEventAt(e, mx, my);
    consumed |= skillBtn_->HandleEventAt(e, mx, my);
    consumed |= resistBtn_->HandleEventAt(e, mx, my);
    consumed |= itemBtn_->HandleEventAt(e, mx, my);
    consumed |= refineBtn_->HandleEventAt(e, mx, my);
    for (int i = 0; i < 4; ++i)
    {
        if (plus_[i]) consumed |= plus_[i]->HandleEventAt(e, mx, my);
        if (minus_[i]) consumed |= minus_[i]->HandleEventAt(e, mx, my);
    }

    if (e.type == SDL_MOUSEMOTION || e.type == SDL_MOUSEBUTTONUP)
        Layout();
    return consumed;
}
