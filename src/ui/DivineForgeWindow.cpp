// ============================================================================
//  DivineForgeWindow.cpp -- 何大雷 / 崔无眠 8 分支
//  参考：lua\lua-Client\界面\窗口\npc\{神兵升级,神兵强化,神兵精炼,神兵炼化,
//        灌输灵气,仙器升级,仙器炼化,仙器重铸}.lua
// ============================================================================
#include "ui/DivineForgeWindow.h"
#include "InputScale.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "core/DatabaseInit.hpp"
#include "core/EquipCatalog.hpp"
#include "core/ItemLibrary.hpp"
#include "core/WorkshopStore.hpp"
#include "ui/ItemTip.h"
#include "ui/TextRender.h"
#include "ui/UiDraw.h"
#include "utils.hpp"

namespace
{
std::string NumText(long long v)
{
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%lld", v);
    return buf;
}

std::string ValText(double v)
{
    char buf[48];
    if (std::fabs(v - std::round(v)) < 1e-9)
        std::snprintf(buf, sizeof(buf), "%lld", (long long)std::llround(v));
    else
        std::snprintf(buf, sizeof(buf), "%g", v);
    return buf;
}

SDL_Rect Rect4(int x, int y, int w, int h)
{
    SDL_Rect r{x, y, w, h};
    return r;
}

const int kRows = 4;
const int kCols = 6;
const int kCells = kRows * kCols;
const int kStep = 51;
const int kCellSize = 52;
const int kBagY = 187;

bool LoadWas(Was& w, SDL_Renderer* r, const char* rel)
{
    return w.Load(r, ResDataPathGbk(rel).c_str());
}

void StretchTex(SDL_Renderer* r, SDL_Texture* tex, int x, int y, int w, int h)
{
    if (!tex) return;
    SDL_Rect dst{x, y, w, h};
    UiDraw::Blit(r, tex, nullptr, &dst);
}
}

DivineForgeWindow::~DivineForgeWindow()
{
    for (auto& kv : icons_)
        if (kv.second) kv.second->Release();
    icons_.clear();
}

bool DivineForgeWindow::Init(SDL_Renderer* r, int screenW, int screenH)
{
    renderer_ = r;
    screenW_ = screenW;
    screenH_ = screenH;
    LoadAssets();
    CenterOn(screenW, screenH);
    return true;
}

void DivineForgeWindow::LoadAssets()
{
    if (!renderer_ || assetsLoaded_)
        return;
    LoadWas(panelBase_, renderer_, "gires4/经典红木/窗口底图/普通界面底.tcp");
    LoadWas(panelFlower_, renderer_, "gires4/经典红木/窗口底图/普通界面花.tcp");
    LoadWas(cellBg_, renderer_, "gires4/经典红木/元件按钮/物品栏-格子.tcp");
    LoadWas(cellFrame_, renderer_, "gires4/经典红木/元件按钮/物品栏-边框.tcp");
    LoadWas(titleBar_, renderer_, "gires4/经典红木/元件按钮/列表框标题.tcp");
    LoadWas(smallBtn_, renderer_, "gires4/经典红木/元件按钮/小按钮.tcp");
    LoadWas(closeWas_, renderer_, "gires4/经典红木/窗口底图/关闭按钮.tcp");
    tipLoaded_ = LoadWas(tipWas_, renderer_, "gires4/经典红木/元件按钮/透明框_2.tcp");
    assetsLoaded_ = true;

    closeBtn_ = std::make_unique<WasButton>();
    closeBtn_->InitFromSprite(renderer_, &closeWas_);
    closeBtn_->SetFrameForState(0, 0, 0, 0);
    closeBtn_->SetStretch(true, 0);
    closeBtn_->OnPress = [this]() { Close(); };

    submitBtn_ = std::make_unique<WasButton>();
    submitBtn_->InitFromSprite(renderer_, &smallBtn_);
    submitBtn_->SetStretch(true, 0);
    submitBtn_->SetFrameForState(0, 0, 0, 0);
    submitBtn_->SetEnabled(false);
    submitBtn_->OnPress = [this]() { DoSubmit(); };

    Log("[DIVINE] 素材 底图=%s 花=%s 格子=%s 标题=%s 关闭=%s\n",
        FrameTex(panelBase_) ? "OK" : "FAIL",
        FrameTex(panelFlower_) ? "OK" : "FAIL",
        FrameTex(cellBg_) ? "OK" : "FAIL",
        FrameTex(titleBar_) ? "OK" : "FAIL",
        closeBtn_ ? "OK" : "FAIL");
}

void DivineForgeWindow::SetRole(RoleInfo* role)
{
    role_ = role;
    if (IsOpen())
        Reload();
}

void DivineForgeWindow::SetMode(DivineStore::Mode mode)
{
    if (mode_ == mode)
        return;
    mode_ = mode;
    retain_ = (mode_ == DivineStore::Mode::DIVINE_TEMPER);
    submitNid_[0].clear();
    submitNid_[1].clear();
    submitName_[0].clear();
    submitName_[1].clear();
    modal_ = Modal::NONE;
    DivineStore::DiscardPending();
    preview_ = DivineStore::Preview{};
    LayoutControls();
    if (IsOpen())
        Reload();
}

void DivineForgeWindow::Toggle(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    if (IsOpen())
    {
        Close();
        modal_ = Modal::NONE;
        DivineStore::DiscardPending();
        return;
    }
    retain_ = (mode_ == DivineStore::Mode::DIVINE_TEMPER);
    page_ = 1;
    submitNid_[0].clear();
    submitNid_[1].clear();
    submitName_[0].clear();
    submitName_[1].clear();
    preview_ = DivineStore::Preview{};
    modal_ = Modal::NONE;
    DivineStore::DiscardPending();
    if (submitBtn_) submitBtn_->SetEnabled(false);
    CenterOn(screenW, screenH);
    Reload();
    Open();
    Activate();
}

