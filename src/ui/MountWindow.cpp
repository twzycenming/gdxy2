#include "ui/MountWindow.h"
#include "InputScale.h"

#include "core/MountStore.hpp"
#include "ui/TextRender.h"
#include "ui/UiDraw.h"
#include "ui/NoticeWindow.h"
#include "utils.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>

namespace
{
const int kListX = 24, kListY = 266, kListW = 131, kListH = 126;
const int kSumX = 179, kSumY = 267, kSumW = 118, kSumH = 125;
const int kRowH = 20;

bool ReadLooseRes(const char* rel, std::vector<uint8_t>& out)
{
    std::string p = ResDataPathGbk(rel);
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return !out.empty();
}

TextStyle LabelStyle()
{
    TextStyle st;
    st.size = 15;
    st.color = SDL_Color{ 240, 230, 190, 255 };
    st.shadow = true;
    return st;
}

TextStyle ListStyle(bool selected)
{
    TextStyle st;
    st.size = 16;
    st.color = selected ? SDL_Color{ 255, 232, 150, 255 }
                        : SDL_Color{ 240, 235, 220, 255 };
    st.shadow = true;
    return st;
}
} // namespace

MountWindow::MountWindow() = default;

MountWindow::~MountWindow()
{
    closeBtn_.reset();
    rideBtn_.reset();
    skillBtn_.reset();
    feedBtn_.reset();
    controlBtn_.reset();
    clearBtn_.reset();
    panelWas_.Destroy();
}

bool MountWindow::Init(SDL_Renderer* r, int screenW, int screenH)
{
    r_ = r;
    screenW_ = screenW;
    screenH_ = screenH;
    if ((screenW_ <= 0 || screenH_ <= 0) && r)
        SDL_GetRendererOutputSize(r, &screenW_, &screenH_);

    if (!inited_)
    {
        std::vector<uint8_t> buf;
        if (ReadLooseRes("gires2/0xEF745009.tcp", buf))
            panelWas_.LoadFromMemory(r, buf.data(), buf.size());
        if (!panelWas_.GetFrame(0))
            Log("[MOUNTWIN] 背景 gires2/0xEF745009.tcp 缺失，使用纯色兜底\n");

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

        closeBtn_.reset(new MultiSelectButton());
        closeBtn_->Init(r, MultiSelectButton::Style::Button,
                        "gires4/经典红木/窗口底图/关闭按钮.tcp", "", "", 23, 23);
        closeBtn_->OnClick = [this]() { Close(); };

        rideBtn_ = makeTextButton("乘骑", "休息", 50, 24);
        rideBtn_->OnToggle = [this](bool on)
        {
            if (const MountStore::Mount* m = CurrentMount())
            {
                if (OnRide) OnRide(m->nid, on);
            }
            else
                ShowToast("#Y请先选中一个坐骑");
        };
        skillBtn_ = makeButton("技能", 50, 24);
        skillBtn_->OnClick = [this]()
        {
            if (const MountStore::Mount* m = CurrentMount())
            {
                if (OnOpenSkill) OnOpenSkill(m->nid);
            }
            else
                ShowToast("#Y请先选中一个坐骑");
        };
        feedBtn_ = makeButton("喂养", 50, 24);
        feedBtn_->OnClick = [this]() {
            // lua 界面_坐骑.lua 的按钮循环里没有“喂养”分支，保持空处理
            ShowToast("#Y喂养功能暂未开放");
        };
        controlBtn_ = makeButton("管制", 50, 24);
        controlBtn_->OnClick = [this]()
        {
            const MountStore::Mount* m = CurrentMount();
            const SummonStore::Summon* s = CurrentSummon();
            if (m && s)
            {
                if (OnControl) OnControl(m->nid, s->nid);
            }
            else
                ShowToast("#Y请先选中需要操作的坐骑或者召唤兽");
        };
        clearBtn_ = makeButton("清除", 50, 24);
        clearBtn_->OnClick = [this]()
        {
            if (const MountStore::Mount* m = CurrentMount())
            {
                if (OnClearControl) OnClearControl(m->nid);
            }
            else
                ShowToast("#Y请先选中一个坐骑");
        };

        inited_ = true;
    }

    windowX = screenW_ - kPanelW;
    if (windowX < 0) windowX = 0;
    windowY = (screenH_ - kPanelH) / 2;
    if (windowY < 0) windowY = 0;
    Layout();
    return true;
}

