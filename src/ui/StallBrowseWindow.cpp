#include "ui/StallBrowseWindow.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "ui/RichText.h"
#include "ui/TextBox.h"
#include "ui/TextRender.h"
#include "ui/UiDraw.h"
#include "InputScale.h"
#include "core/DatabaseInit.hpp"
#include "core/ItemLibrary.hpp"
#include "core/ShopLibrary.hpp"
#include "core/StallStore.hpp"
#include "res/Image.h"
#include "utils.hpp"

namespace
{
const int kW = 391, kH = 516;
const int kRecX = 392, kRecY = 9, kRecW = 271, kRecH = 450;
const SDL_Color kGold{ 187, 165, 75, 255 };
const SDL_Color kWhite{ 255, 255, 255, 255 };
const SDL_Color kText{ 240, 230, 190, 255 };

bool LoadWas(Was& w, SDL_Renderer* r, const char* rel)
{
    return w.Load(r, ResDataPathGbk(rel).c_str());
}

std::string MoneyMarkup(long long v)
{
    const SDL_Color c = ShopMoneyColor(v);
    char pre[16];
    std::snprintf(pre, sizeof pre, "#c%02x%02x%02x", c.r, c.g, c.b);
    return std::string(pre) + ShopFormatMoney(v);
}

long long ParseNum(const std::string& s)
{
    return s.empty() ? 0 : std::atoll(s.c_str());
}

void Label(const char* text, int x, int y, int w, int h, SDL_Color c = kGold, int size = 14, bool center = true)
{
    TextStyle st;
    st.size = size;
    st.color = c;
    if (center)
    {
        st.align = TextAlign::Center;
        TextRender::Get().DrawIn(text, SDL_Rect{ x, y, w, h }, st);
    }
    else TextRender::Get().Draw(text, x, y, st);
}
} // namespace

StallBrowseWindow::StallBrowseWindow() = default;

StallBrowseWindow::~StallBrowseWindow()
{
    delete adText_;
    delete recordText_;
    delete tipText_;
    // itemIcons_/faces_/summonFaces_ 由 unique_ptr 自动 delete，不能再调 Release()（会二次 delete）
}

bool StallBrowseWindow::Init(SDL_Renderer* r, int screenW, int screenH)
{
    renderer_ = r;
    screenW_ = screenW;
    screenH_ = screenH;
    LoadAssets();
    qtyBox_.reset(new TextBox(TextRender::Get().Font(14), kWhite, 49, 14));
    qtyBox_->SetDigitsOnly(true);
    qtyBox_->SetMaxLength(4);
    adText_ = new RichText();
    adText_->SetRenderer(r);
    adText_->SetFont(14, false);
    adText_->SetWidth(242);
    adText_->SetLineSpacing(2);
    recordText_ = new RichText();
    recordText_->SetRenderer(r);
    recordText_->SetFont(14, false);
    recordText_->SetWidth(244);
    recordText_->SetLineSpacing(2);
    tipText_ = new RichText();
    tipText_->SetRenderer(r);
    tipText_->SetFont(13, false);
    tipText_->SetWidth(240);
    tipText_->SetText("#Y #71此广告为摊主填写，谨防受骗");
    CenterOn(screenW, screenH);
    return true;
}

void StallBrowseWindow::LoadAssets()
{
    if (!renderer_ || assetsLoaded_) return;
    LoadWas(panelBase_, renderer_, "gires4/经典红木/窗口底图/普通界面底.tcp");
    LoadWas(panelFlower_, renderer_, "gires4/经典红木/窗口底图/普通界面花.tcp");
    LoadWas(closeWas_, renderer_, "gires4/经典红木/窗口底图/关闭按钮.tcp");
    closeLoaded_ = closeWas_.GetFrame(0) != nullptr;
    LoadWas(smallTabWas_, renderer_, "gires4/经典红木/元件按钮/小标签.tcp");
    LoadWas(cellWas_, renderer_, "gires4/经典红木/元件按钮/物品栏-格子.tcp");
    LoadWas(boxWas_, renderer_, "gires4/经典红木/元件按钮/多行文本框.tcp");
    LoadWas(titleWas_, renderer_, "gires4/经典红木/元件按钮/列表框标题.tcp");
    LoadWas(tabBarWas_, renderer_, "gires4/经典红木/元件按钮/标签栏底图.tcp");
    LoadWas(avatarFrameWas_, renderer_, "gires4/经典红木/其他/血条栏/头像框.tcp");
    LoadWas(expandWas_, renderer_, "gires4/经典红木/元件按钮/缩进_右.tcp");
    LoadWas(upWas_, renderer_, "gires4/经典红木/元件按钮/上键按钮.tcp");
    LoadWas(downWas_, renderer_, "gires4/经典红木/元件按钮/下键按钮.tcp");
    LoadWas(redBtnWas_, renderer_, "gires4/经典红木/元件按钮/按钮.tcp");
    LoadWas(friendBtnWas_, renderer_, "gires4/经典红木/元件按钮/中按钮.tcp");
    LoadWas(smallBtnWas_, renderer_, "gires4/经典红木/元件按钮/小按钮.tcp");
    LoadWas(selectFrame_, renderer_, "gires2/dialog/selectframe.tcp");
    LoadWas(highlightFrame_, renderer_, "gires2/dialog/high_light_frame.tcp");
    assetsLoaded_ = true;
}

