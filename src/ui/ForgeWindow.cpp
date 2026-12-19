#include "ui/ForgeWindow.h"
#include "InputScale.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "core/DatabaseInit.hpp"
#include "core/ItemLibrary.hpp"
#include "ui/ItemTip.h"
#include "ui/UiDraw.h"
#include "utils.hpp"

namespace
{
const int kW = 370;
const int kH = 422;
const int kSlotX[2] = { 88, 220 };
const int kSlotY = 54;
const int kSlotSize = 60;
const int kBagX = 21;
const int kBagY = 185;
const int kStep = 51;
const int kCellSize = 52;

std::string NumText(long long v)
{
    char b[64];
    snprintf(b, sizeof b, "%lld", v);
    return b;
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

// lua 取拉伸图像_宽高：整图拉伸到 w×h
void Stretch(SDL_Renderer* r, SDL_Texture* tex, int x, int y, int w, int h)
{
    if (!r || !tex || w <= 0 || h <= 0) return;
    SDL_Rect d{ x, y, w, h };
    UiDraw::Blit(r, tex, nullptr, &d);
}

std::string SilverText(long long v)
{
    return NumText(v);
}

} // namespace

ForgeWindow::~ForgeWindow()
{
    for (auto& kv : icons_)
        if (kv.second) kv.second->Release();
    icons_.clear();
}

bool ForgeWindow::Init(SDL_Renderer* r, int screenW, int screenH)
{
    renderer_ = r;
    screenW_ = screenW;
    screenH_ = screenH;
    LoadAssets();
    CenterOn(screenW, screenH);
    return true;
}

void ForgeWindow::LoadAssets()
{
    if (!renderer_ || assetsLoaded_) return;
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

    Log("[FORGE] 素材 底图=%s 花=%s 格子=%s 标题=%s 关闭=%s\n",
        FrameTex(panelBase_) ? "OK" : "FAIL",
        FrameTex(panelFlower_) ? "OK" : "FAIL",
        FrameTex(cellBg_) ? "OK" : "FAIL",
        FrameTex(titleBar_) ? "OK" : "FAIL",
        closeBtn_ ? "OK" : "FAIL");
}

void ForgeWindow::SetRole(RoleInfo* role)
{
    role_ = role;
    if (IsOpen()) Reload();
}

void ForgeWindow::SetKind(CraftStore::Kind kind)
{
    kind_ = kind;
    craftMode_ = true;
    if (IsOpen()) Reload();
}

void ForgeWindow::SetForgeMode()
{
    craftMode_ = false;
    if (IsOpen()) Reload();
}

const char* ForgeWindow::TitleText() const
{
    if (!craftMode_) return "打造";
    return (kind_ == CraftStore::Kind::GEM_INLAY) ? "打造" : "合成";
}

const char* ForgeWindow::SlotText(int slot) const
{
    if (!craftMode_) return "物品";
    if (kind_ == CraftStore::Kind::GEM_SYNTH) return "宝石";
    if (kind_ == CraftStore::Kind::DEMON_SYNTH) return "炼妖";
    return slot == 0 ? "装备" : "宝石";
}

const char* ForgeWindow::ButtonText() const
{
    if (!craftMode_) return "升级";
    return (kind_ == CraftStore::Kind::GEM_INLAY) ? "镶嵌" : "合成";
}

void ForgeWindow::CenterOn(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    windowX = (screenW - kW) / 2;
    windowY = (screenH - kH) / 2;
    if (windowX < 0) windowX = 0;
    if (windowY < 0) windowY = 0;
    LayoutControls();
}

void ForgeWindow::LayoutControls()
{
    if (closeBtn_)
    {
        closeBtn_->SetBounds(windowX + kW - 26, windowY + 1, 24, 25);
        closeBtn_->SetDrawRect(windowX + kW - 26, windowY + 1,
                               closeWas_.GetWidth() > 0 ? closeWas_.GetWidth() : 24,
                               closeWas_.GetHeight() > 0 ? closeWas_.GetHeight() : 23);
    }
    if (submitBtn_)
        submitBtn_->SetBounds(windowX + 276, windowY + 141, 60, 24);
}

void ForgeWindow::OnMove()
{
    LayoutControls();
}

void ForgeWindow::Toggle(int screenW, int screenH)
{
    if (IsOpen())
    {
        Close();
        return;
    }
    CenterOn(screenW, screenH);
    page_ = 1;
    submitNid_[0].clear();
    submitNid_[1].clear();
    submitName_[0].clear();
    submitName_[1].clear();
    preview_ = ForgeStore::Preview();
    if (submitBtn_) submitBtn_->SetEnabled(false);
    Reload();
    Open();
    Activate();
}

void ForgeWindow::Reload()
{
    RebuildBagMap();
    if (role_)
        silver_ = craftMode_ ? CraftStore::Silver(*role_) : ForgeStore::Silver(*role_);
    else
        silver_ = 0;
    RefreshPreview();
}

void ForgeWindow::SetPage(int page)
{
    const int pages = PageCount();
    if (page < 1) page = pages;
    if (page > pages) page = 1;
    if (page == page_) return;
    page_ = page;
    RebuildBagMap();
}

int ForgeWindow::PageCount() const
{
    if (!role_) return 1;
    const int maxSlots = ItemStore::BagMaxSlotsForRole(role_->DBNum("id"));
    return std::max(1, (maxSlots + 23) / 24);
}

void ForgeWindow::ReloadBag()
{
    bag_.clear();
    if (role_) ItemStore::LoadBag(role_->DBNum("id"), bag_);
    RebuildBagMap();
}

void ForgeWindow::RebuildBagMap()
{
    if (bag_.empty() && role_) ReloadBag();
    cellBag_.fill(-1);
    const int base = (page_ - 1) * 24;
    for (int i = 0; i < (int)bag_.size(); ++i)
    {
        const int p = bag_[i].pos;
        if (p <= 0 || (p & (ItemStore::kEquipFlag | 512 | 1024))) continue;
        const int pageSlot = p - base - 1;
        if (pageSlot >= 0 && pageSlot < 24) cellBag_[pageSlot] = i;
    }
}

void ForgeWindow::AddBagItem(int bagIndex)
{
    if (bagIndex < 0 || bagIndex >= (int)bag_.size()) return;
    const DbItem& item = bag_[bagIndex];
    for (int s = 0; s < 2; ++s)
        if (submitNid_[s] == item.nid) return;      // lua：同一件不重复占两格
    for (int s = 0; s < 2; ++s)
    {
        if (submitNid_[s].empty())
        {
            submitNid_[s] = item.nid;
            submitName_[s] = item.name;
            Log("[FORGE] 提交格%d ← %s(%s)\n", s + 1, item.name.c_str(), item.nid.c_str());
            RefreshPreview();
            return;
        }
    }
}

void ForgeWindow::RemoveSubmit(int slot)
{
    if (slot < 0 || slot >= 2) return;
    submitNid_[slot].clear();
    submitName_[slot].clear();
    RefreshPreview();
}

void ForgeWindow::RefreshPreview()
{
    preview_ = ForgeStore::Preview();
    const bool both = !submitNid_[0].empty() && !submitNid_[1].empty();
    if (!both)
    {
        if (submitBtn_) submitBtn_->SetEnabled(false);
        return;
    }
    if (!role_)
    {
        if (submitBtn_) submitBtn_->SetEnabled(false);
        return;
    }
    if (craftMode_)
        preview_ = CraftStore::Inspect(kind_, role_->DBNum("id"), submitNid_[0], submitNid_[1]);
    else
        preview_ = ForgeStore::Inspect(role_->DBNum("id"), submitNid_[0], submitNid_[1]);
    // lua 提交网格:获取数据 → 角色_提交xx材料；不合格直接提示，不点亮确定
    if (!preview_.error.empty() && OnToast) OnToast(preview_.error);
    if (submitBtn_) submitBtn_->SetEnabled(preview_.ok);
}

void ForgeWindow::DoSubmit()
{
    if (!role_ || !preview_.ok) return;
    std::string newName;
    long long left = 0;
    std::string err;
    if (craftMode_)
        err = CraftStore::Execute(kind_, *role_, role_->DBNum("id"),
                                  submitNid_[0], submitNid_[1], &newName, &left);
    else
        err = ForgeStore::Execute(*role_, role_->DBNum("id"),
                                  submitNid_[0], submitNid_[1], &newName, &left);
    if (!err.empty())
    {
        // lua 失败只返回提示窗口字符串，提交格保持原样
        if (OnToast) OnToast(err);
        return;
    }
    if (OnToast)
    {
        if (!craftMode_)
            OnToast("#Y你获得了#R" + newName);   // lua return { 银子, '#Y你获得了#R'..名称 }
        else if (kind_ == CraftStore::Kind::GEM_INLAY)
            OnToast("#G镶嵌成功");
        else
            OnToast("我帮你炼出了" + newName + "。");
    }
    submitNid_[0].clear();
    submitNid_[1].clear();
    submitName_[0].clear();
    submitName_[1].clear();
    preview_ = ForgeStore::Preview();
    if (submitBtn_) submitBtn_->SetEnabled(false);
    ReloadBag();
    silver_ = craftMode_ ? CraftStore::Silver(*role_) : ForgeStore::Silver(*role_);
    if (OnBagChanged) OnBagChanged();
}

// ---------------------------------------------------------------------------
//  绘制
// ---------------------------------------------------------------------------
void ForgeWindow::Render()
{
    if (!IsOpen() || !renderer_) return;
    DrawPanel();
    DrawSlots();
    DrawTexts();
    DrawBagGrid();
    if (closeBtn_) closeBtn_->Render();
    DrawTooltip(hoverBag_);
}

void ForgeWindow::DrawPanel()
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
    TextRender::Get().DrawIn(TitleText(), SDL_Rect{ windowX, windowY + 7, kW, 18 }, st);
}

