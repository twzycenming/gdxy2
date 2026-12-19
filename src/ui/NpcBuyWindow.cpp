#include "ui/NpcBuyWindow.h"

#include "core/ItemLibrary.hpp"
#include "core/NeidanSkill.hpp"
#include "core/NpcShop.hpp"
#include "core/DatabaseInit.hpp"
#include "core/LuaValue.hpp"
#include "core/ShopLibrary.hpp"
#include "res/Image.h"
#include "ui/ItemTip.h"
#include "ui/MultiSelectButton.h"
#include "ui/UiDraw.h"
#include "ui/TextRender.h"
#include "ui/NoticeWindow.h"
#include "utils.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <cstdio>

namespace
{

bool ReadLooseRes(const char* rel, std::vector<uint8_t>& out)
{
    std::ifstream in(ResDataPathGbk(rel).c_str(), std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return !out.empty();
}

const int kGridX = 17, kGridY = 45, kCell = 50, kCols = 6, kRows = 4;

} // namespace

NpcBuyWindow::NpcBuyWindow() = default;

NpcBuyWindow::~NpcBuyWindow()
{
    closeBtn_.reset();
    buyBtn_.reset();
    ClearIcons();
    panelWas_.Destroy();
    selectWas_.Destroy();
    tipWas_.Destroy();
}

void NpcBuyWindow::ClearIcons()
{
    for (auto& kv : icons_)
        if (kv.second) kv.second->Release();
    icons_.clear();
    iconMissing_.clear();
}

bool NpcBuyWindow::Init(SDL_Renderer* r, int screenW, int screenH)
{
    r_ = r;
    screenW_ = screenW;
    screenH_ = screenH;

    std::vector<uint8_t> buf;
    if (!ReadLooseRes("gires2/0x39FDC699.tcp", buf)) return false;
    if (!panelWas_.LoadFromMemory(r, buf.data(), buf.size())) return false;

    // lua 创建商店网格：选中框 gires2/dialog/selectframe.tcp（52x52，画在格子左上 (x-1,y-1)）
    if (ReadLooseRes("gires2/dialog/selectframe.tcp", buf))
        selectWas_.LoadFromMemory(r, buf.data(), buf.size());

    // lua 物品提示底框 透明框_2.tcp
    if (ReadLooseRes("gires4/经典红木/元件按钮/透明框_2.tcp", buf))
        tipWas_.LoadFromMemory(r, buf.data(), buf.size());

    closeBtn_.reset(new MultiSelectButton());
    closeBtn_->Init(r, MultiSelectButton::Style::Button,
                    "gires4/经典红木/窗口底图/关闭按钮.tcp", "", "", 23, 23);
    closeBtn_->OnClick = [this]() { Close(); };

    buyBtn_.reset(new MultiSelectButton());
    buyBtn_->Init(r, MultiSelectButton::Style::Button,
                  "gires4/经典红木/元件按钮/按钮.tcp", "购买", "", 50, 24);
    buyBtn_->SetEnabled(false);
    buyBtn_->OnClick = [this]() {
        if (selected_ < 0 || qty_ <= 0) return;
        std::string msg;
        if (OnBuy && OnBuy(selected_, qty_, &msg))
        {
            if (!msg.empty()) ShowToast(msg);
            Close();
        }
        else
        {
            ShowToast(msg.empty() ? "#Y购买失败" : msg);
            RefreshMoney();
        }
    };

    windowX = (screenW > 0) ? (screenW - kPanelW) / 2 : 0;
    windowY = (screenH > 0) ? (screenH - kPanelH) / 2 : 0;
    Layout();
    return true;
}

void NpcBuyWindow::CenterOn(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    windowX = (screenW - kPanelW) / 2;
    windowY = (screenH - kPanelH) / 2;
    Layout();
}

void NpcBuyWindow::Layout()
{
    if (closeBtn_)
        closeBtn_->SetBounds(windowX + kPanelW - 26, windowY + 2, 23, 23);
    if (buyBtn_)
        buyBtn_->SetBounds(windowX + 165, windowY + 390, 50, 24);

    cellRects_.clear();
    for (int i = 0; i < kCols * kRows; ++i)
    {
        const int col = i % kCols, row = i / kCols;
        cellRects_.push_back(SDL_Rect{ windowX + kGridX + col * kCell,
                                       windowY + kGridY + row * kCell,
                                       kCell, kCell });
    }
}

bool NpcBuyWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kPanelW &&
           my >= windowY && my < windowY + kPanelH;
}