void MountWindow::SetRole(long long roleId, int race, int originalShape)
{
    roleId_ = roleId;
    race_ = race;
    originalShape_ = originalShape > 0 ? originalShape : 19;
    animShape_ = 0;
}

void MountWindow::SetMounts(const std::vector<MountStore::Mount>& list)
{
    const std::string old = (CurrentMount() ? CurrentMount()->nid : std::string());
    mounts_ = list;
    std::sort(mounts_.begin(), mounts_.end(),
              [](const MountStore::Mount& a, const MountStore::Mount& b) {
                  if (a.seat != b.seat) return a.seat < b.seat;
                  return a.obtained < b.obtained;
              });
    selectedMount_ = -1;
    if (!old.empty())
        for (int i = 0; i < (int)mounts_.size(); ++i)
            if (mounts_[i].nid == old) { selectedMount_ = i; break; }
    const int visible = kListH / kRowH;
    if (selectedMount_ >= 0 && selectedMount_ >= listScroll_ + visible)
        listScroll_ = std::max(0, selectedMount_ - visible + 1);
    LoadSelection();
}

void MountWindow::SetSummons(const std::vector<SummonStore::Summon>& list)
{
    const std::string old = (CurrentSummon() ? CurrentSummon()->nid : std::string());
    summons_ = list;
    selectedSummon_ = -1;
    if (!old.empty())
        for (int i = 0; i < (int)summons_.size(); ++i)
            if (summons_[i].nid == old) { selectedSummon_ = i; break; }
    const int visible = kSumH / kRowH;
    if (selectedSummon_ >= 0 && selectedSummon_ >= summonScroll_ + visible)
        summonScroll_ = std::max(0, selectedSummon_ - visible + 1);
    UpdateButtons();
}

void MountWindow::SelectNid(const std::string& nid)
{
    for (int i = 0; i < (int)mounts_.size(); ++i)
        if (mounts_[i].nid == nid)
        {
            selectedMount_ = i;
            LoadSelection();
            return;
        }
}

void MountWindow::SelectSummonNid(const std::string& nid)
{
    for (int i = 0; i < (int)summons_.size(); ++i)
        if (summons_[i].nid == nid)
        {
            selectedSummon_ = i;
            return;
        }
}

void MountWindow::Toggle(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    if (IsOpen())
    {
        Close();
        return;
    }
    windowX = screenW_ - kPanelW;
    if (windowX < 0) windowX = 0;
    windowY = (screenH_ - kPanelH) / 2;
    if (windowY < 0) windowY = 0;
    Layout();
    Open();
    Log("[MOUNTWIN] 打开 坐骑=%d 只 召唤=%d 只 选中=%d/%d\n",
        (int)mounts_.size(), (int)summons_.size(), selectedMount_, selectedSummon_);
}

void MountWindow::CenterOn(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    windowX = screenW_ - kPanelW;
    if (windowX < 0) windowX = 0;
    windowY = (screenH_ - kPanelH) / 2;
    if (windowY < 0) windowY = 0;
    Layout();
}

void MountWindow::Layout()
{
    if (!inited_) return;
    if (closeBtn_) closeBtn_->SetBounds(windowX + kPanelW - 26, windowY + 1, 23, 23);
    if (rideBtn_) rideBtn_->SetBounds(windowX + 32, windowY + 403, 50, 24);
    if (skillBtn_) skillBtn_->SetBounds(windowX + 95, windowY + 403, 50, 24);
    if (feedBtn_) feedBtn_->SetBounds(windowX + 147, windowY + 403, 50, 24);
    if (controlBtn_) controlBtn_->SetBounds(windowX + 199, windowY + 403, 50, 24);
    if (clearBtn_) clearBtn_->SetBounds(windowX + 251, windowY + 403, 50, 24);
}