void StallBrowseWindow::CenterOn(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    windowX = (screenW - 663) / 2;
    windowY = (screenH - 516) / 2;
    if (windowX < 0) windowX = 0;
    if (windowY < 0) windowY = 0;
    LayoutControls();
}

void StallBrowseWindow::LayoutControls()
{
    if (qtyBox_) qtyBox_->SetPosition(windowX + 23, windowY + 472);
    if (adText_) adText_->SetWidth(242);
    if (recordText_) recordText_->SetWidth(244);
    if (tipText_) tipText_->SetWidth(240);
}

void StallBrowseWindow::OnMove()
{
    LayoutControls();
}

void StallBrowseWindow::OpenWith(RoleInfo* seller, int screenW, int screenH)
{
    seller_ = seller;
    sellTab_ = getenv("GDXY2_STALLBROWSEBUY") ? false : true;
    recordVisible_ = true;
    itemPage_ = 0;
    summonPage_ = 0;
    selKind_ = 0;
    selIndex_ = -1;
    selObj_ = StallStore::SaleItem();
    selOrder_ = -1;
    sellable_.clear();
    sellableSel_ = -1;
    buyName_.clear();
    buyUnit_ = 0;
    sellUnit_ = 0;
    sellQty_ = 0;
    if (qtyBox_) qtyBox_->SetText("1");
    CenterOn(screenW, screenH);
    if (seller_ && qtyBox_)
    {
        int q = (int)seller_->DBNum("id");
        (void)q;
    }
    Reload();
    Open();
    Activate();
    Log("[STALLBROWSE] 打开查看购买 seller=%d\n", seller_ ? (int)seller_->DBNum("id") : 0);
}

void StallBrowseWindow::RefreshRecordText()
{
    std::string s;
    for (const auto& r : snap_.records)
    {
        char pid[64];
        long long v = r.player + 10000000LL;
        std::snprintf(pid, sizeof pid, "%lld", v);
        std::string xid(pid);
        if (xid.size() > 4) xid = xid.substr(0, xid.size() - 4) + "****";
        std::string line;
        if (r.type == 1)
            line = "#Y玩家#R" + xid + "#Y花费" + MoneyMarkup(r.total) + "#Y购买了#R" +
                   std::to_string(r.count) + "#Y个#G" + r.name;
        else
            line = "#Y店主以" + MoneyMarkup(r.total) + "#Y的价格收购了玩家#R" + xid +
                   "#Y的#R" + std::to_string(r.count) + "#Y个#G" + r.name;
        if (!s.empty()) s += "#r";
        s += line;
    }
    recordMarkup_ = s;
    if (recordText_) recordText_->SetText(s);
}

void StallBrowseWindow::Reload()
{
    if (!seller_) return;
    snap_ = StallStore::Browse(*seller_);   // lua 角色_摆摊查看出售/收购：只返回已标价上架的物品与召唤兽
    if (adText_) adText_->SetText(snap_.ad);
    RefreshRecordText();
    int ip = std::max(1, ((int)snap_.items.size() + 23) / 24);
    if (itemPage_ >= ip) itemPage_ = ip - 1;
    if (itemPage_ < 0) itemPage_ = 0;
    int sp = std::max(1, ((int)snap_.summons.size() + 5) / 6);
    if (summonPage_ >= sp) summonPage_ = sp - 1;
    if (summonPage_ < 0) summonPage_ = 0;
}

void StallBrowseWindow::SelectSale(int idx, bool summon)
{
    if (!seller_) return;
    int base = summon ? summonPage_ * 6 : itemPage_ * 24;
    const auto& list = summon ? snap_.summons : snap_.items;
    int i = base + idx;
    if (i < 0 || i >= (int)list.size()) return;
    selKind_ = summon ? 2 : 1;
    selIndex_ = summon ? -1 : idx;
    selObj_ = list[i];
    unitPrice_ = selObj_.price;
    if (summon)
    {
        qty_ = 1;
        if (qtyBox_) { qtyBox_->SetText("1"); qtyBox_->SetFocused(false); }
    }
    else
    {
        // lua：换选物品重置 1；同一物品再次点击数量 +1（不超过堆叠）
        if (qty_ <= 0 || qty_ >= selObj_.count) qty_ = 1;
        else qty_++;
        if (qtyBox_)
        {
            char b[16];
            std::snprintf(b, sizeof b, "%d", qty_);
            qtyBox_->SetText(b);
            qtyBox_->SetFocused(false);
        }
    }
}

void StallBrowseWindow::SelectBuyOrder(int idx)
{
    if (!seller_) return;
    if (idx < 0 || idx >= (int)snap_.buys.size()) return;
    selOrder_ = idx;
    buyName_ = snap_.buys[idx].name;
    buyUnit_ = snap_.buys[idx].unitPrice;
    sellable_ = StallStore::SellableItems(*seller_, buyName_);
    sellableSel_ = -1;
    sellUnit_ = 0;
    sellQty_ = 0;
    if (qtyBox_) { qtyBox_->SetText("1"); qtyBox_->SetFocused(false); }
}

