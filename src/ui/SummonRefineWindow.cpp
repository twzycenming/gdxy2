#include "ui/SummonRefineWindow.h"

#include "ui/UiDraw.h"
#include "ui/NoticeWindow.h"
#include "ui/TextRender.h"
#include "utils.hpp"
#include "core/ItemLibrary.hpp"
#include "core/ItemStore.hpp"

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
    st.size = 14;
    st.bold = true;
    st.color = SDL_Color{ 240, 230, 190, 255 };
    st.shadow = true;
    return st;
}

TextStyle ListStyle(bool selected)
{
    TextStyle st;
    st.size = 14;
    st.bold = false;
    st.color = selected ? SDL_Color{ 255, 235, 170, 255 }
                        : SDL_Color{ 245, 245, 245, 255 };
    st.shadow = true;
    return st;
}

// lua 炼妖.lua 的固定坐标
const int kListX = 21, kListY = 253, kListW = 114, kListH = 184;
const int kRowH = 20;
const int kGridX = 156, kGridY = 233;
const int kCell = 50, kPitch = 51, kCols = 6, kRows = 4;
const int kSubmitX = 216, kSubmitY = 65, kSubmitW = 56;
const int kRefineX = 220, kRefineY = 165, kRefineW = 50, kRefineH = 24;

} // namespace

SummonRefineWindow::SummonRefineWindow() = default;

SummonRefineWindow::~SummonRefineWindow()
{
    ClearIcons();
    closeBtn_.reset();
    refineBtn_.reset();
    panelWas_.Destroy();
}

void SummonRefineWindow::ClearIcons()
{
    for (auto& kv : icons_)
        if (kv.second) kv.second->Release();
    icons_.clear();
    iconMissing_.clear();
}

SDL_Texture* SummonRefineWindow::IconTexture(int itemId)
{
    if (itemId <= 0 || !r_) return nullptr;
    auto it = icons_.find(itemId);
    if (it != icons_.end())
        return it->second ? it->second->AcquireTexture(r_) : nullptr;
    if (iconMissing_.count(itemId)) return nullptr;

    const std::string rel = ItemIconRelPath(itemId);
    Image* img = Image::CreateFromFile(ResDataPathGbk(rel.c_str()).c_str());
    if (!img)
    {
        iconMissing_[itemId] = true;
        Log("[REFINE] 图标缺失: %s\n", rel.c_str());
        return nullptr;
    }
    icons_[itemId] = img;
    return img->AcquireTexture(r_);
}

bool SummonRefineWindow::Init(SDL_Renderer* r, int screenW, int screenH)
{
    r_ = r;
    screenW_ = screenW;
    screenH_ = screenH;
    if ((screenW_ <= 0 || screenH_ <= 0) && r)
        SDL_GetRendererOutputSize(r, &screenW_, &screenH_);

    if (!inited_)
    {
        std::vector<uint8_t> buf;
        if (ReadLooseRes("gires2/0x16829301.tcp", buf))
            panelWas_.LoadFromMemory(r, buf.data(), buf.size());
        if (!panelWas_.GetFrame(0))
            Log("[REFINE] 背景 gires2/0x16829301.tcp 缺失，使用纯色兜底\n");

        closeBtn_.reset(new MultiSelectButton());
        closeBtn_->Init(r, MultiSelectButton::Style::Button,
                        "gires4/经典红木/窗口底图/关闭按钮.tcp", "", "", 23, 23);
        closeBtn_->OnClick = [this]() { Close(); };

        refineBtn_.reset(new MultiSelectButton());
        refineBtn_->Init(r, MultiSelectButton::Style::Button,
                         "gires4/经典红木/元件按钮/按钮.tcp", "炼妖", "", kRefineW, kRefineH);
        refineBtn_->OnClick = [this]()
        {
            const SummonStore::Summon* s = Current();
            if (!s)
            {
                ShowToast("#Y请先选择召唤兽");
                return;
            }
            if (selectedSlot_ < 0)
            {
                ShowToast("#Y请先选择炼妖物品");
                return;
            }
            if (OnRefine) OnRefine(s->nid, selectedSlot_);
        };

        // 右侧 4 个物品栏标签：lua 道具网格2 自动带入 置物品栏数量；素材与角色背包一致
        tabBtn_.clear();
        for (int i = 0; i < 4; ++i)
        {
            std::unique_ptr<MultiSelectButton> tab(new MultiSelectButton());
            if (!tab->Init(r, MultiSelectButton::Style::Tab, "gires2/0x56F796BC.tcp"))
            {
                Log("[REFINE] 物品栏标签素材缺失：gires2/0x56F796BC.tcp\n");
                break;
            }
            tab->OnToggle = [this, i](bool on)
            {
                if (!on) return;
                SelectPage(i + 1);
                for (int k = 0; k < (int)tabBtn_.size(); ++k)
                    if (k != i && tabBtn_[k]) tabBtn_[k]->SetSelected(false, false);
            };
            tabBtn_.push_back(std::move(tab));
        }
        if (!tabBtn_.empty()) tabBtn_[0]->SetSelected(true, false);

        inited_ = true;
    }

    CenterOn(screenW_, screenH_);
    return true;
}