bool NpcBuyWindow::IsDragArea(int mx, int my) const
{
    // 全窗空白可拖（lua 窗口口径）；数量框/按钮会认领按下
    return IsInWindow(mx, my);
}

void NpcBuyWindow::OnMove()
{
    Layout();
}

void NpcBuyWindow::RebuildItems()
{
    items_.clear();
    selected_ = -1;
    qty_ = 0;
    buyBtn_->SetEnabled(false);

    const int n = NpcShop::Count(shop_);
    for (int i = 0; i < n && (int)items_.size() < kCols * kRows; ++i)
    {
        const NpcShopItemRecord* r = NpcShop::At(shop_, i);
        if (!r) continue;
        NpcBuyItem it;
        it.name = r->name;
        it.category = r->category;
        it.attr = r->attr ? r->attr : "";
        if (it.attr.empty())
        {
            // lua 长安饰品店.lua:55-67 取描述()：货架内丹自带 属性
            //   "#Y技能描述#r#Y技能等级：#G0#Y转#G1#Y级"（list 没写 等级/转生，默认 1 级 0 转）
            const char* sk = NpcShop::ShelfNeidanSkill(shop_, i);
            if (sk)
            {
                LuaValue d = LuaValue::Tab();
                d.Set(U("技能"), LuaValue::Str(sk));
                d.Set(U("等级"), LuaValue::Num(1));
                d.Set(U("转生"), LuaValue::Num(0));
                it.attr = NeidanSkill::ItemDescText(d);
            }
        }
        it.price = r->price;
        const ItemDef* def = ItemByName(r->name);
        it.itemId = def ? def->id : 0;
        items_.push_back(it);
    }
}

bool NpcBuyWindow::OpenShop(const std::string& shop, long long roleId, int screenW, int screenH)
{
    shop_ = shop;
    roleId_ = roleId;
    CenterOn(screenW, screenH);
    RebuildItems();
    RefreshMoney();
    toast_.clear();
    toastUntil_ = 0;
    Open();
    return !items_.empty();
}

void NpcBuyWindow::RefreshMoney()
{
    silver_ = NpcShop::SilverOf(roleId_);
}

void NpcBuyWindow::SelectCell(int cell)
{
    if (cell < 0 || cell >= (int)items_.size())
    {
        selected_ = -1;
        qty_ = 0;
        buyBtn_->SetEnabled(false);
        return;
    }
    if (selected_ == cell)
    {
        qty_++;                      // lua：再点同一件 → 数量+1
    }
    else
    {
        selected_ = cell;
        qty_ = 1;
    }
    buyBtn_->SetEnabled(true);
}

int NpcBuyWindow::CellAt(int mx, int my) const
{
    for (int i = 0; i < (int)cellRects_.size(); ++i)
    {
        const SDL_Rect& r = cellRects_[i];
        if (mx >= r.x && mx < r.x + r.w && my >= r.y && my < r.y + r.h)
            return (i < (int)items_.size()) ? i : -1;
    }
    return -1;
}

void NpcBuyWindow::DebugHoverCell(int idx)
{
    if (idx < 0 || idx >= (int)items_.size() || idx >= (int)cellRects_.size()) return;
    const SDL_Rect& c = cellRects_[idx];
    hover_ = idx;
    mouseX_ = c.x + c.w / 2;
    mouseY_ = c.y + c.h / 2;
    Log("[NPCSHOP] 自检悬停 格%d 名称=%s @ %d,%d\n",
        idx, items_[idx].name.c_str(), mouseX_, mouseY_);
}

SDL_Texture* NpcBuyWindow::IconTexture(int itemId)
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
        Log("[NPCSHOP] 图标缺失: %s\n", rel.c_str());
        return nullptr;
    }
    icons_[itemId] = img;
    return img->AcquireTexture(r_);
}

void NpcBuyWindow::ShowToast(const std::string& utf8, int ms)
{
    // lua 口径：窗口层:提示窗口(str) → 屏幕中央公共提示弹窗（+ sound/addon/sysmsg.wav）
    (void)ms;
    toast_.clear();
    toastUntil_ = 0;
    if (utf8.empty()) return;
    NoticeWindow::Get().Add(utf8);
}