void ForgeWindow::DrawSlots()
{
    SDL_Texture* title = FrameTex(titleBar_);
    SDL_Texture* cell = FrameTex(cellBg_);
    for (int s = 0; s < 2; ++s)
    {
        const int x = windowX + kSlotX[s];
        if (title) Stretch(renderer_, title, x, windowY + 33, 60, 17);
        else
        {
            UiDraw::Fill(renderer_, x, windowY + 33, 60, 17, 70, 52, 32, 220);
            UiDraw::Frame(renderer_, x, windowY + 33, 60, 17, 170, 145, 95);
        }
        if (cell)
        {
            SDL_Rect r{ x, windowY + kSlotY, kSlotSize, kSlotSize };
            UiDraw::Blit(renderer_, cell, nullptr, &r);
        }
        else
        {
            UiDraw::Fill(renderer_, x, windowY + kSlotY, kSlotSize, kSlotSize, 40, 30, 20, 220);
            UiDraw::Frame(renderer_, x, windowY + kSlotY, kSlotSize, kSlotSize, 140, 115, 80);
        }

        if (submitName_[s].empty()) continue;
        const ItemDef* ed = ItemByName(submitName_[s].c_str());
        SDL_Texture* icon = ed ? IconTexture(ed->id) : nullptr;
        if (icon)
        {
            SDL_Rect r{ x + 5, windowY + kSlotY + 5, kSlotSize - 10, kSlotSize - 10 };
            UiDraw::Blit(renderer_, icon, nullptr, &r);
        }
        else
        {
            TextStyle tx;
            tx.size = 11;
            tx.align = TextAlign::Center;
            tx.color = SDL_Color{ 235, 225, 190, 255 };
            TextRender::Get().DrawIn(submitName_[s],
                SDL_Rect{ x + 1, windowY + kSlotY, kSlotSize - 2, kSlotSize }, tx);
        }
    }
}