void StallBrowseWindow::SelectSellable(int idx)
{
    if (idx < 0 || idx >= (int)sellable_.size()) return;
    sellableSel_ = idx;
    sellUnit_ = buyUnit_;
    sellQty_ = 1;
    if (qtyBox_) { qtyBox_->SetText("1"); qtyBox_->SetFocused(false); }
}

bool StallBrowseWindow::IsInWindow(int mx, int my) const
{
    if (!IsOpen()) return false;
    const int w = recordVisible_ ? 663 : 391;
    return mx >= windowX && mx < windowX + w && my >= windowY && my < windowY + kH;
}

bool StallBrowseWindow::IsDragArea(int mx, int my) const
{
    return IsInWindow(mx, my);
}

bool StallBrowseWindow::HandleEvent(const SDL_Event& e)
{
    if (!IsOpen()) return false;
    auto in = [&](int x, int y, int w, int h, int mx, int my) {
        return mx >= windowX + x && mx < windowX + x + w && my >= windowY + y && my < windowY + y + h;
    };
    // 数量输入框位置：出售页 (23,472,49,14)，收购页 (120,453,96,14)
    const int qx = sellTab_ ? 23 : 120;
    const int qy = sellTab_ ? 472 : 453;
    const int qw = sellTab_ ? 49 : 96;
    if (e.type == SDL_MOUSEBUTTONDOWN)
    {
        int mx = e.button.x, my = e.button.y;
        if (e.button.button == SDL_BUTTON_LEFT &&
            mx >= windowX + qx && mx < windowX + qx + qw && my >= windowY + qy && my < windowY + qy + 16)
        {
            qtyBox_->SetFocused(true);
            SDL_Event ev = e;
            ev.button.x = mx - (windowX + qx);
            ev.button.y = my - (windowY + qy);
            qtyBox_->HandleEvent(ev);
            return true;
        }
        TextBox::ClearActiveFocus();
        if (qtyBox_) qtyBox_->SetFocused(false);
        if (e.button.button != SDL_BUTTON_LEFT) return UIWindow::HandleEvent(e);

        if (closeLoaded_ && in(361, 5, 24, 24, mx, my)) { Close(); return true; }
        if (in(372, 220, 13, 37, mx, my)) { recordVisible_ = !recordVisible_; return true; }
        if (recordVisible_ && in(kRecX + 225, kRecY + 426, 40, 17, mx, my))
        {
            Reload();
            if (OnToast) OnToast("#Y已刷新");
            return true;
        }
        if (in(18, 90, 41, 25, mx, my)) { sellTab_ = true; Reload(); return true; }
        if (in(58, 90, 41, 25, mx, my)) { sellTab_ = false; Reload(); return true; }
        // 好友按钮（未实现社交，仅占位）
        if (in(288, 45, 86, 26, mx, my))
        {
            if (OnToast) OnToast("#Y单机版暂不支持添加好友");
            return true;
        }
        if (sellTab_)
        {
            if (in(20, 118, 306, 204, mx, my))
            {
                int col = (mx - (windowX + 20)) / 51;
                int row = (my - (windowY + 118)) / 51;
                if (col >= 0 && col < 6 && row >= 0 && row < 4) SelectSale(row * 6 + col, false);
                return true;
            }
            if (in(20, 351, 306, 51, mx, my))
            {
                int col = (mx - (windowX + 20)) / 51;
                if (col >= 0 && col < 6) SelectSale(col, true);
                return true;
            }
            if (in(356, 346, 28, 24, mx, my))
            {
                if (summonPage_ > 0) --summonPage_;
                return true;
            }
            if (in(356, 383, 28, 24, mx, my))
            {
                int pages = std::max(1, ((int)snap_.summons.size() + 5) / 6);
                if (summonPage_ + 1 < pages) ++summonPage_;
                return true;
            }
            if (in(315, 438, 50, 25, mx, my))
            {
                if (qtyBox_) qty_ = (int)ParseNum(qtyBox_->GetText());
                if (selKind_ != 0 && unitPrice_ > 0 && qty_ > 0)
                {
                    if (OnToast) OnToast("#R不能购买自己摊位上的物品");
                }
                return true;
            }
        }
        else
        {
            if (in(42, 153, 306, 102, mx, my))
            {
                int col = (mx - (windowX + 42)) / 51;
                int row = (my - (windowY + 153)) / 51;
                int idx = row * 6 + col;
                if (col >= 0 && col < 6 && row >= 0 && row < 2) SelectBuyOrder(idx);
                return true;
            }
            if (in(42, 301, 306, 51, mx, my))
            {
                int col = (mx - (windowX + 42)) / 51;
                if (col >= 0 && col < 6) SelectSellable(col);
                return true;
            }
            if (in(257, 448, 50, 25, mx, my))
            {
                if (qtyBox_) sellQty_ = ParseNum(qtyBox_->GetText());
                if (sellableSel_ >= 0 && sellQty_ > 0)
                {
                    int maxQ = sellable_[sellableSel_].count;
                    if (sellQty_ > maxQ) sellQty_ = maxQ;
                    if (OnToast) OnToast("#R不能向自己出售物品");
                }
                return true;
            }
        }
        // 空白处左键：交给基类做拖窗待命
        return UIWindow::HandleEvent(e);
    }
    if (e.type == SDL_MOUSEBUTTONUP)
    {
        if (qtyBox_ && qtyBox_->IsFocused())
        {
            // 传绝对坐标（TextBox bounds 为绝对）
            qtyBox_->HandleEvent(e);
            return true;
        }
    }
    if (e.type == SDL_MOUSEWHEEL && IsInWindow(e.wheel.mouseX, e.wheel.mouseY))
    {
        int mx = e.wheel.mouseX, my = e.wheel.mouseY;
        if (sellTab_)
        {
            if (in(20, 118, 306, 204, mx, my))
            {
                int pages = std::max(1, ((int)snap_.items.size() + 23) / 24);
                itemPage_ -= e.wheel.y;
                if (itemPage_ < 0) itemPage_ = 0;
                if (itemPage_ >= pages) itemPage_ = pages - 1;
                return true;
            }
            if (in(20, 351, 306, 51, mx, my))
            {
                int pages = std::max(1, ((int)snap_.summons.size() + 5) / 6);
                summonPage_ -= e.wheel.y;
                if (summonPage_ < 0) summonPage_ = 0;
                if (summonPage_ >= pages) summonPage_ = pages - 1;
                return true;
            }
        }
    }
    if ((e.type == SDL_KEYDOWN || e.type == SDL_TEXTINPUT) && qtyBox_ && qtyBox_->IsFocused())
    {
        if (qtyBox_->HandleEvent(e))
        {
            if (!sellTab_ && sellableSel_ >= 0)
            {
                long long v = ParseNum(qtyBox_->GetText());
                const long long maxQ = sellable_[sellableSel_].count;
                if (v > maxQ && maxQ > 0)
                {
                    char b[16];
                    std::snprintf(b, sizeof b, "%lld", maxQ);
                    qtyBox_->SetText(b);
                    v = maxQ;
                }
                sellQty_ = v;
            }
            else if (sellTab_ && selKind_ == 1 && selObj_.count > 0)
            {
                long long v = ParseNum(qtyBox_->GetText());
                if (v > selObj_.count)
                {
                    char b[16];
                    std::snprintf(b, sizeof b, "%d", selObj_.count);
                    qtyBox_->SetText(b);
                }
            }
            return true;
        }
    }
    // 基类处理：左键拖动窗口 / 松开结束拖动 / 右键关闭
    if (UIWindow::HandleEvent(e)) return true;
    if (e.type == SDL_MOUSEMOTION) return IsInWindow(e.motion.x, e.motion.y);
    return false;
}