void NpcBuyWindow::Render()
{
    if (!IsOpen() || !r_) return;

    const WasFrame* f0 = panelWas_.GetFrame(0);
    if (f0 && f0->tex)
    {
        const SDL_Rect dst{ windowX, windowY, f0->width, f0->height };
        UiDraw::Blit(r_, f0->tex, nullptr, &dst);
    }

    // 商品网格：格子 50x50，图标铺满；选中的格子画 selectframe（lua 前显示）
    for (int i = 0; i < (int)items_.size() && i < (int)cellRects_.size(); ++i)
    {
        const SDL_Rect& c = cellRects_[i];
        SDL_Rect clip{ c.x, c.y, c.w, c.h };
        SDL_RenderSetClipRect(r_, &clip);

        SDL_Texture* icon = IconTexture(items_[i].itemId);
        if (icon)
        {
            SDL_Rect ib{ c.x, c.y, c.w, c.h };
            UiDraw::Blit(r_, icon, nullptr, &ib);
        }
        else
        {
            UiDraw::Frame(r_, c.x, c.y, c.w, c.h, 120, 110, 90, 200);
        }
        SDL_RenderSetClipRect(r_, nullptr);
    }

    // 选中格子的框（lua 网格:子前显示 → selectframe:显示(x, y)）
    if (selected_ >= 0 && selected_ < (int)cellRects_.size())
    {
        const WasFrame* sf = selectWas_.GetFrame(0);
        if (sf && sf->tex)
        {
            const SDL_Rect& c = cellRects_[selected_];
            SDL_Rect sb{ c.x - 1, c.y - 1, sf->width, sf->height };
            UiDraw::Blit(r_, sf->tex, nullptr, &sb);
        }
    }

    // 底部四项（lua：价格/数量/总额/现金）
    TextStyle st;
    st.size = 15;
    st.bold = false;
    st.color = SDL_Color{ 230, 220, 190, 255 };
    st.align = TextAlign::Left;

    const int price = (selected_ >= 0 && selected_ < (int)items_.size()) ? items_[selected_].price : 0;
    char buf[64];
    snprintf(buf, sizeof(buf), "%d", price);
    TextRender::Get().DrawIn(buf, SDL_Rect{ windowX + 143, windowY + 272, 140, 16 }, st);

    snprintf(buf, sizeof(buf), "%d", qty_);
    TextRender::Get().DrawIn(buf, SDL_Rect{ windowX + 143, windowY + 298, 140, 16 }, st);

    const long long total = (long long)price * qty_;
    TextRender::Get().DrawIn(ShopFormatMoney(total),
                             SDL_Rect{ windowX + 143, windowY + 326, 140, 16 }, st);

    TextStyle cashC = st;
    cashC.color = ShopMoneyColor(silver_);
    TextRender::Get().DrawIn(ShopFormatMoney(silver_),
                             SDL_Rect{ windowX + 143, windowY + 353, 140, 16 }, cashC);

    // 提示统一走屏幕中央公共提示框（lua 窗口层:提示窗口），面板上不再画小字

    if (buyBtn_) buyBtn_->Render();
    if (closeBtn_) closeBtn_->Render();

    // 悬停提示（lua 界面\自定义.lua 创建商店网格:获得鼠标 → 物品提示(x+50, y+50, 物品)）
    // 显示 名称/描述/属性/图标，不是只显示名称+价格。
    if (hover_ >= 0 && hover_ < (int)items_.size() && hover_ < (int)cellRects_.size())
    {
        const NpcBuyItem& it = items_[hover_];
        const ItemDef* def = ItemByName(it.name.c_str());
        const std::string desc = (def && def->desc) ? def->desc : "";
        const SDL_Rect& cell = cellRects_[hover_];

        ItemTip::Draw(r_, tipWas_,
                      it.name, desc, it.attr,
                      it.itemId,
                      cell.x + 50, cell.y + 50,
                      screenW_, screenH_,
                      [this](int id) { return IconTexture(id); },
                      it.category);
    }
}

bool NpcBuyWindow::HandleEvent(const SDL_Event& e)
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
        mouseX_ = mx; mouseY_ = my;
        hover_ = CellAt(mx, my);
    }

    if (closeBtn_) consumed |= closeBtn_->HandleEventAt(e, mx, my);

    if (buyBtn_ && buyBtn_->Enabled())
        consumed |= buyBtn_->HandleEventAt(e, mx, my);

    if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT)
    {
        const int cell = CellAt(mx, my);
        if (cell >= 0)
        {
            SelectCell(cell);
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