void DivineForgeWindow::CenterOn(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    int w = Width();
    windowX = (screenW - w) / 2;
    windowY = (screenH - Height()) / 2;
    if (windowX < 0) windowX = 0;
    if (windowY < 0) windowY = 0;
    LayoutControls();
}

void DivineForgeWindow::LayoutControls()
{
    if (closeBtn_)
    {
        closeBtn_->SetBounds(windowX + Width() - 26, windowY + 1, 24, 25);
        closeBtn_->SetDrawRect(windowX + Width() - 26, windowY + 1,
                               closeWas_.GetWidth() > 0 ? closeWas_.GetWidth() : 24,
                               closeWas_.GetHeight() > 0 ? closeWas_.GetHeight() : 23);
    }
    if (submitBtn_)
        submitBtn_->SetBounds(windowX + ButtonX(), windowY + ButtonY(), ButtonW(), 24);
}

void DivineForgeWindow::OnMove()
{
    LayoutControls();
}

void DivineForgeWindow::Reload()
{
    RebuildBagMap();
    if (role_)
        silver_ = WorkshopStore::Silver(*role_);
    else
        silver_ = 0;
    RefreshPreview(false);
}

bool DivineForgeWindow::FillByNid(const std::string& nid1, const std::string& nid2)
{
    if (!role_ || !role_->HasData()) return false;
    submitNid_[0].clear();
    submitNid_[1].clear();
    submitName_[0].clear();
    submitName_[1].clear();
    ReloadBag();
    const std::array<std::string, 2> want{ nid1, nid2 };
    for (int s = 0; s < 2; ++s)
    {
        if (want[s].empty()) continue;
        bool found = false;
        for (size_t i = 0; i < bag_.size(); ++i)
        {
            if (bag_[i].nid != want[s]) continue;
            AddBagItem(static_cast<int>(i));
            found = true;
            break;
        }
        if (!found)
        {
            Log("[DIVINE] 提交格%d 找不到 nid=%s\n", s + 1, want[s].c_str());
            return false;
        }
    }
    return !submitNid_[0].empty();
}

void DivineForgeWindow::ReloadBag()
{
    bag_.clear();
    if (role_ && renderer_)
        ItemStore::LoadBag(role_->DBNum("id"), bag_);
    RebuildBagMap();
    RefreshPreview(false);
}

bool DivineForgeWindow::FillByName(const std::string& name1, const std::string& name2)
{
    if (!role_ || !role_->HasData()) return false;
    submitNid_[0].clear();
    submitNid_[1].clear();
    submitName_[0].clear();
    submitName_[1].clear();
    ReloadBag();
    const std::array<std::string, 2> want{ name1, name2 };
    for (int s = 0; s < 2; ++s)
    {
        if (want[s].empty()) continue;
        bool found = false;
        for (size_t i = 0; i < bag_.size(); ++i)
        {
            if (bag_[i].name != want[s]) continue;
            AddBagItem(static_cast<int>(i));
            found = true;
            break;
        }
        if (!found)
        {
            Log("[DIVINE] 提交格%d 找不到物品 %s\n", s + 1, want[s].c_str());
            return false;
        }
    }
    return !submitNid_[0].empty();
}

void DivineForgeWindow::RebuildBagMap()
{
    if (bag_.empty() && role_)
    {
        bag_.clear();
        ItemStore::LoadBag(role_->DBNum("id"), bag_);
    }
    cellBag_.fill(-1);
    const int base = (page_ - 1) * kCells;
    for (int i = 0; i < static_cast<int>(bag_.size()); ++i)
    {
        const int p = bag_[i].pos;
        if (p <= 0 || (p & (ItemStore::kEquipFlag | 512 | 1024)))
            continue;
        const int pageSlot = p - base - 1;
        if (pageSlot >= 0 && pageSlot < kCells)
            cellBag_[pageSlot] = i;
    }
}

int DivineForgeWindow::PageCount() const
{
    if (!role_) return 1;
    const int maxSlots = ItemStore::BagMaxSlotsForRole(role_->DBNum("id"));
    return std::max(1, (maxSlots + kCells - 1) / kCells);
}

void DivineForgeWindow::SetPage(int page)
{
    const int pages = PageCount();
    if (page < 1) page = pages;
    if (page > pages) page = 1;
    if (page == page_) return;
    page_ = page;
    RebuildBagMap();
    hoverBag_ = -1;
}

int DivineForgeWindow::Width() const
{
    return mode_ == DivineStore::Mode::IMMORTAL_QI ? 383 : 370;
}

int DivineForgeWindow::SlotSize() const
{
    return (mode_ == DivineStore::Mode::IMMORTAL_UPGRADE ||
            mode_ == DivineStore::Mode::IMMORTAL_SMELT) ? 50 : 65;
}

int DivineForgeWindow::SlotX(int slot) const
{
    if (mode_ == DivineStore::Mode::IMMORTAL_QI)
        return slot == 0 ? 106 : 239;
    if (mode_ == DivineStore::Mode::IMMORTAL_UPGRADE ||
        mode_ == DivineStore::Mode::IMMORTAL_SMELT)
        return slot == 0 ? 92 : 224;
    return slot == 0 ? 92 : 225;
}

int DivineForgeWindow::BagX() const
{
    return mode_ == DivineStore::Mode::IMMORTAL_QI ? 36 : 21;
}