void SummonRefineWindow::CenterOn(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    windowX = (screenW_ - kPanelW) / 2;
    windowY = (screenH_ - kPanelH) / 2;
    if (windowX < 0) windowX = 0;
    if (windowY < 0) windowY = 0;
    Layout();
}

void SummonRefineWindow::Toggle(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    if (IsOpen())
    {
        Close();
        return;
    }
    Refresh();
    CenterOn(screenW, screenH);
    Open();
    Log("[REFINE] 打开炼妖窗 召唤=%d 只 物品页=%d 选中=%d\n",
        (int)list_.size(), tabPage_, selectedSlot_);
}

void SummonRefineWindow::Refresh()
{
    if (roleId_ <= 0) return;

    Inventory::Get().SetRole(roleId_);
    Inventory::Get().ReloadFromDb();
    slots_ = Inventory::Get().Slots();

    list_.clear();
    SummonStore::LoadAll(roleId_, list_);
    if (list_.empty())
    {
        selected_ = -1;
    }
    else
    {
        if (selected_ < 0 || selected_ >= (int)list_.size())
        {
            selected_ = 0;
            for (int i = 0; i < (int)list_.size(); ++i)
                if (list_[i].active) { selected_ = i; break; }
        }
    }
    if (tabPage_ < 1) tabPage_ = 1;
    if (tabPage_ > PageCount()) tabPage_ = PageCount();
    if (selectedSlot_ >= (int)slots_.size()) selectedSlot_ = -1;
    selectedLocal_ = (selectedSlot_ >= 0 &&
                      selectedSlot_ / 24 + 1 == tabPage_) ? selectedSlot_ % 24 : -1;
    Layout();
    EnsureAnim();
}

int SummonRefineWindow::PageCount() const
{
    const int maxSlots = Inventory::Get().MaxBagSlots();
    const int pages = (maxSlots + 23) / 24;
    return std::max(1, std::min(4, pages));
}

void SummonRefineWindow::SelectPage(int page)
{
    if (page < 1) page = 1;
    if (page > PageCount()) page = PageCount();
    tabPage_ = page;
    selectedLocal_ = (selectedSlot_ >= 0 && selectedSlot_ / 24 + 1 == tabPage_)
                         ? selectedSlot_ % 24 : -1;
    Layout();
    Log("[REFINE] 切换物品栏 %d（每页 24 格，共 %d 页）\n", tabPage_, PageCount());
}

void SummonRefineWindow::Layout()
{
    if (!inited_) return;

    if (closeBtn_) closeBtn_->SetBounds(windowX + kPanelW - 26, windowY + 1, 23, 23);
    if (refineBtn_) refineBtn_->SetBounds(windowX + kRefineX, windowY + kRefineY,
                                          kRefineW, kRefineH);

    for (int i = 0; i < (int)tabBtn_.size(); ++i)
    {
        if (!tabBtn_[i]) continue;
        tabBtn_[i]->SetBounds(windowX + 466, windowY + kGridY + i * 52, 0, 0);
        tabBtn_[i]->SetVisible(i + 1 <= PageCount());
    }
}

const SummonStore::Summon* SummonRefineWindow::Current() const
{
    if (selected_ < 0 || selected_ >= (int)list_.size()) return nullptr;
    return &list_[selected_];
}

void SummonRefineWindow::EnsureAnim()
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
        Log("[REFINE] 外形 %d 站立动画缺失\n", shape);
}

bool SummonRefineWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kPanelW &&
           my >= windowY && my < windowY + kPanelH;
}

bool SummonRefineWindow::IsDragArea(int mx, int my) const
{
    // 只让顶部标题区拖窗；列表/道具网格/按钮区交给窗口自己的点击逻辑
    return IsInWindow(mx, my) && my < windowY + 38;
}

void SummonRefineWindow::OnMove()
{
    Layout();
}

void SummonRefineWindow::Update()
{
    if (animLoaded_) anim_.Update();
}

void SummonRefineWindow::ShowToast(const std::string& text, int ms)
{
    // lua 窗口层:提示窗口(str)：屏幕中央公共提示弹窗（+ sound/addon/sysmsg.wav）。
    //   以前是在窗口底部画一行小字，跟 BagWindow 的口径不一致，这里统一走弹窗。
    (void)ms;
    toast_.clear();
    toastUntil_ = 0;
    if (text.empty()) return;
    NoticeWindow::Get().Add(text);
}

