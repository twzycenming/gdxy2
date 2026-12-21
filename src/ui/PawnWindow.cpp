#include "ui/PawnWindow.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/DatabaseInit.hpp"
#include "core/ItemLibrary.hpp"
#include "ui/ItemTip.h"
#include "ui/UiDraw.h"
#include "res/Image.h"
#include "utils.hpp"

namespace
{
const int kW = 393;
const int kH = 481;
const int kCell = 50;
const int kStep = 51;
const int kWareX = 36, kWareY = 36;
const int kBagX = 37, kBagY = 247;
const int kTabW = 15, kTabH = 49, kTabStep = 49;

bool LoadWas(Was& w, SDL_Renderer* r, const char* rel)
{
    return w.Load(r, ResDataPathGbk(rel).c_str());
}

SDL_Texture* FrameTex(Was& w)
{
    const WasFrame* f = w.GetFrame(0);
    return f ? f->tex : nullptr;
}

} // namespace

PawnWindow::~PawnWindow()
{
    // icons_ 是 unique_ptr 容器：clear() 自动 delete，不能调 Image::Release() 二次 delete
    icons_.clear();
}

bool PawnWindow::Init(SDL_Renderer* r, int screenW, int screenH)
{
    renderer_ = r;
    screenW_ = screenW;
    screenH_ = screenH;
    LoadAssets();
    CenterOn(screenW, screenH);
    return true;
}

void PawnWindow::LoadAssets()
{
    if (!renderer_ || assetsLoaded_) return;
    LoadWas(panelBase_, renderer_, "gires4/经典红木/窗口底图/普通界面底.tcp");
    LoadWas(panelFlower_, renderer_, "gires4/经典红木/窗口底图/普通界面花.tcp");
    LoadWas(cellWas_, renderer_, "gires4/经典红木/元件按钮/物品栏-格子.tcp");
    LoadWas(tabWas_, renderer_, "gires4/经典红木/元件按钮/物品栏-页签.tcp");
    LoadWas(smallBtn_, renderer_, "gires4/经典红木/元件按钮/小按钮.tcp");
    LoadWas(closeWas_, renderer_, "gires4/经典红木/窗口底图/关闭按钮.tcp");
    LoadWas(tipWas_, renderer_, "gires4/经典红木/元件按钮/透明框_2.tcp");
    assetsLoaded_ = true;

    closeBtn_ = std::make_unique<WasButton>();
    closeBtn_->InitFromSprite(renderer_, &closeWas_);
    closeBtn_->SetFrameForState(0, 0, 0, 0);
    closeBtn_->SetStretch(true, 0);
    closeBtn_->OnPress = [this]() { Close(); };

    sortBtn_ = std::make_unique<WasButton>();
    sortBtn_->InitFromSprite(renderer_, &smallBtn_);
    sortBtn_->SetStretch(true, 0);
    sortBtn_->SetFrameForState(0, 0, 0, 0);
    sortBtn_->OnPress = [this]() {
        if (!role_) return;
        if (PawnStore::SortPage(role_->DBNum("id"), warePage_))
            Reload();
    };
}

void PawnWindow::SetRole(RoleInfo* role)
{
    role_ = role;
    if (IsOpen()) Reload();
}

void PawnWindow::CenterOn(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    windowX = (screenW - kW) / 2;
    windowY = (screenH - kH) / 2;
    if (windowX < 0) windowX = 0;
    if (windowY < 0) windowY = 0;
    LayoutControls();
}

void PawnWindow::LayoutControls()
{
    if (closeBtn_)
    {
        closeBtn_->SetBounds(windowX + kW - 26, windowY + 1, 24, 25);
        closeBtn_->SetDrawRect(windowX + kW - 26, windowY + 1,
                               closeWas_.GetWidth() > 0 ? closeWas_.GetWidth() : 24,
                               closeWas_.GetHeight() > 0 ? closeWas_.GetHeight() : 23);
    }
    if (sortBtn_)
        sortBtn_->SetBounds(windowX + 343, windowY + 215, 40, 20);
}