void ForgeWindow::DrawTexts()
{
    // 两个格子标题上的“物品”
    TextStyle st;
    st.size = 12;
    st.align = TextAlign::Center;
    st.color = SDL_Color{ 220, 200, 150, 255 };
    TextRender::Get().DrawIn(SlotText(0), SDL_Rect{ windowX + kSlotX[0], windowY + 33, 60, 17 }, st);
    TextRender::Get().DrawIn(SlotText(1), SDL_Rect{ windowX + kSlotX[1], windowY + 33, 60, 17 }, st);

    // 消耗 / 银子输入框（lua 多行文本框，只做展示）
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
    TextRender::Get().DrawIn(SilverText(silver_),
                             SDL_Rect{ silverBox.x, silverBox.y, silverBox.w, silverBox.h }, st);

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
        UiDraw::Fill(renderer_, windowX + 276, windowY + 141, 60, 24, 92, 68, 42, 230);
        UiDraw::Frame(renderer_, windowX + 276, windowY + 141, 60, 24, 200, 170, 110);
        st.align = TextAlign::Center;
        st.color = SDL_Color{ 255, 235, 170, 255 };
        TextRender::Get().DrawIn(ButtonText(), SDL_Rect{ windowX + 276, windowY + 141, 60, 24 }, st);
    }

    // 页号（lua 窗口没有物品栏按钮，这里只加一个 1/4 提示，滚轮翻页）
    st.size = 11;
    st.align = TextAlign::Right;
    st.color = SDL_Color{ 190, 175, 140, 255 };
    char pg[32];
    snprintf(pg, sizeof pg, "%d/%d", page_, PageCount());
    TextRender::Get().Draw(pg, windowX + 322, windowY + 392, st);
}