SDL_Texture* StallBrowseWindow::FaceTex(int shape)
{
    if (shape <= 0) return nullptr;
    auto it = faces_.find(shape);
    if (it != faces_.end()) return it->second ? it->second->AcquireTexture(renderer_) : nullptr;
    char p[96];
    std::snprintf(p, sizeof p, "photo/face/%d.tga", shape);
    Image* img = Image::CreateFromFile(ResDataPathGbk(p).c_str());
    if (!img) { faces_[shape] = nullptr; return nullptr; }
    faces_[shape] = std::unique_ptr<Image>(img);
    return img->AcquireTexture(renderer_);
}

SDL_Texture* StallBrowseWindow::SummonTex(int shape)
{
    // 同摆摊盘点：用 Was 解码 tcp；缺失回落 pet.tca
    if (shape < 0 || (shape > 0 && summonMissing_[shape])) return nullptr;
    if (shape == 0 && summonMissing_[0]) return nullptr;
    auto it = summonFaces_.find(shape);
    if (it != summonFaces_.end())
        return (it->second && it->second->GetFrame(0)) ? it->second->GetFrame(0)->tex : nullptr;
    char p[128];
    if (shape > 0) std::snprintf(p, sizeof p, "gires3/button/召唤兽头像/%d.tcp", shape);
    else           std::snprintf(p, sizeof p, "gires/main/pet.tca");
    std::unique_ptr<Was> w(new Was());
    if (!w->Load(renderer_, ResDataPathGbk(p).c_str()) || !w->GetFrame(0))
    {
        summonMissing_[shape] = true;
        return nullptr;
    }
    SDL_Texture* tex = w->GetFrame(0)->tex;
    summonFaces_[shape] = std::move(w);
    return tex;
}

SDL_Texture* StallBrowseWindow::ItemTex(const std::string& name)
{
    const ItemDef* def = ItemByName(name.c_str());
    if (!def) return nullptr;
    auto it = itemIcons_.find(name);
    if (it != itemIcons_.end()) return it->second ? it->second->AcquireTexture(renderer_) : nullptr;
    const std::string rel = ItemIconRelPath(def->id);
    Image* img = rel.empty() ? nullptr : Image::CreateFromFile(ResDataPathGbk(rel.c_str()).c_str());
    if (!img) { itemIcons_[name] = nullptr; return nullptr; }
    itemIcons_[name] = std::unique_ptr<Image>(img);
    return img->AcquireTexture(renderer_);
}