int DivineForgeWindow::ButtonX() const
{
    switch (mode_)
    {
    case DivineStore::Mode::DIVINE_UPGRADE:
    case DivineStore::Mode::DIVINE_REFINE:
    case DivineStore::Mode::DIVINE_TEMPER:
        return 276;
    default:
        return 286;
    }
}

int DivineForgeWindow::ButtonW() const
{
    switch (mode_)
    {
    case DivineStore::Mode::DIVINE_UPGRADE:
    case DivineStore::Mode::DIVINE_REFINE:
    case DivineStore::Mode::DIVINE_TEMPER:
        return 60;
    default:
        return 85;
    }
}

const char* DivineForgeWindow::ButtonText() const
{
    switch (mode_)
    {
    case DivineStore::Mode::DIVINE_UPGRADE:   return "升级";
    case DivineStore::Mode::DIVINE_REFINE:    return "精炼";
    case DivineStore::Mode::DIVINE_TEMPER:    return "炼化";
    case DivineStore::Mode::DIVINE_SMELT:     return "炼化";
    case DivineStore::Mode::IMMORTAL_QI:      return "灌  输";
    case DivineStore::Mode::IMMORTAL_UPGRADE: return "升级";
    case DivineStore::Mode::IMMORTAL_SMELT:   return "炼化";
    case DivineStore::Mode::IMMORTAL_RECAST:  return "重铸";
    default: return "确定";
    }
}

void DivineForgeWindow::SubmitRect(int slot, int* x, int* y, int* w, int* h) const
{
    *x = windowX + SlotX(slot);
    *y = windowY + SlotY();
    *w = SlotSize();
    *h = SlotSize();
}

int DivineForgeWindow::SubmitSlotAt(int mx, int my) const
{
    for (int s = 0; s < 2; ++s)
    {
        int x, y, w, h;
        SubmitRect(s, &x, &y, &w, &h);
        if (mx >= x && mx < x + w && my >= y && my < y + h)
            return s;
    }
    return -1;
}

void DivineForgeWindow::BagCellRect(int cell, int* x, int* y, int* w, int* h) const
{
    *x = windowX + BagX() + (cell % kCols) * kStep;
    *y = windowY + kBagY + (cell / kCols) * kStep;
    *w = kCellSize;
    *h = kCellSize;
}

int DivineForgeWindow::BagCellAt(int mx, int my) const
{
    for (int c = 0; c < kCells; ++c)
    {
        int x, y, w, h;
        BagCellRect(c, &x, &y, &w, &h);
        if (mx >= x && mx < x + w && my >= y && my < y + h)
            return c;
    }
    return -1;
}

void DivineForgeWindow::AddBagItem(int bagIndex)
{
    if (bagIndex < 0 || bagIndex >= static_cast<int>(bag_.size()))
        return;
    const DbItem& item = bag_[bagIndex];
    for (int s = 0; s < 2; ++s)
        if (submitNid_[s] == item.nid) return;
    for (int s = 0; s < 2; ++s)
    {
        if (submitNid_[s].empty())
        {
            submitNid_[s] = item.nid;
            submitName_[s] = item.name;
            Log("[DIVINE] 提交格%d ← %s(%s)\n", s + 1, item.name.c_str(), item.nid.c_str());
            RefreshPreview(true);
            return;
        }
    }
    if (OnToast) OnToast("#Y提交格已满。");
}

void DivineForgeWindow::RemoveSubmit(int slot)
{
    if (slot < 0 || slot >= 2) return;
    submitNid_[slot].clear();
    submitName_[slot].clear();
    RefreshPreview(false);
}

void DivineForgeWindow::RefreshPreview(bool notify)
{
    preview_ = DivineStore::Preview{};
    const bool both = !submitNid_[0].empty() && !submitNid_[1].empty();
    if (!both || !role_)
    {
        if (submitBtn_) submitBtn_->SetEnabled(false);
        return;
    }
    bool retain = retain_ && (mode_ == DivineStore::Mode::DIVINE_TEMPER ||
                              mode_ == DivineStore::Mode::IMMORTAL_SMELT);
    preview_ = DivineStore::Inspect(*role_, mode_, submitNid_[0], submitNid_[1], retain);
    if (!preview_.error.empty() && notify && OnToast)
        OnToast(preview_.error);
    if (submitBtn_) submitBtn_->SetEnabled(preview_.ok);
}

void DivineForgeWindow::DoSubmit()
{
    if (!role_ || !preview_.ok)
        return;

    if (mode_ == DivineStore::Mode::IMMORTAL_RECAST)
    {
        confirmStone_ = submitName_[1];
        modal_ = Modal::RECAST_CONFIRM;
        return;
    }

    bool retain = retain_ && (mode_ == DivineStore::Mode::DIVINE_TEMPER ||
                              mode_ == DivineStore::Mode::IMMORTAL_SMELT);
    DivineStore::Outcome out = DivineStore::Execute(*role_, mode_, submitNid_[0],
                                                     submitNid_[1], retain);
    if (!out.error.empty())
    {
        if (OnToast) OnToast(out.error);
        RefreshPreview(false);
        silver_ = WorkshopStore::Silver(*role_);
        return;
    }

    if (out.compare)
    {
        // 保留来源，比较窗「再次炼化」在有同栈材料时还能继续
        lastNid_ = submitNid_;
        lastName_ = submitName_;
        lastRetain_ = retain;
        hasLastPair_ = true;
    }

    submitNid_[0].clear();
    submitNid_[1].clear();
    submitName_[0].clear();
    submitName_[1].clear();
    preview_ = DivineStore::Preview{};
    if (submitBtn_) submitBtn_->SetEnabled(false);
    silver_ = WorkshopStore::Silver(*role_);
    ReloadBag();

    if (out.compare)
    {
        OpenCompare(out);
        return;
    }
    if (OnToast)
        OnToast(out.text.empty() ? "#Y操作成功。" : out.text);
    if (OnBagChanged) OnBagChanged();
}