void PawnWindow::OnMove()
{
    LayoutControls();
}

void PawnWindow::Toggle(int screenW, int screenH)
{
    if (IsOpen()) { Close(); return; }
    CenterOn(screenW, screenH);
    warePage_ = 1;
    bagPage_ = 1;
    Reload();
    Open();
    Activate();
}

void PawnWindow::Reload()
{
    warePages_ = role_ ? PawnStore::PageCount(*role_) : 1;
    const int bagMax = role_ ? ItemStore::BagMaxSlotsForRole(role_->DBNum("id")) : 24;
    bagPages_ = std::max(1, (bagMax + 23) / 24);
    if (warePage_ > warePages_) warePage_ = warePages_;
    if (bagPage_ > bagPages_) bagPage_ = bagPages_;
    if (warePage_ < 1) warePage_ = 1;
    if (bagPage_ < 1) bagPage_ = 1;
    ReloadWarehouse();
    ReloadBag();
}

void PawnWindow::ReloadWarehouse()
{
    warehouse_.clear();
    if (role_) PawnStore::LoadPage(role_->DBNum("id"), warePage_, warehouse_);
}

void PawnWindow::ReloadBag()
{
    bag_.clear();
    if (role_) ItemStore::LoadBag(role_->DBNum("id"), bag_);
}

SDL_Texture* PawnWindow::IconTexture(const std::string& name, int fallbackId)
{
    int id = fallbackId;
    if (const ItemDef* def = ItemByName(name.c_str())) id = def->id;
    if (id <= 0) return nullptr;
    auto it = icons_.find(id);
    if (it != icons_.end())
        return it->second ? it->second->AcquireTexture(renderer_) : nullptr;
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
    img->AcquireTexture(renderer_);
    icons_[id] = std::unique_ptr<Image>(img);
    return img->AcquireTexture(renderer_);
}

void PawnWindow::DrawPanel()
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
    TextRender::Get().DrawIn("当铺", SDL_Rect{ windowX, windowY + 7, kW, 18 }, st);
}

void PawnWindow::DrawTabs(int x, int y, int page, int maxPages)
{
    SDL_Texture* tab = FrameTex(tabWas_);
    for (int i = 1; i <= 4; ++i)
    {
        const int ty = y + (i - 1) * kTabStep;
        if (i <= maxPages && tab)
        {
            SDL_Rect src{ 0, 0, tabWas_.GetWidth(), tabWas_.GetHeight() };
            SDL_Rect dst{ x, ty, kTabW, kTabH };
            UiDraw::Blit(renderer_, tab, &src, &dst);
        }
        else
        {
            UiDraw::Fill(renderer_, x, ty, kTabW, kTabH, 55, 42, 28, 210);
            UiDraw::Frame(renderer_, x, ty, kTabW, kTabH, 110, 90, 60);
        }
        TextStyle st;
        st.size = 12;
        st.bold = i == page;
        st.align = TextAlign::Center;
        st.color = i == page ? SDL_Color{ 255, 225, 140, 255 } : SDL_Color{ 200, 180, 140, 255 };
        char b[8];
        snprintf(b, sizeof b, "%d", i);
        TextRender::Get().DrawIn(b, SDL_Rect{ x, ty + 16, kTabW, 16 }, st);
    }
}