void StallBrowseWindow::DrawClassic(const SDL_Texture* base, const SDL_Texture* flower, int x, int y, int w, int h, const char* title)
{
    if (flower)
    {
        SDL_Rect src{ 0, 0, std::min(w - 6, panelFlower_.GetWidth()), std::min(h - 3, panelFlower_.GetHeight()) };
        SDL_Rect dst{ x + 3, y, w - 6, h - 3 };
        UiDraw::Blit(renderer_, const_cast<SDL_Texture*>(flower), &src, &dst);
    }
    if (base)
        UiDraw::NineSliceTiled(renderer_, const_cast<SDL_Texture*>(base), panelBase_.GetWidth(), panelBase_.GetHeight(),
                               x, y, w, h, 110, 110, 50, 50, 45);
    else
    {
        UiDraw::Fill(renderer_, x, y, w, h, 42, 28, 18, 245);
        UiDraw::Frame(renderer_, x, y, w, h, 190, 160, 110);
    }
    if (title && *title)
    {
        TextStyle st;
        st.size = 16;
        st.bold = true;
        st.align = TextAlign::Center;
        st.color = kGold;
        TextRender::Get().DrawIn(title, SDL_Rect{ x, y + 7, w, 18 }, st);
    }
}

void StallBrowseWindow::DrawButton(int x, int y, int w, const char* text, bool enabled)
{
    // lua 自定义.lua:创建红木中按钮：按钮.tcp 先 拉伸(85,26)，再按 p1=p2=35 宽度拉伸；
    // 文字 F14→15 号加粗、颜色 (187,165,75)，居中偏移 y+6。
    SDL_Texture* btn = redBtnWas_.GetFrame(0) ? redBtnWas_.GetFrame(0)->tex : nullptr;
    if (btn)
    {
        const WasFrame* bf = redBtnWas_.GetFrame(0);
        UiDraw::StretchWidthHeight(renderer_, btn, bf->width, bf->height,
                                   windowX + x, windowY + y, w, 26, 35, 35);
    }
    else
    {
        UiDraw::Fill(renderer_, windowX + x, windowY + y, w, 26, 92, 68, 42, 230);
        UiDraw::Frame(renderer_, windowX + x, windowY + y, w, 26, 200, 170, 110);
    }
    TextStyle ts;
    ts.size = 15;
    ts.bold = true;
    ts.shadow = false;
    ts.color = enabled ? SDL_Color{ 187, 165, 75, 255 } : SDL_Color{ 130, 118, 96, 255 };
    int tw = 0, th = 0;
    TextRender::Get().Measure(text, 15, true, &tw, &th, false);
    TextRender::Get().Draw(text, windowX + x + (w - tw) / 2, windowY + y + 6, ts);
}

void StallBrowseWindow::DrawSmallTab(int x, int y, const char* text, bool on)
{
    SDL_Texture* tex = smallTabWas_.GetFrame(on ? 1 : 0) ? smallTabWas_.GetFrame(on ? 1 : 0)->tex : nullptr;
    const int drawY = y + (on ? 0 : 5);
    const int drawH = on ? 25 : 20;
    if (tex)
        UiDraw::NineSlice(renderer_, tex, smallTabWas_.GetWidth(), smallTabWas_.GetHeight(),
                          windowX + x, windowY + drawY, 41, drawH, 8);
    else
    {
        UiDraw::Fill(renderer_, windowX + x, windowY + drawY, 41, drawH, on ? 110 : 70, on ? 78 : 52, 40, 235);
        UiDraw::Frame(renderer_, windowX + x, windowY + drawY, 41, drawH, 190, 160, 110);
    }
    Label(text, windowX + x, windowY + drawY, 41, 25, kGold, 14, true);
}

void StallBrowseWindow::DrawCell(int x, int y, int w, int h)
{
    SDL_Texture* cell = cellWas_.GetFrame(0) ? cellWas_.GetFrame(0)->tex : nullptr;
    if (cell)
    {
        SDL_Rect src{ 0, 0, cellWas_.GetWidth(), cellWas_.GetHeight() };
        SDL_Rect dst{ windowX + x, windowY + y, w, h };
        UiDraw::Blit(renderer_, cell, &src, &dst);
    }
    else
    {
        UiDraw::Fill(renderer_, windowX + x, windowY + y, w, h, 40, 30, 20, 220);
        UiDraw::Frame(renderer_, windowX + x, windowY + y, w, h, 140, 115, 80);
    }
}

void StallBrowseWindow::DrawOverlay(Was& w, int x, int y)
{
    if (!w.GetFrame(0) || !w.GetFrame(0)->tex) return;
    const int fw = w.GetWidth(), fh = w.GetHeight();
    SDL_Rect src{ 0, 0, fw, fh };
    SDL_Rect dst{ windowX + x, windowY + y, fw, fh };
    UiDraw::Blit(renderer_, w.GetFrame(0)->tex, &src, &dst);
}

void StallBrowseWindow::DrawItemIcon(const std::string& name, int x, int y, int w, int h)
{
    SDL_Texture* t = ItemTex(name);
    if (t)
    {
        SDL_Rect dst{ windowX + x, windowY + y, w, h };
        UiDraw::Blit(renderer_, t, nullptr, &dst);
    }
    else
        Label(name.c_str(), windowX + x, windowY + y, w, h, kText, 10, true);
}

void StallBrowseWindow::DrawSummonFace(int shape, int x, int y, int w, int h)
{
    SDL_Texture* t = SummonTex(shape);
    if (!t) t = SummonTex(0);   // lua 回落 pet.tca
    if (t)
    {
        SDL_Rect dst{ windowX + x, windowY + y, w, h };
        UiDraw::Blit(renderer_, t, nullptr, &dst);
    }
    else Label("宝宝", windowX + x, windowY + y, w, h, kText, 11, true);
}