void DivineForgeWindow::DoRecast()
{
    if (!role_) return;
    DivineStore::Outcome out = DivineStore::Execute(
        *role_, DivineStore::Mode::IMMORTAL_RECAST, submitNid_[0], submitNid_[1], false);
    if (!out.error.empty())
    {
        CloseModal();
        if (OnToast) OnToast(out.error);
        RefreshPreview(false);
        silver_ = WorkshopStore::Silver(*role_);
        return;
    }
    CloseModal();
    submitNid_[0].clear();
    submitNid_[1].clear();
    submitName_[0].clear();
    submitName_[1].clear();
    preview_ = DivineStore::Preview{};
    if (submitBtn_) submitBtn_->SetEnabled(false);
    silver_ = WorkshopStore::Silver(*role_);
    ReloadBag();
    if (OnToast) OnToast(out.text.empty() ? "#Y仙器已重铸。" : out.text);
    if (OnBagChanged) OnBagChanged();
}

void DivineForgeWindow::OpenCompare(const DivineStore::Outcome& out)
{
    compare_ = out;
    modal_ = Modal::COMPARE;
}

void DivineForgeWindow::CloseModal()
{
    if (modal_ == Modal::COMPARE)
        DivineStore::DiscardPending();
    modal_ = Modal::NONE;
    compare_ = DivineStore::Outcome{};
    confirmStone_.clear();
}

SDL_Rect DivineForgeWindow::ModalRect() const
{
    int w = modal_ == Modal::COMPARE ? 472 : 360;
    int h = modal_ == Modal::COMPARE ? 327 : 150;
    SDL_Rect r;
    r.x = (screenW_ - w) / 2;
    r.y = (screenH_ - h) / 2;
    r.w = w;
    r.h = h;
    return r;
}

bool DivineForgeWindow::InModalButton(int mx, int my, int index, int* count) const
{
    SDL_Rect m = ModalRect();
    if (count) *count = (modal_ == Modal::COMPARE ? 4 : 3);
    SDL_Rect btn;
    if (index == 0)
    {
        if (modal_ == Modal::COMPARE)
            btn = Rect4(m.x + 68, m.y + 276, 119, 27);
        else
            btn = Rect4(m.x + 64, m.y + 96, 100, 27);
    }
    else if (index == 1)
    {
        if (modal_ == Modal::COMPARE)
            btn = Rect4(m.x + 275, m.y + 276, 119, 27);
        else
            btn = Rect4(m.x + 196, m.y + 96, 100, 27);
    }
    else if (index == 2)
        btn = Rect4(m.x + m.w - 26, m.y + 3, 24, 24);
    else
        btn = Rect4(m.x + 324, m.y + 28, 68, 28);
    return mx >= btn.x && mx < btn.x + btn.w && my >= btn.y && my < btn.y + btn.h;
}

bool DivineForgeWindow::IsInWindow(int mx, int my) const
{
    if (modal_ != Modal::NONE)
    {
        SDL_Rect m = ModalRect();
        return mx >= m.x && mx < m.x + m.w && my >= m.y && my < m.y + m.h;
    }
    return mx >= windowX && mx < windowX + Width() && my >= windowY && my < windowY + Height();
}

bool DivineForgeWindow::IsDragArea(int mx, int my) const
{
    // 全窗空白可拖（lua 窗口口径）；弹层（确认/输入）期间只让弹层吃事件
    return modal_ == Modal::NONE && IsInWindow(mx, my);
}

SDL_Texture* DivineForgeWindow::FrameTex(Was& w)
{
    const WasFrame* f = w.GetFrame(0);
    return f ? f->tex : nullptr;
}

SDL_Texture* DivineForgeWindow::IconTexture(int itemId)
{
    if (itemId <= 0 || !renderer_) return nullptr;
    auto it = icons_.find(itemId);
    if (it != icons_.end()) return it->second ? it->second->AcquireTexture(renderer_) : nullptr;
    if (iconMissing_.count(itemId)) return nullptr;
    const std::string rel = ItemIconRelPath(itemId);
    Image* img = Image::CreateFromFile(ResDataPathGbk(rel.c_str()).c_str());
    if (!img)
    {
        iconMissing_.insert(itemId);
        Log("[DIVINE] 图标缺失: %s\n", rel.c_str());
        return nullptr;
    }
    icons_[itemId] = img;
    return img->AcquireTexture(renderer_);
}

// ---------------------------------------------------------------------------
//  绘制
// ---------------------------------------------------------------------------
void DivineForgeWindow::Render()
{
    if (!IsOpen() || !renderer_) return;
    DrawPanel();
    DrawSlots();
    DrawTexts();
    DrawBagGrid();
    if (closeBtn_) closeBtn_->Render();
    DrawTooltip(hoverBag_);
    DrawModal();
}

void DivineForgeWindow::DrawPanel()
{
    SDL_Texture* base = FrameTex(panelBase_);
    SDL_Texture* flower = FrameTex(panelFlower_);
    int w = Width();
    if (flower)
    {
        SDL_Rect src{ 0, 0, std::min(w - 6, panelFlower_.GetWidth()),
                      std::min(Height() - 3, panelFlower_.GetHeight()) };
        SDL_Rect dst{ windowX + 3, windowY, w - 6, Height() - 3 };
        UiDraw::Blit(renderer_, flower, &src, &dst);
    }
    if (base)
        UiDraw::NineSliceTiled(renderer_, base, panelBase_.GetWidth(), panelBase_.GetHeight(),
                               windowX, windowY, w, Height(), 110, 110, 50, 50, 45);
    else
    {
        UiDraw::Fill(renderer_, windowX, windowY, w, Height(), 42, 28, 18, 245);
        UiDraw::Frame(renderer_, windowX, windowY, w, Height(), 190, 160, 110);
    }

    TextStyle st;
    st.size = 16;
    st.bold = true;
    st.align = TextAlign::Center;
    st.color = SDL_Color{ 187, 165, 75, 255 };
    TextRender::Get().DrawIn(TitleText(), SDL_Rect{ windowX, windowY + 7, w, 18 }, st);
}