void ForgeWindow::DrawBagGrid()
{
    if (bag_.empty() && role_) ReloadBag();
    SDL_Texture* cell = FrameTex(cellBg_);
    for (int i = 0; i < 24; ++i)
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
                          windowX + kBagX, windowY + kBagY, 305, 203, 5);

    for (int c = 0; c < 24; ++c)
    {
        const int bi = cellBag_[c];
        if (bi < 0 || bi >= (int)bag_.size()) continue;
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
        // 已提交到左侧两格 → 变暗，与 lua 里重复提交直接 return 的观感一致
        for (int s = 0; s < 2; ++s)
            if (!submitNid_[s].empty() && submitNid_[s] == item.nid)
                UiDraw::Fill(renderer_, x + 1, y + 1, w - 2, h - 2, 0, 0, 0, 90);
    }
}

SDL_Texture* ForgeWindow::FrameTex(Was& w)
{
    const WasFrame* f = w.GetFrame(0);
    return f ? f->tex : nullptr;
}

SDL_Texture* ForgeWindow::IconTexture(int itemId)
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
        Log("[FORGE] 图标缺失: %s\n", rel.c_str());
        return nullptr;
    }
    icons_[itemId] = img;
    return img->AcquireTexture(renderer_);
}

void ForgeWindow::DrawTooltip(int bagIndex)
{
    if (!tipLoaded_ || bagIndex < 0 || bagIndex >= (int)bag_.size()) return;
    const DbItem& item = bag_[bagIndex];
    const ItemDef* ed = ItemByName(item.name.c_str());
    std::string desc = ed ? ed->desc : "";
    std::string attr = ItemTip::BuildEquipDescText(item.data);
    const int iconId = ed ? ed->id : 0;
    int cellIndex = -1;
    for (int c = 0; c < 24; ++c)
        if (cellBag_[c] == bagIndex) { cellIndex = c; break; }
    if (cellIndex < 0) return;
    const int mx = windowX + kBagX + (cellIndex % 6) * kStep + 30;
    const int my = windowY + kBagY + (cellIndex / 6) * kStep + 20;
    ItemTip::Draw(renderer_, tipWas_, item.name, desc, attr, iconId,
                  mx, my, screenW_, screenH_,
                  [this](int id) { return IconTexture(id); });
}

