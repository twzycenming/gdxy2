#include "ui/GiveWindow.h"

#include "ui/UiDraw.h"
#include "ui/TextRender.h"
#include "core/ItemLibrary.hpp"
#include "core/DatabaseInit.hpp"
#include "utils.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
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

GiveWindow::GiveWindow() = default;

GiveWindow::~GiveWindow()
{
    ClearIcons();
    qtyBox_.reset();
    silverBox_.reset();
    giveBtn_.reset();
    closeBtn_.reset();
    panelWas_.Destroy();
}

bool GiveWindow::Init(SDL_Renderer* r, const RoleInfo* role, int screenW, int screenH)
{
    r_ = r;
    role_ = role;
    screenW_ = screenW;
    screenH_ = screenH;

    std::vector<uint8_t> buf;
    if (!ReadLooseRes("gires2/0x0FE0F4C4.tcp", buf)) return false;
    if (!panelWas_.LoadFromMemory(r, buf.data(), buf.size())) return false;

    closeBtn_.reset(new MultiSelectButton());
    closeBtn_->Init(r, MultiSelectButton::Style::Button,
                    "gires4/经典红木/窗口底图/关闭按钮.tcp", "", "", 23, 23);
    closeBtn_->OnClick = [this]() { Close(); };

    // lua 创建红木中按钮('给予按钮',147,340,'给予',50)
    giveBtn_.reset(new MultiSelectButton());
    giveBtn_->Init(r, MultiSelectButton::Style::Button,
                   "gires4/经典红木/元件按钮/按钮.tcp", "给予", "", 50, 24);
    giveBtn_->OnClick = [this]()
    {
        const int qty = (selected_ >= 0) ? QtyValue() : 0;
        const long long silver = SilverValue();
        if (selected_ >= 0 && qty <= 0 && silver <= 0) return;

        const std::string talk = OnGive ? OnGive(targetName_, targetIsNpc_,
                                                selected_, qty, silver)
                                        : std::string();
        Log("[GIVE] 给予 %s 格子%d 数量%d 银两%lld 台词=%s\n",
            targetName_.c_str(), selected_, qty, silver, talk.c_str());

        Close();          // lua：给予:置可见(false) 在发 RPC 之前
    };

    TTF_Font* f = TextRender::Get().Font(14, false);
    qtyBox_.reset(new TextBox(f, SDL_Color{ 255, 255, 255, 255 }, 139, 15));
    qtyBox_->SetDigitsOnly(true);
    qtyBox_->SetMaxLength(9);
    qtyBox_->SetFocused(false);

    silverBox_.reset(new TextBox(f, SDL_Color{ 255, 255, 255, 255 }, 139, 15));
    silverBox_->SetDigitsOnly(true);
    silverBox_->SetMaxLength(12);
    silverBox_->SetFocused(false);

    for (int i = 0; i < 4; ++i)
    {
        tabBtn_[i].reset(new MultiSelectButton());
        if (!tabBtn_[i]->Init(r, MultiSelectButton::Style::Tab, "gires2/0x56F796BC.tcp"))
        {
            Log("[GIVE] 物品栏标签素材缺失：gires2/0x56F796BC.tcp\n");
            tabBtn_[i].reset();
            continue;
        }
        tabBtn_[i]->OnToggle = [this, i](bool on) {
            if (!on)
            {
                if (tabBtn_[i]) tabBtn_[i]->SetSelected(true, false);
                return;
            }
            SetPage(i + 1);
        };
    }

    const WasFrame* f0 = panelWas_.GetFrame(0);
    windowX = (screenW > 0 && f0) ? (screenW - f0->width) / 2 : 0;
    windowY = (screenH > 0 && f0) ? (screenH - f0->height) / 2 : 0;

    Layout();
    return true;
}

void GiveWindow::Layout()
{
    if (closeBtn_)
        closeBtn_->SetBounds(windowX + kPanelW - 26, windowY + 1, 23, 23);
    if (giveBtn_)
        giveBtn_->SetBounds(windowX + 147, windowY + 340, 50, 24);
    if (qtyBox_)    qtyBox_->SetPosition(windowX + 139, windowY + 272);
    if (silverBox_) silverBox_->SetPosition(windowX + 139, windowY + 306);
    LayoutTabs();
}