void MountWindow::LoadSelection()
{
    const MountStore::Mount* m = CurrentMount();
    if (!m)
    {
        rideBtn_->SetSelected(false, false);
        EnsureAnim();
        UpdateButtons();
        return;
    }
    rideBtn_->SetSelected(m->riding, false);
    EnsureAnim();
    UpdateButtons();
}

int MountWindow::MountShape() const
{
    const MountStore::Mount* m = CurrentMount();
    if (!m) return 0;
    return 5000 + originalShape_ * 10 + m->seat;
}

void MountWindow::EnsureAnim()
{
    if (!r_) return;
    const int want = MountShape();
    if (want == animShape_ && anim_.loaded) return;

    for (int i = 0; i < (int)HeroAnim::Action::Count; ++i)
        anim_.anims[i].Destroy();
    for (int i = 0; i < (int)HeroAnim::Action::Count; ++i)
        anim_.has[i] = 0;
    anim_.loaded = false;
    anim_.mRenderer = r_;
    anim_.mCharId = want;
    animShape_ = want;
    if (want <= 0) return;
    if (!anim_.LoadFromMemory(r_, want))
    {
        Log("[MOUNTWIN] 坐骑外形 %04d 资源缺失\n", want);
        return;
    }
    anim_.SetIgnoreTransform(true);
    anim_.Play(HeroAnim::Action::Guard);
}

void MountWindow::UpdateButtons()
{
    const bool hasMount = CurrentMount() != nullptr;
    const bool hasSummon = CurrentSummon() != nullptr;
    if (rideBtn_) rideBtn_->SetEnabled(hasMount);
    if (skillBtn_) skillBtn_->SetEnabled(hasMount);
    if (feedBtn_) feedBtn_->SetEnabled(hasMount);
    if (controlBtn_) controlBtn_->SetEnabled(hasMount && hasSummon);
    if (clearBtn_) clearBtn_->SetEnabled(hasMount);
}

void MountWindow::ShowToast(const std::string& text, int ms)
{
    // lua 口径：窗口层:提示窗口(str) → 屏幕中央公共提示弹窗（+ sound/addon/sysmsg.wav）
    (void)ms;
    toast_.clear();
    toastUntil_ = 0;
    if (text.empty()) return;
    NoticeWindow::Get().Add(text);
}

void MountWindow::OnMove()
{
    Layout();
}

bool MountWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kPanelW &&
           my >= windowY && my < windowY + kPanelH;
}

bool MountWindow::IsDragArea(int mx, int my) const
{
    // 全窗空白可拖（lua 窗口口径）；关闭按钮/列表/按钮自己认领按下
    return IsInWindow(mx, my);
}

const MountStore::Mount* MountWindow::CurrentMount() const
{
    if (selectedMount_ < 0 || selectedMount_ >= (int)mounts_.size()) return nullptr;
    return &mounts_[(size_t)selectedMount_];
}

const SummonStore::Summon* MountWindow::CurrentSummon() const
{
    if (selectedSummon_ < 0 || selectedSummon_ >= (int)summons_.size()) return nullptr;
    return &summons_[(size_t)selectedSummon_];
}

const MountStore::Mount* MountWindow::OwnerMount(const std::string& summonNid) const
{
    for (const auto& m : mounts_)
        for (const auto& nid : m.controlNids)
            if (nid == summonNid) return &m;
    return nullptr;
}

bool MountWindow::MountHit(int mx, int my, int* index) const
{
    if (!index) return false;
    if (mx < windowX + kListX || mx >= windowX + kListX + kListW ||
        my < windowY + kListY || my >= windowY + kListY + kListH)
        return false;
    const int row = (my - (windowY + kListY)) / kRowH;
    const int idx = listScroll_ + row;
    if (idx < 0 || idx >= (int)mounts_.size()) return false;
    *index = idx;
    return true;
}