void StallBrowseWindow::DrawFace(int shape, int x, int y, int w, int h)
{
    SDL_Texture* t = FaceTex(shape);
    if (t)
    {
        SDL_Rect dst{ windowX + x, windowY + y, w, h };
        UiDraw::Blit(renderer_, t, nullptr, &dst);
    }
}

void StallBrowseWindow::DrawBox(TextBox* box, int x, int y)
{
    if (box) box->Draw(renderer_, windowX + x, windowY + y);
}

void StallBrowseWindow::DrawBase()
{
    SDL_Texture* base = panelBase_.GetFrame(0) ? panelBase_.GetFrame(0)->tex : nullptr;
    SDL_Texture* flower = panelFlower_.GetFrame(0) ? panelFlower_.GetFrame(0)->tex : nullptr;
    DrawClassic(base, flower, windowX, windowY, kW, kH, "查看购买");

    SDL_Texture* box = boxWas_.GetFrame(0) ? boxWas_.GetFrame(0)->tex : nullptr;
    if (box)
        UiDraw::NineSlice(renderer_, box, boxWas_.GetWidth(), boxWas_.GetHeight(),
                          windowX + 69, windowY + 46, 212, 20, 8);
    {
        TextStyle st;
        st.size = 14;
        st.color = kWhite;
        TextRender::Get().Draw(snap_.stallName.c_str(), windowX + 74, windowY + 50, st);
    }
    // 头像框 + 摊主头像
    SDL_Texture* av = avatarFrameWas_.GetFrame(0) ? avatarFrameWas_.GetFrame(0)->tex : nullptr;
    if (av)
        UiDraw::NineSlice(renderer_, av, avatarFrameWas_.GetWidth(), avatarFrameWas_.GetHeight(),
                          windowX + 19, windowY + 31, 46, 46, 10);
    else
        UiDraw::Frame(renderer_, windowX + 19, windowY + 31, 46, 46, 180, 150, 100);
    DrawFace(snap_.faceShape, 23, 35, 38, 38);
    // 添加好友 (288,45,86) —— lua 创建红木中按钮（按钮.tcp），不是中按钮.tcp
    DrawButton(288, 45, 86, "添加好友", true);

    if (closeLoaded_ && closeWas_.GetFrame(0))
    {
        SDL_Rect src{ 0, 0, closeWas_.GetWidth(), closeWas_.GetHeight() };
        SDL_Rect dst{ windowX + 361, windowY + 5, 24, 24 };
        UiDraw::Blit(renderer_, closeWas_.GetFrame(0)->tex, &src, &dst);
    }
    SDL_Texture* bar = tabBarWas_.GetFrame(0) ? tabBarWas_.GetFrame(0)->tex : nullptr;
    if (bar)
    {
        const WasFrame* bf = tabBarWas_.GetFrame(0);
        UiDraw::StretchWidth(renderer_, bar, bf->width, bf->height,
                             windowX + 15, windowY + 110, 360, 13, 13);
    }
    DrawSmallTab(18, 90, "出售", sellTab_);
    DrawSmallTab(58, 90, "收购", !sellTab_);
    SDL_Texture* ex = expandWas_.GetFrame(0) ? expandWas_.GetFrame(0)->tex : nullptr;
    if (ex)
    {
        const WasFrame* ef = expandWas_.GetFrame(0);
        SDL_Rect src{ 0, 0, ef->width, ef->height };
        SDL_Rect dst{ windowX + 372, windowY + 220, ef->width, ef->height };
        UiDraw::Blit(renderer_, ex, &src, &dst);
    }
    else Label(recordVisible_ ? ">" : "<", windowX + 372, windowY + 220, 13, 37, kGold, 14, true);
}