void PawnWindow::DrawGrid(int gx, int gy, const std::vector<DbItem>& items, int page,
                          int maxPages, int tabX)
{
    SDL_Texture* cell = FrameTex(cellWas_);
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 6; ++c)
        {
            const int x = windowX + gx + c * kStep;
            const int y = windowY + gy + r * kStep;
            if (cell)
            {
                SDL_Rect dst{ x, y, kCell, kCell };
                UiDraw::Blit(renderer_, cell, nullptr, &dst);
            }
            else
            {
                UiDraw::Fill(renderer_, x, y, kCell, kCell, 40, 30, 20, 220);
                UiDraw::Frame(renderer_, x, y, kCell, kCell, 140, 115, 80);
            }
        }

    const int base = (page - 1) * 24;
    for (const auto& it : items)
    {
        int index = 0;
        if (it.pos & 512) index = ((it.pos & 0xFF) - 1) % 24;
        else index = it.pos - base - 1;
        if (index < 0 || index >= 24) continue;
        const int x = windowX + gx + (index % 6) * kStep;
        const int y = windowY + gy + (index / 6) * kStep;
        SDL_Texture* icon = IconTexture(it.name, 0);
        if (icon)
        {
            SDL_Rect dst{ x + 4, y + 4, kCell - 8, kCell - 8 };
            UiDraw::Blit(renderer_, icon, nullptr, &dst);
        }
        else
        {
            TextStyle st;
            st.size = 10;
            st.align = TextAlign::Center;
            st.color = SDL_Color{ 235, 225, 190, 255 };
            TextRender::Get().DrawIn(it.name, SDL_Rect{ x + 1, y, kCell - 2, kCell }, st);
        }
        if (it.count > 1)
        {
            TextStyle st;
            st.size = 11;
            st.color = SDL_Color{ 255, 245, 180, 255 };
            char b[16];
            snprintf(b, sizeof b, "%d", it.count);
            TextRender::Get().Draw(b, x + kCell - 18, y + kCell - 15, st);
        }
    }
    DrawTabs(tabX, gy, page, maxPages);
}

void PawnWindow::Render()
{
    if (!IsOpen() || !renderer_) return;
    DrawPanel();
    DrawGrid(kWareX, kWareY, warehouse_, warePage_, warePages_, windowX + 343);
    DrawGrid(kBagX, kBagY, bag_, bagPage_, bagPages_, windowX + 344);

    if (FrameTex(smallBtn_) && sortBtn_)
    {
        sortBtn_->SetText("整理", 12, SDL_Color{ 255, 235, 170, 255 }, true, TextAlign::Center);
        sortBtn_->Render();
    }
    else
    {
        UiDraw::Fill(renderer_, windowX + 343, windowY + 215, 40, 20, 92, 68, 42, 230);
        UiDraw::Frame(renderer_, windowX + 343, windowY + 215, 40, 20, 200, 170, 110);
        TextStyle st;
        st.size = 12;
        st.align = TextAlign::Center;
        st.color = SDL_Color{ 255, 235, 170, 255 };
        TextRender::Get().DrawIn("整理", SDL_Rect{ windowX + 343, windowY + 215, 40, 20 }, st);
    }
    if (closeBtn_) closeBtn_->Render();

    // tooltip
    if (hoverWhich_ >= 0 && hoverIndex_ >= 0)
    {
        const std::vector<DbItem>& list = hoverWhich_ == 0 ? warehouse_ : bag_;
        if (hoverIndex_ < (int)list.size())
        {
            const DbItem& it = list[hoverIndex_];
            ItemTip::Draw(renderer_, tipWas_, it.name, "", "", 0,
                          windowX + 200, windowY + 120, screenW_, screenH_,
                          [this](int id) -> SDL_Texture* {
                              auto f = icons_.find(id);
                              return f != icons_.end() && f->second ? f->second->AcquireTexture(renderer_) : nullptr;
                          });
        }
    }
}

int PawnWindow::CellAt(int mx, int my, int gx, int gy, int baseSlot, DbItem** out)
{
    if (out) *out = nullptr;
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 6; ++c)
        {
            const int x = windowX + gx + c * kStep;
            const int y = windowY + gy + r * kStep;
            if (mx < x || mx >= x + kCell || my < y || my >= y + kCell) continue;
            const int idx = baseSlot + r * 6 + c;
            const std::vector<DbItem>& list = (gx == kWareX) ? warehouse_ : bag_;
            for (int i = 0; i < (int)list.size(); ++i)
            {
                const int pos = list[i].pos;
                int slot = 0;
                if (pos & 512) slot = (pos & 0xFF) - 1;
                else slot = pos - 1;
                if (slot == idx)
                {
                    if (out) *out = const_cast<DbItem*>(&list[i]);
                    return idx;
                }
            }
            return idx;
        }
    return -1;
}