bool MountWindow::SummonHit(int mx, int my, int* index) const
{
    if (!index) return false;
    if (mx < windowX + kSumX || mx >= windowX + kSumX + kSumW ||
        my < windowY + kSumY || my >= windowY + kSumY + kSumH)
        return false;
    const int row = (my - (windowY + kSumY)) / kRowH;
    const int idx = summonScroll_ + row;
    if (idx < 0 || idx >= (int)summons_.size()) return false;
    *index = idx;
    return true;
}

void MountWindow::DrawList()
{
    UiDraw::Fill(r_, windowX + kListX, windowY + kListY, kListW, kListH, 20, 16, 12, 130);
    const int visible = kListH / kRowH;
    const int first = listScroll_;
    const int last = std::min((int)mounts_.size(), first + visible);
    for (int i = first; i < last; ++i)
    {
        const int y = windowY + kListY + (i - first) * kRowH;
        if (i == selectedMount_)
            UiDraw::Fill(r_, windowX + kListX, y, kListW, kRowH, 0, 0, 190, 90);
        std::string text = mounts_[(size_t)i].name;
        // lua 界面_坐骑.lua：乘骑中的名称显示为「名称(*)」，不是单个 *
        if (mounts_[(size_t)i].riding) text += "(*)";
        SDL_Rect box{ windowX + kListX + 4, y, kListW - 8, kRowH };
        TextRender::Get().DrawIn(text, box, ListStyle(i == selectedMount_));
    }
    if ((int)mounts_.size() > visible)
    {
        const int trackX = windowX + kListX + kListW - 5;
        UiDraw::Fill(r_, trackX, windowY + kListY, 3, kListH, 80, 60, 40, 180);
        const int thumbH = std::max(12, kListH * visible / (int)mounts_.size());
        const int maxScroll = std::max(1, (int)mounts_.size() - visible);
        const int thumbY = windowY + kListY +
                           (kListH - thumbH) * listScroll_ / maxScroll;
        UiDraw::Fill(r_, trackX, thumbY, 3, thumbH, 190, 150, 90, 230);
    }
}

void MountWindow::DrawSummons()
{
    UiDraw::Fill(r_, windowX + kSumX, windowY + kSumY, kSumW, kSumH, 20, 16, 12, 130);
    const int visible = kSumH / kRowH;
    const int first = summonScroll_;
    const int last = std::min((int)summons_.size(), first + visible);
    for (int i = first; i < last; ++i)
    {
        const int y = windowY + kSumY + (i - first) * kRowH;
        if (i == selectedSummon_)
            UiDraw::Fill(r_, windowX + kSumX, y, kSumW, kRowH, 0, 0, 190, 90);

        const SummonStore::Summon& s = summons_[(size_t)i];
        const MountStore::Mount* owner = OwnerMount(s.nid);
        TextStyle st = ListStyle(i == selectedSummon_);
        if (owner) st.color = SDL_Color{ 0, 255, 0, 255 };
        SDL_Rect nameBox{ windowX + kSumX + 2, y, 70, kRowH };
        TextRender::Get().DrawIn(s.name, nameBox, st);
        SDL_Rect ownerBox{ windowX + kSumX + 70, y, 46, kRowH };
        TextRender::Get().DrawIn(owner ? owner->name : "", ownerBox, st);
    }
    if ((int)summons_.size() > visible)
    {
        const int trackX = windowX + kSumX + kSumW - 4;
        UiDraw::Fill(r_, trackX, windowY + kSumY, 3, kSumH, 80, 60, 40, 180);
        const int thumbH = std::max(12, kSumH * visible / (int)summons_.size());
        const int maxScroll = std::max(1, (int)summons_.size() - visible);
        const int thumbY = windowY + kSumY +
                           (kSumH - thumbH) * summonScroll_ / maxScroll;
        UiDraw::Fill(r_, trackX, thumbY, 3, thumbH, 190, 150, 90, 230);
    }
}