void DivineForgeWindow::DrawSlots()
{
    SDL_Texture* title = FrameTex(titleBar_);
    SDL_Texture* cell = FrameTex(cellBg_);
    int size = SlotSize();
    static const int kBarX[2] = { 88, 220 };
    static const int kLabelX[2] = { 101, 234 };
    for (int s = 0; s < 2; ++s)
    {
        const int x = windowX + SlotX(s);
        if (title) StretchTex(renderer_, title, windowX + kBarX[s], windowY + 33, 60, 17);
        else
        {
            UiDraw::Fill(renderer_, windowX + kBarX[s], windowY + 33, 60, 17, 70, 52, 32, 220);
            UiDraw::Frame(renderer_, windowX + kBarX[s], windowY + 33, 60, 17, 170, 145, 95);
        }
        if (cell)
        {
            SDL_Rect r{ x, windowY + SlotY(), size, size };
            UiDraw::Blit(renderer_, cell, nullptr, &r);
        }
        else
        {
            UiDraw::Fill(renderer_, x, windowY + SlotY(), size, size, 40, 30, 20, 220);
            UiDraw::Frame(renderer_, x, windowY + SlotY(), size, size, 140, 115, 80);
        }

        TextStyle lab;
        lab.size = 12;
        lab.align = TextAlign::Left;
        lab.color = SDL_Color{ 220, 200, 150, 255 };
        const char* slotText = "物品";
        if (mode_ == DivineStore::Mode::IMMORTAL_UPGRADE)
            slotText = (s == 0 ? "仙器" : "材料");
        TextRender::Get().Draw(slotText, windowX + kLabelX[s], windowY + 36, lab);

        if (submitName_[s].empty()) continue;
        const ItemDef* ed = ItemByName(submitName_[s].c_str());
        SDL_Texture* icon = ed ? IconTexture(ed->id) : nullptr;
        if (icon)
        {
            int pad = size >= 65 ? 5 : 4;
            SDL_Rect r{ x + pad, windowY + SlotY() + pad, size - pad * 2, size - pad * 2 };
            UiDraw::Blit(renderer_, icon, nullptr, &r);
        }
        else
        {
            TextStyle tx;
            tx.size = 11;
            tx.align = TextAlign::Center;
            tx.color = SDL_Color{ 235, 225, 190, 255 };
            TextRender::Get().DrawIn(submitName_[s],
                SDL_Rect{ x + 1, windowY + SlotY(), size - 2, size }, tx);
        }
    }
}

void DivineForgeWindow::DrawTexts()
{
    TextStyle st;
    st.size = 12;
    st.align = TextAlign::Center;
    st.color = SDL_Color{ 220, 200, 150, 255 };
    const SDL_Rect costBox{ windowX + 127, windowY + 128, 134, 20 };
    const SDL_Rect silverBox{ windowX + 127, windowY + 155, 134, 20 };
    UiDraw::Fill(renderer_, costBox.x, costBox.y, costBox.w, costBox.h, 26, 18, 12, 235);
    UiDraw::Frame(renderer_, costBox.x, costBox.y, costBox.w, costBox.h, 120, 95, 60);
    UiDraw::Fill(renderer_, silverBox.x, silverBox.y, silverBox.w, silverBox.h, 26, 18, 12, 235);
    UiDraw::Frame(renderer_, silverBox.x, silverBox.y, silverBox.w, silverBox.h, 120, 95, 60);

    st.size = 13;
    st.align = TextAlign::Left;
    st.color = SDL_Color{ 200, 180, 140, 255 };
    TextRender::Get().Draw("所需金额", windowX + 43, windowY + 132, st);
    TextRender::Get().Draw("拥有金钱", windowX + 43, windowY + 159, st);

    st.bold = true;
    st.color = SDL_Color{ 255, 235, 170, 255 };
    TextRender::Get().DrawIn(preview_.ok ? NumText(preview_.silver) : "",
                             SDL_Rect{ costBox.x, costBox.y, costBox.w, costBox.h }, st);
    st.color = SDL_Color{ 240, 230, 190, 255 };
    TextRender::Get().DrawIn(NumText(silver_),
                             SDL_Rect{ silverBox.x, silverBox.y, silverBox.w, silverBox.h }, st);

    // lua 口径（神兵炼化.lua:67/119、仙器炼化.lua:86/140、神兵强化/升级.lua:70/123）：
    //   失败原因只走 窗口层:提示窗口 → 屏幕中央公共提示弹窗（提交时 Inspect 已经 OnToast），
    //   这里不再画那行 11 号红字，否则同一句提示会显示两遍。

    if (mode_ == DivineStore::Mode::IMMORTAL_SMELT)
    {
        const SDL_Rect cb{ windowX + 164, windowY + 112, 14, 14 };
        UiDraw::Fill(renderer_, cb.x, cb.y, cb.w, cb.h, 26, 20, 12, 255);
        UiDraw::Frame(renderer_, cb.x, cb.y, cb.w, cb.h, 150, 130, 90);
        if (retain_)
        {
            st.size = 13;
            st.align = TextAlign::Center;
            st.color = SDL_Color{ 255, 240, 120, 255 };
            TextRender::Get().DrawIn("√", SDL_Rect{ cb.x, cb.y - 2, cb.w, cb.h + 2 }, st);
        }
        st.size = 12;
        st.align = TextAlign::Left;
        st.color = SDL_Color{ 225, 215, 175, 255 };
        TextRender::Get().Draw("保留属性", windowX + 182, windowY + 112, st);
    }

    if (FrameTex(smallBtn_) && submitBtn_)
    {
        submitBtn_->SetText(ButtonText(), 14,
                            preview_.ok ? SDL_Color{ 255, 235, 170, 255 }
                                        : SDL_Color{ 150, 145, 130, 255 },
                            true, TextAlign::Center);
        submitBtn_->Render();
    }
    else
    {
        UiDraw::Fill(renderer_, windowX + ButtonX(), windowY + ButtonY(), ButtonW(), 24, 92, 68, 42, 230);
        UiDraw::Frame(renderer_, windowX + ButtonX(), windowY + ButtonY(), ButtonW(), 24, 200, 170, 110);
        st.align = TextAlign::Center;
        st.color = SDL_Color{ 255, 235, 170, 255 };
        TextRender::Get().DrawIn(ButtonText(),
            SDL_Rect{ windowX + ButtonX(), windowY + ButtonY(), ButtonW(), 24 }, st);
    }

    st.size = 11;
    st.align = TextAlign::Right;
    st.color = SDL_Color{ 190, 175, 140, 255 };
    char pg[32];
    std::snprintf(pg, sizeof pg, "%d/%d", page_, PageCount());
    TextRender::Get().Draw(pg, windowX + Width() - 18, windowY + 392, st);
}