// ---------------------------------------------------------------------------
//  几何 / 事件
// ---------------------------------------------------------------------------
bool ForgeWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kW && my >= windowY && my < windowY + kH;
}

bool ForgeWindow::IsDragArea(int mx, int my) const
{
    // 全窗空白可拖（lua 窗口口径）；格子/按钮/输入框会认领按下
    return IsInWindow(mx, my);
}

void ForgeWindow::BagCellRect(int cell, int* x, int* y, int* w, int* h) const
{
    *x = windowX + kBagX + (cell % 6) * kStep;
    *y = windowY + kBagY + (cell / 6) * kStep;
    *w = kCellSize;
    *h = kCellSize;
}

void ForgeWindow::SubmitRect(int slot, int* x, int* y, int* w, int* h) const
{
    *x = windowX + kSlotX[slot];
    *y = windowY + kSlotY;
    *w = kSlotSize;
    *h = kSlotSize;
}

int ForgeWindow::BagCellAt(int mx, int my) const
{
    for (int i = 0; i < 24; ++i)
    {
        int x, y, w, h;
        BagCellRect(i, &x, &y, &w, &h);
        if (mx >= x && mx < x + w && my >= y && my < y + h) return i;
    }
    return -1;
}

int ForgeWindow::SubmitSlotAt(int mx, int my) const
{
    for (int s = 0; s < 2; ++s)
    {
        int x, y, w, h;
        SubmitRect(s, &x, &y, &w, &h);
        if (mx >= x && mx < x + w && my >= y && my < y + h) return s;
    }
    return -1;
}

bool ForgeWindow::HandleEvent(const SDL_Event& e)
{
    if (!IsOpen()) return false;

    const bool mouseBtn = (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP);

    // 关闭/确定按钮必须先于基类吃事件：关闭按钮在窗口顶部（y+1），正好落在基类 30px 拖动区里，
    // 若先走 UIWindow::HandleEvent，按下会被当成拖动吞掉，按钮永远收不到点击 → 窗口关不掉。
    if (mouseBtn && IsInWindow(e.button.x, e.button.y))
    {
        if (closeBtn_ && closeBtn_->HandleEventAt(e, e.button.x, e.button.y))
        {
            if (e.type == SDL_MOUSEBUTTONDOWN) Activate();
            return true;
        }
        if (submitBtn_ && submitBtn_->HandleEventAt(e, e.button.x, e.button.y))
        {
            if (e.type == SDL_MOUSEBUTTONDOWN) Activate();
            return true;
        }
    }

    // lua 装备打造.lua：
    //   提交网格:右键弹起 → 清掉该格
    //   道具网格:右键弹起 → 把物品镜像到第一个空提交格
    //   其余空白处右键 → 关窗（大话通用的右键关窗，原来这里无条件 return true 把关窗也吞了）
    if (mouseBtn && e.button.button == SDL_BUTTON_RIGHT)
    {
        if (!IsInWindow(e.button.x, e.button.y)) return false;
        if (e.type == SDL_MOUSEBUTTONDOWN) { Activate(); return true; }
        const int sub = SubmitSlotAt(e.button.x, e.button.y);
        if (sub >= 0) { if (!submitNid_[sub].empty()) RemoveSubmit(sub); return true; }
        const int bag = BagCellAt(e.button.x, e.button.y);
        if (bag >= 0 && cellBag_[bag] >= 0) { AddBagItem(cellBag_[bag]); return true; }
        Close();
        return true;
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
            const int bag = BagCellAt(e.button.x, e.button.y);
            if (bag >= 0) { AddBagItem(cellBag_[bag]); return true; }
            const int sub = SubmitSlotAt(e.button.x, e.button.y);
            if (sub >= 0 && !submitNid_[sub].empty()) { return true; }
        }
        if (e.type == SDL_MOUSEBUTTONDOWN) KeepPendingDrag();   // 空白处：按下就能拖窗
        return IsInWindow(e.button.x, e.button.y);
    }

    return false;
}