bool SummonRefineWindow::ListHit(int mx, int my, int* index) const
{
    if (mx < windowX + kListX || mx >= windowX + kListX + kListW) return false;
    if (my < windowY + kListY || my >= windowY + kListY + kListH) return false;
    const int row = (my - (windowY + kListY)) / kRowH;
    const int i = scroll_ + row;
    if (i < 0 || i >= (int)list_.size()) return false;
    if (index) *index = i;
    return true;
}

bool SummonRefineWindow::GridHit(int mx, int my, int* slot) const
{
    const int gx = windowX + kGridX;
    const int gy = windowY + kGridY;
    if (mx < gx || my < gy) return false;
    for (int r = 0; r < kRows; ++r)
    {
        for (int c = 0; c < kCols; ++c)
        {
            const int x = gx + c * kPitch;
            const int y = gy + r * kPitch;
            if (mx >= x && mx < x + kCell && my >= y && my < y + kCell)
            {
                if (slot) *slot = (tabPage_ - 1) * 24 + r * kCols + c;
                return true;
            }
        }
    }
    return false;
}

bool SummonRefineWindow::SubmitHit(int mx, int my) const
{
    return mx >= windowX + kSubmitX && mx < windowX + kSubmitX + kSubmitW &&
           my >= windowY + kSubmitY && my < windowY + kSubmitY + kSubmitW;
}

bool SummonRefineWindow::HandleEvent(const SDL_Event& e)
{
    if (!IsOpen()) return false;

    int mx = 0, my = 0;
    if (e.type == SDL_MOUSEMOTION) { mx = e.motion.x; my = e.motion.y; }
    else if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP)
    { mx = e.button.x; my = e.button.y; }
    else if (e.type == SDL_MOUSEWHEEL)
    {
        mx = 0; my = 0;
    }

    // 点进窗口先激活，避免第一次点按钮被 UIWindow 的“先激活”逻辑吃掉
    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT &&
        IsInWindow(mx, my))
        Activate();

    // 控件优先（按钮/标签）
    if (closeBtn_ && closeBtn_->HandleEventAt(e, mx, my)) return true;
    if (refineBtn_ && refineBtn_->HandleEventAt(e, mx, my)) return true;
    for (auto& tab : tabBtn_)
        if (tab && tab->HandleEventAt(e, mx, my)) return true;

    // 列表 / 道具格 / 提交格：按左键弹起处理，避免被 UIWindow 的拖动吞掉
    if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT)
    {
        int idx = -1;
        if (ListHit(mx, my, &idx))
        {
            selected_ = idx;
            EnsureAnim();
            return true;
        }
        int slot = -1;
        if (GridHit(mx, my, &slot))
        {
            if (slot >= 0 && slot < (int)slots_.size() && slots_[slot].count > 0)
            {
                selectedSlot_ = slot;
                selectedLocal_ = slot % 24;
            }
            else
            {
                selectedSlot_ = -1;
                selectedLocal_ = -1;
            }
            return true;
        }
        if (SubmitHit(mx, my))
        {
            selectedSlot_ = -1;
            selectedLocal_ = -1;
            return true;
        }
    }

    return UIWindow::HandleEvent(e);
}

void SummonRefineWindow::DrawList()
{
    UiDraw::Fill(r_, windowX + kListX, windowY + kListY, kListW, kListH,
                 20, 16, 12, 150);

    const int visible = kListH / kRowH;
    const int first = scroll_;
    const int last = std::min((int)list_.size(), first + visible);
    for (int i = first; i < last; ++i)
    {
        const int y = windowY + kListY + (i - first) * kRowH;
        if (i == selected_)
            UiDraw::Fill(r_, windowX + kListX, y, kListW, kRowH, 0, 0, 190, 90);

        std::string text = list_[i].name.empty() ? list_[i].originName : list_[i].name;
        if (list_[i].active) text = "(*) " + text;
        TextStyle st = ListStyle(i == selected_);
        SDL_Rect box{ windowX + kListX + 4, y, kListW - 8, kRowH };
        TextRender::Get().DrawIn(text, box, st);
    }

    if ((int)list_.size() > visible)
    {
        const int trackX = windowX + kListX + kListW - 4;
        UiDraw::Fill(r_, trackX, windowY + kListY, 3, kListH, 80, 60, 40, 180);
        const int thumbH = std::max(12, kListH * visible / (int)list_.size());
        const int maxScroll = std::max(1, (int)list_.size() - visible);
        const int thumbY = windowY + kListY + (kListH - thumbH) * scroll_ / maxScroll;
        UiDraw::Fill(r_, trackX, thumbY, 3, thumbH, 210, 175, 100, 230);
    }
}