void DivineForgeWindow::DrawBagGrid()
{
    SDL_Texture* cell = FrameTex(cellBg_);
    for (int i = 0; i < kCells; ++i)
    {
        int x, y, w, h;
        BagCellRect(i, &x, &y, &w, &h);
        if (cell)
        {
            SDL_Rect r{ x, y, w, h };
            UiDraw::Blit(renderer_, cell, nullptr, &r);
        }
        else
        {
            UiDraw::Fill(renderer_, x, y, w, h, 40, 30, 20, 210);
            UiDraw::Frame(renderer_, x, y, w, h, 140, 115, 80);
        }
    }

    SDL_Texture* border = FrameTex(cellFrame_);
    if (border)
        UiDraw::NineSlice(renderer_, border, cellFrame_.GetWidth(), cellFrame_.GetHeight(),
                          windowX + BagX(), windowY + kBagY, 305, 203, 5);

    for (int c = 0; c < kCells; ++c)
    {
        const int bi = cellBag_[c];
        if (bi < 0 || bi >= static_cast<int>(bag_.size())) continue;
        const DbItem& item = bag_[bi];
        int x, y, w, h;
        BagCellRect(c, &x, &y, &w, &h);
        const ItemDef* ed = ItemByName(item.name.c_str());
        SDL_Texture* icon = ed ? IconTexture(ed->id) : nullptr;
        if (icon)
        {
            SDL_Rect r{ x + 3, y + 3, w - 6, h - 6 };
            UiDraw::Blit(renderer_, icon, nullptr, &r);
        }
        else
        {
            TextStyle st;
            st.size = 11;
            st.align = TextAlign::Center;
            st.color = SDL_Color{ 235, 225, 190, 255 };
            TextRender::Get().DrawIn(item.name, SDL_Rect{ x + 1, y, w - 2, h }, st);
        }
        if (item.count > 1)
        {
            TextStyle st;
            st.size = 11;
            st.bold = true;
            st.align = TextAlign::Right;
            st.color = SDL_Color{ 255, 245, 200, 255 };
            TextRender::Get().Draw(NumText(item.count), x + w - 17, y + h - 15, st);
        }
        for (int s = 0; s < 2; ++s)
            if (!submitNid_[s].empty() && submitNid_[s] == item.nid)
                UiDraw::Fill(renderer_, x + 1, y + 1, w - 2, h - 2, 0, 0, 0, 90);
    }
}

void DivineForgeWindow::DrawTooltip(int bagIndex)
{
    if (!tipLoaded_ || bagIndex < 0 || bagIndex >= static_cast<int>(bag_.size())) return;
    const DbItem& item = bag_[bagIndex];
    const ItemDef* ed = ItemByName(item.name.c_str());
    std::string desc = ed ? ed->desc : "";
    std::string attr = ItemTip::BuildEquipDescText(item.data);
    const int iconId = ed ? ed->id : 0;
    int cellIndex = -1;
    for (int c = 0; c < kCells; ++c)
        if (cellBag_[c] == bagIndex) { cellIndex = c; break; }
    if (cellIndex < 0) return;
    const int mx = windowX + BagX() + (cellIndex % kCols) * kStep + 30;
    const int my = windowY + kBagY + (cellIndex / kCols) * kStep + 20;
    ItemTip::Draw(renderer_, tipWas_, item.name, desc, attr, iconId,
                  mx, my, screenW_, screenH_,
                  [this](int id) { return IconTexture(id); });
}