int PawnWindow::TabAt(int mx, int my, int x, int y, int maxPages) const
{
    for (int i = 1; i <= 4; ++i)
    {
        const int ty = windowY + y + (i - 1) * kTabStep;
        if (mx >= x && mx < x + kTabW && my >= ty && my < ty + kTabH)
            return i <= maxPages ? i : 0;
    }
    return 0;
}

bool PawnWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kW && my >= windowY && my < windowY + kH;
}

bool PawnWindow::IsDragArea(int mx, int my) const
{
    // 全窗空白可拖（lua 窗口口径）；格子/按钮会认领按下
    return IsInWindow(mx, my);
}

bool PawnWindow::HandleEvent(const SDL_Event& e)
{
    if (!IsOpen()) return false;
    if ((e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) &&
        e.button.button == SDL_BUTTON_RIGHT)
    {
        if (!IsInWindow(e.button.x, e.button.y)) return false;
        if (e.type == SDL_MOUSEBUTTONUP && role_)
        {
            DbItem* item = nullptr;
            const int top = CellAt(e.button.x, e.button.y, kWareX, kWareY,
                                   (warePage_ - 1) * 24, &item);
            const int bot = CellAt(e.button.x, e.button.y, kBagX, kBagY,
                                   (bagPage_ - 1) * 24, &item);
            if (top >= 0 && item)
            {
                if (!PawnStore::Withdraw(role_->DBNum("id"), item->nid))
                {
                    if (OnToast) OnToast("#Y没有位置放了");
                }
                else
                {
                    Reload();
                    if (OnChanged) OnChanged();
                }
                return true;
            }
            if (bot >= 0 && item)
            {
                if (!PawnStore::Deposit(role_->DBNum("id"), item->nid, warePage_))
                {
                    if (OnToast) OnToast("#Y没有位置放了");
                }
                else
                {
                    Reload();
                    if (OnChanged) OnChanged();
                }
                return true;
            }
        }
        // 空白处右键 = 关窗（不当铺/背包格子才走这里）
        return UIWindow::HandleEvent(e);
    }

    if (UIWindow::HandleEvent(e)) return true;

    if (e.type == SDL_MOUSEMOTION)
    {
        if (closeBtn_) closeBtn_->HandleEventAt(e, e.motion.x, e.motion.y);
        if (sortBtn_) sortBtn_->HandleEventAt(e, e.motion.x, e.motion.y);
        hoverWhich_ = -1;
        hoverIndex_ = -1;
        DbItem* item = nullptr;
        const int top = CellAt(e.motion.x, e.motion.y, kWareX, kWareY, (warePage_ - 1) * 24, &item);
        if (top >= 0 && item) { hoverWhich_ = 0; hoverIndex_ = item - warehouse_.data(); }
        else
        {
            const int bot = CellAt(e.motion.x, e.motion.y, kBagX, kBagY, (bagPage_ - 1) * 24, &item);
            if (bot >= 0 && item) { hoverWhich_ = 1; hoverIndex_ = item - bag_.data(); }
        }
        return IsInWindow(e.motion.x, e.motion.y);
    }

    if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP)
    {
        if (closeBtn_ && closeBtn_->HandleEventAt(e, e.button.x, e.button.y)) return true;
        if (sortBtn_ && sortBtn_->HandleEventAt(e, e.button.x, e.button.y)) return true;
        if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT)
        {
            const int wt = TabAt(e.button.x, e.button.y, windowX + 343, kWareY, warePages_);
            if (wt > 0) { warePage_ = wt; ReloadWarehouse(); return true; }
            const int bt = TabAt(e.button.x, e.button.y, windowX + 344, kBagY, bagPages_);
            if (bt > 0) { bagPage_ = bt; ReloadBag(); return true; }
        }
        return IsInWindow(e.button.x, e.button.y);
    }
    return false;
}