void StallBrowseWindow::DrawSellTab()
{
    SDL_Texture* box = boxWas_.GetFrame(0) ? boxWas_.GetFrame(0)->tex : nullptr;
    if (box)
    {
        for (int y : { 414, 440, 466 })
            UiDraw::NineSlice(renderer_, box, boxWas_.GetWidth(), boxWas_.GetHeight(),
                              windowX + 126, windowY + y, 162, 20, 5);
        UiDraw::NineSlice(renderer_, box, boxWas_.GetWidth(), boxWas_.GetHeight(),
                          windowX + 21, windowY + 470, 57, 20, 5);
    }
    // 道具网格 4x6
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 6; ++c)
            DrawCell(20 + c * 51, 118 + r * 51, 51, 51);
    int base = itemPage_ * 24;
    int mouseX = 0, mouseY = 0;
    inputs::Mouse(&mouseX, &mouseY);
    for (int i = 0; i < 24 && base + i < (int)snap_.items.size(); ++i)
    {
        const auto& it = snap_.items[base + i];
        int c = i % 6, r = i / 6;
        const int cx = windowX + 20 + c * 51, cy = windowY + 118 + r * 51;
        DrawItemIcon(it.name, 20 + c * 51 + 4, 118 + r * 51 + 4, 44, 44);
        if (it.count > 1)
        {
            char b[16];
            std::snprintf(b, sizeof b, "%d", it.count);
            Label(b, windowX + 20 + c * 51 + 28, windowY + 118 + r * 51 + 34, 22, 14, SDL_Color{255,245,180,255}, 11, false);
        }
        // lua 物品网格2:子前显示：选中 selectframe 在前、悬停 high_light_frame 在后
        if (selKind_ == 1 && selIndex_ == i) DrawOverlay(selectFrame_, 20 + c * 51, 118 + r * 51);
        if (mouseX >= cx && mouseX < cx + 51 && mouseY >= cy && mouseY < cy + 51)
            DrawOverlay(highlightFrame_, 20 + c * 51, 118 + r * 51);
    }
    // 召唤网格 1x6
    for (int c = 0; c < 6; ++c) DrawCell(20 + c * 51, 351, 50, 51);
    int sbase = summonPage_ * 6;
    for (int i = 0; i < 6 && sbase + i < (int)snap_.summons.size(); ++i)
    {
        const auto& s = snap_.summons[sbase + i];
        DrawSummonFace(s.originShape > 0 ? s.originShape : s.shape, 27 + i * 51, 356, 35, 35);
    }
    if (summonPage_ > 0 && upWas_.GetFrame(0))
    {
        SDL_Rect src{ 0, 0, upWas_.GetWidth(), upWas_.GetHeight() };
        SDL_Rect dst{ windowX + 358, windowY + 348, 20, 20 };
        UiDraw::Blit(renderer_, upWas_.GetFrame(0)->tex, &src, &dst);
    }
    else Label("▲", windowX + 358, windowY + 348, 20, 20, kGold, 12, true);
    if ((summonPage_ + 1) * 6 < (int)snap_.summons.size() && downWas_.GetFrame(0))
    {
        SDL_Rect src{ 0, 0, downWas_.GetWidth(), downWas_.GetHeight() };
        SDL_Rect dst{ windowX + 358, windowY + 385, 20, 20 };
        UiDraw::Blit(renderer_, downWas_.GetFrame(0)->tex, &src, &dst);
    }
    else Label("▼", windowX + 358, windowY + 385, 20, 20, kGold, 12, true);

    // 选中对象 (22,413)
    DrawCell(22, 413, 58, 55);
    if (selKind_ == 1) DrawItemIcon(selObj_.name, 26, 417, 50, 47);
    else if (selKind_ == 2)
        DrawSummonFace(selObj_.originShape > 0 ? selObj_.originShape : selObj_.shape, 29, 418, 44, 44);

    if (qtyBox_) qty_ = (int)ParseNum(qtyBox_->GetText());
    if (qty_ <= 0) qty_ = 1;
    if (selKind_ == 2) qty_ = 1;
    if (selKind_ == 1 && qty_ > selObj_.count && selObj_.count > 0) qty_ = selObj_.count;
    const long long total = unitPrice_ * (selKind_ == 0 ? 0 : qty_);
    Label(selKind_ == 0 ? "" : ShopFormatMoney(unitPrice_).c_str(), windowX + 129, windowY + 417, 156, 14,
          ShopMoneyColor(unitPrice_), 14, false);
    Label(selKind_ == 0 ? "" : ShopFormatMoney(total).c_str(), windowX + 129, windowY + 443, 156, 14,
          ShopMoneyColor(total), 14, false);
    Label(ShopFormatMoney(snap_.silver).c_str(), windowX + 129, windowY + 469, 156, 14,
          ShopMoneyColor(snap_.silver), 14, false);
    // 数量框 (23,472)
    if (qtyBox_)
    {
        if (sellTab_) DrawBox(qtyBox_.get(), 23, 472);
    }
    // 购买按钮 (315,438,50)
    DrawButton(315, 438, 50, "购买", selKind_ != 0);
}