void DivineForgeWindow::DrawModal()
{
    if (modal_ == Modal::NONE || !renderer_) return;
    SDL_Rect m = ModalRect();
    UiDraw::Fill(renderer_, 0, 0, screenW_, screenH_, 0, 0, 0, 120);

    if (panelBase_.GetWidth() > 0)
        UiDraw::NineSliceTiled(renderer_, FrameTex(panelBase_), panelBase_.GetWidth(),
                               panelBase_.GetHeight(), m.x, m.y, m.w, m.h,
                               110, 110, 50, 50, 45);
    else
        UiDraw::Fill(renderer_, m.x, m.y, m.w, m.h, 40, 30, 22, 245);
    UiDraw::Frame(renderer_, m.x, m.y, m.w, m.h, 190, 160, 110);

    TextStyle st;
    st.size = 14;
    st.bold = true;
    st.align = TextAlign::Left;
    st.color = SDL_Color{ 240, 225, 185, 255 };
    TextRender::Get().Draw(modal_ == Modal::COMPARE ? "炼化" : "打造", m.x + 10, m.y + 6, st);

    const SDL_Rect close{ m.x + m.w - 26, m.y + 3, 24, 24 };
    UiDraw::Fill(renderer_, close.x, close.y, close.w, close.h, 70, 30, 20, 235);
    UiDraw::Frame(renderer_, close.x, close.y, close.w, close.h, 160, 120, 70);
    st.align = TextAlign::Center;
    st.color = SDL_Color{ 250, 235, 200, 255 };
    TextRender::Get().DrawIn("×", close, st);

    if (modal_ == Modal::RECAST_CONFIRM)
    {
        st.size = 14;
        st.align = TextAlign::Center;
        st.bold = false;
        st.color = SDL_Color{ 240, 230, 200, 255 };
        TextRender::Get().DrawIn("你确定要用" + confirmStone_ + "洗这件仙器么",
                                 SDL_Rect{ m.x + 20, m.y + 36, m.w - 40, 50 }, st);
        const SDL_Rect cancel{ m.x + 64, m.y + 96, 100, 27 };
        const SDL_Rect ok{ m.x + 196, m.y + 96, 100, 27 };
        UiDraw::Fill(renderer_, cancel.x, cancel.y, cancel.w, cancel.h, 62, 46, 30, 235);
        UiDraw::Fill(renderer_, ok.x, ok.y, ok.w, ok.h, 84, 60, 28, 235);
        UiDraw::Frame(renderer_, cancel.x, cancel.y, cancel.w, cancel.h, 160, 130, 80);
        UiDraw::Frame(renderer_, ok.x, ok.y, ok.w, ok.h, 200, 170, 90);
        st.size = 13;
        st.color = SDL_Color{ 245, 235, 205, 255 };
        TextRender::Get().DrawIn("取消", cancel, st);
        TextRender::Get().DrawIn("确定", ok, st);
        return;
    }

    // 对比窗：472×327，原/新两列（lua 保留炼化 34/244,86,186,171）
    st.size = 12;
    st.bold = true;
    st.align = TextAlign::Center;
    st.color = SDL_Color{ 235, 225, 185, 255 };
    TextRender::Get().DrawIn("原属性", SDL_Rect{ m.x + 36, m.y + 58, 186, 20 }, st);
    TextRender::Get().DrawIn("新属性", SDL_Rect{ m.x + 246, m.y + 58, 186, 20 }, st);

    const SDL_Rect leftList{ m.x + 34, m.y + 86, 186, 171 };
    const SDL_Rect rightList{ m.x + 244, m.y + 86, 186, 171 };
    UiDraw::Fill(renderer_, leftList.x, leftList.y, leftList.w, leftList.h, 20, 14, 10, 220);
    UiDraw::Fill(renderer_, rightList.x, rightList.y, rightList.w, rightList.h, 20, 14, 10, 220);
    UiDraw::Frame(renderer_, leftList.x, leftList.y, leftList.w, leftList.h, 120, 95, 60);
    UiDraw::Frame(renderer_, rightList.x, rightList.y, rightList.w, rightList.h, 120, 95, 60);

    st.size = 11;
    st.bold = false;
    st.align = TextAlign::Left;
    st.color = SDL_Color{ 230, 220, 190, 255 };
    for (size_t i = 0; i < compare_.oldAttrs.size() && i < 6; ++i)
        TextRender::Get().Draw(compare_.oldAttrs[i].name + " " + ValText(compare_.oldAttrs[i].value),
                               leftList.x + 9, leftList.y + 6 + static_cast<int>(i) * 28, st);
    st.color = SDL_Color{ 255, 235, 160, 255 };
    for (size_t i = 0; i < compare_.newAttrs.size() && i < 6; ++i)
        TextRender::Get().Draw(compare_.newAttrs[i].name + " " + ValText(compare_.newAttrs[i].value),
                               rightList.x + 9, rightList.y + 6 + static_cast<int>(i) * 28, st);

    // 再次炼化（lua 324,28 68）
    const SDL_Rect again{ m.x + 324, m.y + 28, 68, 28 };
    UiDraw::Fill(renderer_, again.x, again.y, again.w, again.h, 62, 46, 30, 235);
    UiDraw::Frame(renderer_, again.x, again.y, again.w, again.h, 160, 130, 80);
    st.size = 12;
    st.align = TextAlign::Center;
    st.color = SDL_Color{ 245, 235, 205, 255 };
    TextRender::Get().DrawIn("再次炼化", again, st);

    const SDL_Rect keep{ m.x + 68, m.y + 276, 119, 27 };
    const SDL_Rect repl{ m.x + 275, m.y + 276, 119, 27 };
    UiDraw::Fill(renderer_, keep.x, keep.y, keep.w, keep.h, 62, 46, 30, 235);
    UiDraw::Fill(renderer_, repl.x, repl.y, repl.w, repl.h, 84, 60, 28, 235);
    UiDraw::Frame(renderer_, keep.x, keep.y, keep.w, keep.h, 160, 130, 80);
    UiDraw::Frame(renderer_, repl.x, repl.y, repl.w, repl.h, 200, 170, 90);
    st.size = 12;
    st.align = TextAlign::Center;
    st.color = SDL_Color{ 245, 235, 205, 255 };
    TextRender::Get().DrawIn("保留原属性", keep, st);
    TextRender::Get().DrawIn("替换新属性", repl, st);
}