void GiveWindow::LayoutTabs()
{
    for (int i = 0; i < 4; ++i)
    {
        if (!tabBtn_[i]) continue;
        // lua 创建物品网格2：x+310, y+i*49-49（网格 19,44）
        tabBtn_[i]->SetBounds(windowX + 329, windowY + 44 + i * 49, 0, 0);
        tabBtn_[i]->SetVisible(i < PageCount());
        tabBtn_[i]->SetSelected(i == tabPage_ - 1, false);
    }
}

void GiveWindow::CenterOn(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    windowX = (screenW - kPanelW) / 2;
    windowY = (screenH - kPanelH) / 2;
    Layout();
}

void GiveWindow::ToggleFor(int screenW, int screenH, const std::string& name, bool isNpc)
{
    if (IsOpen())
    {
        Close();
        return;
    }
    screenW_ = screenW;
    screenH_ = screenH;
    SetTarget(name, isNpc);

    windowX = (screenW - kPanelW) / 2;
    windowY = (screenH - kPanelH) / 2;
    Layout();

    // lua 打开给予：清空输入、道具网格:打开()
    if (qtyBox_)    qtyBox_->Clear();
    if (silverBox_) silverBox_->Clear();
    selected_ = -1;
    hover_ = -1;
    Refresh();
    Open();
}

void GiveWindow::Refresh()
{
    slots_ = Inventory::Get().Slots();

    if (tabPage_ < 1) tabPage_ = 1;
    if (tabPage_ > PageCount()) tabPage_ = PageCount();
    RebuildCellMap();
    LayoutTabs();
}

int GiveWindow::PageCount() const
{
    if (!role_) return 1;
    long long reborn = role_->DBNum("转生");
    const long long dataReborn = role_->DataNumDefault("转生", 0);
    if (dataReborn > reborn) reborn = dataReborn;
    if (reborn < 0) reborn = 0;
    if (reborn > 3) reborn = 3;
    return (int)reborn + 1;
}

// 与 BagWindow 相同：数据库「位置」= 固定格，当前页只映射本页 24 格。
void GiveWindow::RebuildCellMap()
{
    cellSlots_.fill(-1);

    const int pageBase = (tabPage_ - 1) * 24;
    bool used[24] = {};
    for (int i = 0; i < (int)slots_.size(); ++i)
    {
        const int pos = slots_[i].pos;
        if (pos < pageBase + 1 || pos > pageBase + 24) continue;

        int cell = pos - pageBase - 1;
        if (cell < 0 || cell >= 24 || used[cell])
        {
            cell = -1;
            for (int c = 0; c < 24; ++c)
                if (!used[c]) { cell = c; break; }
        }
        if (cell >= 0)
        {
            used[cell] = true;
            cellSlots_[cell] = i;
        }
    }

    if (selected_ >= (int)slots_.size()) selected_ = -1;
    if (selected_ >= 0 &&
        std::find(cellSlots_.begin(), cellSlots_.end(), selected_) == cellSlots_.end())
        selected_ = -1;
    hover_ = -1;
}

void GiveWindow::SetPage(int page)
{
    const int pages = PageCount();
    if (page < 1) page = 1;
    if (page > pages) page = pages;
    tabPage_ = page;
    selected_ = -1;
    hover_ = -1;
    RebuildCellMap();
    LayoutTabs();
    Log("[GIVE] 切换物品栏 %d（每页 24 格，共 %d 页）\n", tabPage_, pages);
}

bool GiveWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kPanelW &&
           my >= windowY && my < windowY + kPanelH;
}

bool GiveWindow::IsDragArea(int mx, int my) const
{
    // 全窗空白可拖（lua 窗口口径）；格子/数量框/按钮会认领按下
    return IsInWindow(mx, my);
}

void GiveWindow::OnMove()
{
    Layout();
}