void MountWindow::DrawFields()
{
    const MountStore::Mount* m = CurrentMount();
    const TextStyle st = LabelStyle();
    auto draw = [&](int x, int y, const std::string& text) {
        SDL_Rect box{ windowX + x, windowY + y, 96, 15 };
        TextRender::Get().DrawIn(text, box, st);
    };
    if (!m) return;

    draw(221, 39, std::to_string(m->level));
    draw(221, 76, std::to_string(m->stamina) + "/" + std::to_string(m->maxStamina));
    draw(221, 112, std::to_string(m->ling));
    draw(221, 147, std::to_string(m->li));
    draw(221, 182, std::to_string(m->gugen));
    draw(221, 216, std::to_string(m->exp) + "/" + std::to_string(m->maxExp));
}

void MountWindow::DrawModel()
{
    if (anim_.loaded && animShape_ > 0)
    {
        anim_.Render(r_, windowX + 80, windowY + 200);
    }
}

void MountWindow::Render()
{
    if (!IsOpen()) return;
    if (const WasFrame* f = panelWas_.GetFrame(0))
    {
        SDL_Rect src{ 0, 0, f->width, f->height };
        SDL_Rect dst{ windowX, windowY, f->width, f->height };
        UiDraw::Blit(r_, f->tex, &src, &dst);
    }
    else
        UiDraw::Fill(r_, windowX, windowY, kPanelW, kPanelH, 28, 22, 18, 245);

    DrawModel();
    DrawFields();
    DrawList();
    DrawSummons();

    if (closeBtn_) closeBtn_->Render();
    if (rideBtn_) rideBtn_->Render();
    if (skillBtn_) skillBtn_->Render();
    if (feedBtn_) feedBtn_->Render();
    if (controlBtn_) controlBtn_->Render();
    if (clearBtn_) clearBtn_->Render();
}

void MountWindow::Update()
{
    if (anim_.loaded) anim_.Update();
}

bool MountWindow::HandleEvent(const SDL_Event& e)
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

    if (e.type == SDL_MOUSEWHEEL)
    {
        const int visible = kListH / kRowH;
        if (mx >= windowX + kListX && mx < windowX + kListX + kListW &&
            my >= windowY + kListY && my < windowY + kListY + kListH)
        {
            const int maxScroll = std::max(0, (int)mounts_.size() - visible);
            listScroll_ += (e.wheel.y < 0 ? 1 : -1);
            listScroll_ = std::max(0, std::min(listScroll_, maxScroll));
            consumed = true;
        }
        const int svisible = kSumH / kRowH;
        if (mx >= windowX + kSumX && mx < windowX + kSumX + kSumW &&
            my >= windowY + kSumY && my < windowY + kSumY + kSumH)
        {
            const int maxScroll = std::max(0, (int)summons_.size() - svisible);
            summonScroll_ += (e.wheel.y < 0 ? 1 : -1);
            summonScroll_ = std::max(0, std::min(summonScroll_, maxScroll));
            consumed = true;
        }
    }

    if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT)
    {
        int idx = -1;
        if (MountHit(mx, my, &idx))
        {
            selectedMount_ = idx;
            LoadSelection();
            consumed = true;
        }
        if (SummonHit(mx, my, &idx))
        {
            selectedSummon_ = idx;
            UpdateButtons();
            consumed = true;
        }
    }

    if (closeBtn_) consumed |= closeBtn_->HandleEventAt(e, mx, my);
    if (rideBtn_) consumed |= rideBtn_->HandleEventAt(e, mx, my);
    if (skillBtn_) consumed |= skillBtn_->HandleEventAt(e, mx, my);
    if (feedBtn_) consumed |= feedBtn_->HandleEventAt(e, mx, my);
    if (controlBtn_) consumed |= controlBtn_->HandleEventAt(e, mx, my);
    if (clearBtn_) consumed |= clearBtn_->HandleEventAt(e, mx, my);

    if (e.type == SDL_MOUSEMOTION || e.type == SDL_MOUSEBUTTONUP)
        Layout();
    return consumed;
}