void SummonRefineWindow::DrawGrid()
{
    const int base = (tabPage_ - 1) * 24;
    for (int r = 0; r < kRows; ++r)
    {
        for (int c = 0; c < kCols; ++c)
        {
            const int local = r * kCols + c;
            const int x = windowX + kGridX + c * kPitch;
            const int y = windowY + kGridY + r * kPitch;
            const int idx = base + local;
            const bool has = idx >= 0 && idx < (int)slots_.size() && slots_[idx].count > 0;
            if (local == selectedLocal_)
                UiDraw::Fill(r_, x, y, kCell, kCell, 110, 70, 30, 160);
            else
                UiDraw::Fill(r_, x, y, kCell, kCell, 25, 18, 12, has ? 180 : 80);
            UiDraw::Frame(r_, x, y, kCell, kCell, 120, 92, 55, 170);
            if (!has) continue;

            const InvSlot& s = slots_[idx];
            if (SDL_Texture* icon = IconTexture(s.itemId))
            {
                SDL_Rect dst{ x + 1, y + 1, kCell - 2, kCell - 2 };
                UiDraw::Blit(r_, icon, nullptr, &dst);
            }
            if (s.count > 1)
            {
                char buf[32];
                std::snprintf(buf, sizeof(buf), "%d", s.count);
                TextStyle st = ValueStyle();
                st.size = 12;
                SDL_Rect box{ x + 2, y + kCell - 18, kCell - 4, 16 };
                TextRender::Get().DrawIn(buf, box, st);
            }
        }
    }
    // 未使用的 4 个标签不可见，不画
    for (int i = 0; i < (int)tabBtn_.size(); ++i)
        if (tabBtn_[i]) tabBtn_[i]->SetVisible(i + 1 <= PageCount());
}

void SummonRefineWindow::DrawSubmit()
{
    const int x = windowX + kSubmitX;
    const int y = windowY + kSubmitY;
    UiDraw::Fill(r_, x, y, kSubmitW, kSubmitW, 25, 18, 12, 190);
    UiDraw::Frame(r_, x, y, kSubmitW, kSubmitW, 150, 120, 70, 210);

    if (selectedSlot_ < 0 || selectedSlot_ >= (int)slots_.size() ||
        slots_[selectedSlot_].count <= 0)
    {
        TextStyle st = ValueStyle();
        st.size = 16;
        SDL_Rect box{ x, y + 16, kSubmitW, 22 };
        TextRender::Get().DrawIn("?", box, st);
        return;
    }

    const InvSlot& s = slots_[selectedSlot_];
    if (SDL_Texture* icon = IconTexture(s.itemId))
    {
        SDL_Rect dst{ x + 3, y + 3, kSubmitW - 6, kSubmitW - 6 };
        UiDraw::Blit(r_, icon, nullptr, &dst);
    }
    if (s.count > 1)
    {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%d", s.count);
        TextStyle st = ValueStyle();
        st.size = 12;
        SDL_Rect box{ x + 2, y + kSubmitW - 18, kSubmitW - 4, 16 };
        TextRender::Get().DrawIn(buf, box, st);
    }
}

void SummonRefineWindow::Render()
{
    if (!IsOpen() || !r_) return;

    if (panelWas_.GetFrame(0))
    {
        panelWas_.Render(r_, windowX, windowY);
    }
    else
    {
        UiDraw::Fill(r_, windowX, windowY, kPanelW, kPanelH, 40, 30, 22, 240);
        UiDraw::Frame(r_, windowX, windowY, kPanelW, kPanelH, 200, 170, 120);
    }

    // 顶部说明与炼妖次数
    {
        TextStyle st = ValueStyle();
        st.size = 14;
        char buf[128];
        const int used = Current() ? (int)Current()->refine.size() : 0;
        const int limit = Current() ? (5 + Current()->reincarn * 3) : 5;
        std::snprintf(buf, sizeof(buf), "炼妖次数 %d/%d", used, limit);
        SDL_Rect box{ windowX + 20, windowY + 12, 240, 20 };
        TextRender::Get().DrawIn(buf, box, st);
    }

    if (animLoaded_)
        anim_.Render(r_, windowX + 100, windowY + 170);

    DrawList();
    DrawGrid();
    DrawSubmit();

    if (closeBtn_) closeBtn_->Render();
    if (refineBtn_) refineBtn_->Render();
    for (auto& tab : tabBtn_)
        if (tab) tab->Render();

    // 提示统一走公共弹窗（lua 窗口层:提示窗口），窗口内不再画底部小字
}