int GiveWindow::QtyValue() const
{
    if (!qtyBox_ || qtyBox_->GetText().empty()) return 0;
    return std::atoi(qtyBox_->GetText().c_str());
}

long long GiveWindow::SilverValue() const
{
    if (!silverBox_ || silverBox_->GetText().empty()) return 0;
    return std::atoll(silverBox_->GetText().c_str());
}

int GiveWindow::SlotAt(int mx, int my) const
{
    const int gx = windowX + kGridX, gy = windowY + kGridY;
    if (mx < gx || mx >= gx + kGridW || my < gy || my >= gy + kGridH) return -1;

    const int col = (mx - gx) / kCell;
    const int row = (my - gy) / kCell;
    const int cols = (kGridW + 1) / kCell;
    const int cell = row * cols + col;
    if (col < 0 || col >= cols || cell < 0 || cell >= 24) return -1;
    const int idx = cellSlots_[cell];
    if (idx < 0 || idx >= (int)slots_.size() || slots_[idx].count <= 0) return -1;
    return idx;
}

SDL_Texture* GiveWindow::IconTexture(int itemId)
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
        Log("[GIVE] 图标缺失: %s\n", rel.c_str());
        return nullptr;
    }
    icons_[itemId] = img;
    return img->AcquireTexture(r_);
}

void GiveWindow::ClearIcons()
{
    for (auto& kv : icons_) if (kv.second) kv.second->Release();
    icons_.clear();
    iconMissing_.clear();
}

void GiveWindow::DrawGrid()
{
    const int gx = windowX + kGridX, gy = windowY + kGridY;
    const int cols = (kGridW + 1) / kCell;

    for (int cellIndex = 0; cellIndex < 24; ++cellIndex)
    {
        const int idx = cellSlots_[cellIndex];
        const int col = cellIndex % cols, row = cellIndex / cols;
        const SDL_Rect cell{ gx + col * kCell, gy + row * kCell, 50, 50 };

        if (idx >= 0 && idx == selected_)
        {
            SDL_Rect hl{ cell.x - 1, cell.y - 1, cell.w + 2, cell.h + 2 };
            UiDraw::Fill(r_, hl.x, hl.y, hl.w, hl.h, 255, 230, 120, 60);
        }

        if (idx < 0 || idx >= (int)slots_.size() || slots_[idx].count <= 0) continue;

        SDL_Texture* tex = IconTexture(slots_[idx].itemId);
        if (tex)
        {
            const SDL_Rect dst{ cell.x + 2, cell.y + 2, 46, 46 };
            UiDraw::Blit(r_, tex, nullptr, &dst);
        }

        // 数量（右下角）
        TextStyle st;
        st.size = 12;
        st.bold = true;
        st.color = SDL_Color{ 255, 230, 120, 255 };
        st.align = TextAlign::Right;
        SDL_Rect numRect{ cell.x, cell.y + 34, 46, 14 };
        char num[16];
        snprintf(num, sizeof(num), "%d", slots_[idx].count);
        TextRender::Get().DrawIn(num, numRect, st);
    }
}

void GiveWindow::DrawTargetText()
{
    TextStyle st;
    st.size = 14;
    st.bold = true;
    st.color = SDL_Color{ 90, 240, 90, 255 };
    TextRender::Get().Draw(targetIsNpc_ ? "NPC:" : "玩家:", windowX + 20, windowY + 342, st);

    int w = TextRender::Get().Width(targetIsNpc_ ? "NPC:" : "玩家:", st.size, st.bold);
    st.color = SDL_Color{ 255, 230, 90, 255 };
    TextRender::Get().Draw(targetName_, windowX + 20 + w + 4, windowY + 342, st);
}