void StallBrowseWindow::DrawBuyTab()
{
    SDL_Texture* box = boxWas_.GetFrame(0) ? boxWas_.GetFrame(0)->tex : nullptr;
    if (box)
    {
        UiDraw::NineSlice(renderer_, box, boxWas_.GetWidth(), boxWas_.GetHeight(), windowX + 172, windowY + 386, 162, 20, 5);
        UiDraw::NineSlice(renderer_, box, boxWas_.GetWidth(), boxWas_.GetHeight(), windowX + 172, windowY + 412, 162, 20, 5);
        UiDraw::NineSlice(renderer_, box, boxWas_.GetWidth(), boxWas_.GetHeight(), windowX + 117, windowY + 450, 102, 20, 5);
    }
    // 收购网格 2x6 @(42,153)
    for (int r = 0; r < 2; ++r)
        for (int c = 0; c < 6; ++c)
            DrawCell(42 + c * 51, 153 + r * 51, 50, 51);
    int mouseX = 0, mouseY = 0;
    inputs::Mouse(&mouseX, &mouseY);
    for (int i = 0; i < (int)snap_.buys.size() && i < 12; ++i)
    {
        int c = i % 6, r = i / 6;
        const auto& o = snap_.buys[i];
        const int cx = windowX + 42 + c * 51, cy = windowY + 153 + r * 51;
        DrawItemIcon(o.name, 42 + c * 51 + 3, 153 + r * 51 + 3, 44, 44);
        char b[24];
        std::snprintf(b, sizeof b, "%d", o.count);
        Label(b, windowX + 42 + c * 51 + 25, windowY + 153 + r * 51 + 34, 22, 14, SDL_Color{255,245,180,255}, 11, false);
        // lua 商店网格:子前显示：选中 selectframe 在前、悬停 high_light_frame 在后
        if (i == selOrder_) DrawOverlay(selectFrame_, 42 + c * 51, 153 + r * 51);
        if (mouseX >= cx && mouseX < cx + 50 && mouseY >= cy && mouseY < cy + 51)
            DrawOverlay(highlightFrame_, 42 + c * 51, 153 + r * 51);
    }
    // 可出售网格 1x6 @(42,301)
    for (int c = 0; c < 6; ++c) DrawCell(42 + c * 51, 301, 50, 51);
    for (int i = 0; i < (int)sellable_.size() && i < 6; ++i)
    {
        const int cx = windowX + 42 + i * 51, cy = windowY + 301;
        DrawItemIcon(sellable_[i].name, 46 + i * 51, 305, 42, 42);
        if (sellable_[i].count > 1)
        {
            char b[16];
            std::snprintf(b, sizeof b, "%d", sellable_[i].count);
            Label(b, windowX + 42 + i * 51 + 26, windowY + 301 + 34, 22, 14, SDL_Color{255,245,180,255}, 11, false);
        }
        if (i == sellableSel_) DrawOverlay(selectFrame_, 42 + i * 51, 301);
        if (mouseX >= cx && mouseX < cx + 50 && mouseY >= cy && mouseY < cy + 51)
            DrawOverlay(highlightFrame_, 42 + i * 51, 301);
    }
    // 选中对象 (64,380)
    DrawCell(64, 380, 58, 55);
    if (sellableSel_ >= 0 && sellableSel_ < (int)sellable_.size())
        DrawItemIcon(sellable_[sellableSel_].name, 68, 384, 50, 47);
    // 单价/总价 (175,389)/(175,415)
    if (sellableSel_ >= 0)
    {
        Label(ShopFormatMoney(sellUnit_).c_str(), windowX + 175, windowY + 389, 156, 14, ShopMoneyColor(sellUnit_), 14, false);
        long long q = qtyBox_ ? ParseNum(qtyBox_->GetText()) : sellQty_;
        if (q <= 0) q = 1;
        long long maxQ = sellable_[sellableSel_].count;
        if (maxQ > 0 && q > maxQ) q = maxQ;
        sellQty_ = q;
        const long long total = sellUnit_ * q;
        Label(ShopFormatMoney(total).c_str(), windowX + 175, windowY + 415, 156, 14, ShopMoneyColor(total), 14, false);
    }
    if (qtyBox_ && !sellTab_) DrawBox(qtyBox_.get(), 120, 453);
    DrawButton(257, 448, 50, "出售", sellableSel_ >= 0);
}

void StallBrowseWindow::DrawRecord()
{
    if (!recordVisible_) return;
    const int rx = windowX + kRecX, ry = windowY + kRecY;
    SDL_Texture* base = panelBase_.GetFrame(0) ? panelBase_.GetFrame(0)->tex : nullptr;
    SDL_Texture* flower = panelFlower_.GetFrame(0) ? panelFlower_.GetFrame(0)->tex : nullptr;
    DrawClassic(base, flower, rx, ry, kRecW, kRecH, "摊位信息");
    SDL_Texture* box = boxWas_.GetFrame(0) ? boxWas_.GetFrame(0)->tex : nullptr;
    if (box)
    {
        UiDraw::NineSlice(renderer_, box, boxWas_.GetWidth(), boxWas_.GetHeight(), rx + 1, ry, 269, 139, 5);
        UiDraw::NineSlice(renderer_, box, boxWas_.GetWidth(), boxWas_.GetHeight(), rx + 1, ry + 140, 269, 308, 5);
    }
    SDL_Texture* hdr = titleWas_.GetFrame(0) ? titleWas_.GetFrame(0)->tex : nullptr;
    if (hdr)
    {
        const WasFrame* tf = titleWas_.GetFrame(0);
        UiDraw::StretchWidth(renderer_, hdr, tf->width, tf->height, rx, ry, 271, 25, 25);
        UiDraw::StretchWidth(renderer_, hdr, tf->width, tf->height, rx, ry + 140, 271, 25, 25);
    }
    Label("摊位广告", rx + 104, ry + 1, 0, 0, kGold, 14, false);
    Label("交易记录", rx + 104, ry + 141, 0, 0, kGold, 14, false);
    if (adText_) adText_->Draw(renderer_, rx + 5, ry + 20);
    if (tipText_) tipText_->Draw(renderer_, rx + 5, ry + 310);
    if (recordText_) recordText_->Draw(renderer_, rx + 5, ry + 160);
    // 更新按钮 (225,426,40,17)
    SDL_Texture* sb = smallBtnWas_.GetFrame(0) ? smallBtnWas_.GetFrame(0)->tex : nullptr;
    if (sb)
        UiDraw::NineSlice(renderer_, sb, smallBtnWas_.GetWidth(), smallBtnWas_.GetHeight(), rx + 225, ry + 426, 40, 17, 8);
    else
        UiDraw::Fill(renderer_, rx + 225, ry + 426, 40, 17, 92, 68, 42, 230);
    Label("更新", rx + 225, ry + 426, 40, 17, kGold, 13, true);
}

void StallBrowseWindow::Render()
{
    if (!IsOpen() || !renderer_) return;
    DrawBase();
    if (sellTab_) DrawSellTab();
    else DrawBuyTab();
    DrawRecord();
}