// ---------------------------------------------------------------------------
//  事件
// ---------------------------------------------------------------------------
bool DivineForgeWindow::HandleEvent(const SDL_Event& e)
{
    if (!IsOpen()) return false;

    if (modal_ != Modal::NONE)
    {
        if (e.type == SDL_MOUSEMOTION)
            return IsInWindow(e.motion.x, e.motion.y);

        if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_RIGHT)
        {
            if (IsInWindow(e.button.x, e.button.y))
            {
                CloseModal();
                return true;
            }
            return false;
        }
        if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT)
        {
            for (int i = 0; i < 4; ++i)
            {
                if (!InModalButton(e.button.x, e.button.y, i, nullptr))
                    continue;
                if (i == 2)
                {
                    CloseModal();
                    return true;
                }
                if (modal_ == Modal::RECAST_CONFIRM)
                {
                    if (i == 1) DoRecast();
                    else CloseModal();
                    return true;
                }
                if (i == 3)
                {
                    // 「再次炼化」：沿用上次的一对 nid，材料还有剩余时直接再提交
                    CloseModal();
                    if (!hasLastPair_) { if (OnToast) OnToast("#Y请重新提交材料。"); return true; }
                    ReloadBag();
                    bool both = false;
                    for (auto& it : bag_)
                    {
                        if (it.nid == lastNid_[0]) { both = true; break; }
                    }
                    if (both)
                    {
                        both = false;
                        for (auto& it : bag_)
                        {
                            if (it.nid == lastNid_[1]) { both = true; break; }
                        }
                    }
                    if (!both)
                    {
                        hasLastPair_ = false;
                        if (OnToast) OnToast("#Y材料已用完，请重新提交。");
                        return true;
                    }
                    submitNid_ = lastNid_;
                    submitName_ = lastName_;
                    retain_ = lastRetain_;
                    RefreshPreview(true);
                    if (preview_.ok) DoSubmit();
                    return true;
                }
                if (i == 1)
                {
                    if (DivineStore::ApplyPendingReplace(*role_))
                    {
                        if (OnToast) OnToast("#Y新属性替换成功。");
                    }
                    else if (OnToast)
                        OnToast("#Y替换失败。");
                    CloseModal();
                    ReloadBag();
                    if (OnBagChanged) OnBagChanged();
                }
                else
                {
                    CloseModal();
                    if (OnToast) OnToast("#Y保留原属性。");
                }
                return true;
            }
            return IsInWindow(e.button.x, e.button.y);
        }
        if (e.type == SDL_MOUSEWHEEL) return true;
        return false;
    }

    // 右键优先：lua 提交格右键取回、背包右键提交；基类右键是关窗
    if ((e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) &&
        e.button.button == SDL_BUTTON_RIGHT)
    {
        if (!IsInWindow(e.button.x, e.button.y)) return false;
        if (e.type == SDL_MOUSEBUTTONUP)
        {
            const int sub = SubmitSlotAt(e.button.x, e.button.y);
            if (sub >= 0) { RemoveSubmit(sub); return true; }
            const int bag = BagCellAt(e.button.x, e.button.y);
            if (bag >= 0) { AddBagItem(cellBag_[bag]); return true; }
        }
        // 空白处右键 = 关窗（不再无脑吞掉，否则整个窗口右键都关不掉）
        return UIWindow::HandleEvent(e);
    }

    if (UIWindow::HandleEvent(e)) return true;

    if (e.type == SDL_MOUSEMOTION)
    {
        if (closeBtn_) closeBtn_->HandleEventAt(e, e.motion.x, e.motion.y);
        if (submitBtn_) submitBtn_->HandleEventAt(e, e.motion.x, e.motion.y);
        hoverBag_ = -1;
        const int cell = BagCellAt(e.motion.x, e.motion.y);
        if (cell >= 0 && cellBag_[cell] >= 0) hoverBag_ = cellBag_[cell];
        hoverSubmit_ = SubmitSlotAt(e.motion.x, e.motion.y);
        return IsInWindow(e.motion.x, e.motion.y);
    }

    if (e.type == SDL_MOUSEWHEEL)
    {
        int mx = 0, my = 0;
        inputs::Mouse(&mx, &my);
        if (!IsInWindow(mx, my)) return false;
        if (BagCellAt(mx, my) >= 0)
        {
            SetPage(page_ + (e.wheel.y > 0 ? 1 : -1));
            return true;
        }
        return false;
    }

    if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP)
    {
        if (closeBtn_ && closeBtn_->HandleEventAt(e, e.button.x, e.button.y)) return true;
        if (submitBtn_ && submitBtn_->HandleEventAt(e, e.button.x, e.button.y)) return true;

        if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT)
        {
            if (mode_ == DivineStore::Mode::IMMORTAL_SMELT &&
                e.button.x >= windowX + 160 && e.button.x < windowX + 262 &&
                e.button.y >= windowY + 108 && e.button.y < windowY + 132)
            {
                retain_ = !retain_;
                RefreshPreview(false);
                return true;
            }
            const int bag = BagCellAt(e.button.x, e.button.y);
            if (bag >= 0) { AddBagItem(cellBag_[bag]); return true; }
            const int sub = SubmitSlotAt(e.button.x, e.button.y);
            if (sub >= 0 && !submitNid_[sub].empty()) return true;
        }
        return IsInWindow(e.button.x, e.button.y);
    }

    return false;
}