void GiveWindow::Render()
{
    if (!IsOpen() || !r_) return;

    const WasFrame* f0 = panelWas_.GetFrame(0);
    if (f0 && f0->tex)
    {
        const SDL_Rect dst{ windowX, windowY, f0->width, f0->height };
        UiDraw::Blit(r_, f0->tex, nullptr, &dst);
    }

    DrawGrid();

    for (int i = 0; i < 4; ++i)
        if (tabBtn_[i]) tabBtn_[i]->Render();

    if (qtyBox_)    qtyBox_->Draw(r_, windowX + 139, windowY + 272);
    if (silverBox_) silverBox_->Draw(r_, windowX + 139, windowY + 306);

    DrawTargetText();

    if (closeBtn_) closeBtn_->Render();
    if (giveBtn_)  giveBtn_->Render();
}

bool GiveWindow::HandleEvent(const SDL_Event& e)
{
    // 右侧物品栏标签：左键按下/弹起先交给单选按钮，避免页面切换落到网格上
    if (IsOpen() && (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP ||
                     e.type == SDL_MOUSEMOTION))
    {
        int tmx = (e.type == SDL_MOUSEMOTION) ? e.motion.x : e.button.x;
        int tmy = (e.type == SDL_MOUSEMOTION) ? e.motion.y : e.button.y;
        for (int i = 0; i < 4; ++i)
            if (tabBtn_[i] && tabBtn_[i]->HandleEventAt(e, tmx, tmy))
            {
                if (e.type != SDL_MOUSEMOTION) return true;
                break;
            }
    }

    // lua 道具网格:右键弹起 = 数量置满，不能落到窗口基类的"右键关窗"
    if (IsOpen() && e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_RIGHT)
    {
        Refresh();
        const int idx = SlotAt(e.button.x, e.button.y);
        if (idx >= 0 && idx < (int)slots_.size() && slots_[idx].count > 0)
        {
            selected_ = idx;
            qtyBox_->SetText(std::to_string(slots_[idx].count));
            return true;
        }
        return UIWindow::HandleEvent(e);
    }

    bool consumed = UIWindow::HandleEvent(e);
    if (!IsOpen()) return consumed;

    Refresh();   // 窗口开着时背包可能被别的操作改动（先刷新再判定）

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
    if (giveBtn_)  consumed |= giveBtn_->HandleEventAt(e, mx, my);

    // 输入框焦点：点中框才抢焦点（和主聊天框一样的口径）
    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT)
    {
        if (qtyBox_)    qtyBox_->SetFocused(mx >= windowX + 139 && mx < windowX + 278 &&
                                           my >= windowY + 272 && my < windowY + 287);
        if (silverBox_) silverBox_->SetFocused(mx >= windowX + 139 && mx < windowX + 278 &&
                                              my >= windowY + 306 && my < windowY + 321);
    }

    if (qtyBox_)    consumed |= qtyBox_->HandleEvent(e);
    if (silverBox_) consumed |= silverBox_->HandleEvent(e);

    if (e.type == SDL_MOUSEMOTION)
    {
        const int idx = SlotAt(mx, my);
        if (idx != hover_) hover_ = idx;
        return consumed;
    }

    // lua 道具网格:左键弹起 / 右键弹起
    if (e.type == SDL_MOUSEBUTTONDOWN &&
        (e.button.button == SDL_BUTTON_LEFT || e.button.button == SDL_BUTTON_RIGHT))
    {
        const int idx = SlotAt(mx, my);
        if (idx >= 0)
        {
            if (e.button.button == SDL_BUTTON_LEFT)
            {
                if (idx != selected_)
                {
                    selected_ = idx;
                    qtyBox_->SetText("1");
                }
                else
                {
                    int v = QtyValue() + 1;
                    if (v > slots_[idx].count) v = slots_[idx].count;
                    qtyBox_->SetText(std::to_string(v));
                }
                qtyBox_->SetMaxLength(9);
            }
            else
            {
                selected_ = idx;
                qtyBox_->SetText(std::to_string(slots_[idx].count));
            }
            return true;
        }

        if (e.button.button == SDL_BUTTON_LEFT && IsInWindow(mx, my))
        {
            KeepPendingDrag();   // 空白处：这一下照样能拖窗
            return true;         // 窗口内空白左键吃掉
        }
        // 右键空白 → 交回基类关窗（基类已处理）
    }

    return consumed;
}
