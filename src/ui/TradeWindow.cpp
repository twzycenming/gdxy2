#include "ui/TradeWindow.h"

#include "ui/UiDraw.h"
#include "TextRender.h"
#include "core/ItemLibrary.hpp"
#include "res/ResLoad.h"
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

const int kOfferSlots[10][2] = {
    { 103,   2 }, { 154,   2 },
    {   1,  53 }, {  52,  53 }, { 103,  53 }, { 154,  53 },
    {   1, 104 }, {  52, 104 }, { 103, 104 }, { 154, 104 },
};

const int kPeerSlots[10][2] = {
    {   1,   2 }, {  52,   2 },
    {   1,  53 }, {  52,  53 }, { 103,  53 }, { 154,  53 },
    {   1, 104 }, {  52, 104 }, { 103, 104 }, { 154, 104 },
};

std::string FormatSilver(long long v)
{
    std::string s = std::to_string(v);
    std::string out;
    int n = 0;
    for (int i = (int)s.size() - 1; i >= 0; --i)
    {
        out.push_back(s[i]);
        if (++n % 3 == 0 && i > 0) out.push_back(',');
    }
    std::reverse(out.begin(), out.end());
    return out;
}

bool SameOffer(const PlayerTrade::PeerOffer& a, const PlayerTrade::PeerOffer& b)
{
    if (a.silver != b.silver || a.locked != b.locked || a.confirmed != b.confirmed) return false;
    if (a.items.size() != b.items.size()) return false;
    for (size_t i = 0; i < a.items.size(); ++i)
        if (a.items[i].itemId != b.items[i].itemId ||
            a.items[i].count  != b.items[i].count  ||
            a.items[i].name   != b.items[i].name) return false;
    return true;
}

} // namespace

TradeWindow::TradeWindow() = default;

TradeWindow::~TradeWindow()
{
    ClearIcons();
    silverBox_.reset();
    okBtn_.reset();
    myConfirmBtn_.reset();
    peerConfirmBtn_.reset();
    closeBtn_.reset();
    panelWas_.Destroy();
}

bool TradeWindow::Init(SDL_Renderer* r, int screenW, int screenH)
{
    if (r_ && panelWas_.GetFrame(0)) return true;   // 已经初始化过

    r_ = r;
    screenW_ = screenW;
    screenH_ = screenH;

    std::vector<uint8_t> buf;
    const char* src = "";
    if (!ResLoadLooseFirst("ui/jiaoyi.tcp", buf, &src))
    {
        Log("[TRADE] 交易窗底图缺失：ui/jiaoyi.tcp\n");
        return false;
    }
    Log("[TRADE] 交易窗底图来自 %s（%d 字节）\n", src, (int)buf.size());
    if (!panelWas_.LoadFromMemory(r, buf.data(), buf.size()))
    {
        Log("[TRADE] 交易窗底图解析失败：ui/jiaoyi.tcp\n");
        return false;
    }

    closeBtn_.reset(new MultiSelectButton());
    closeBtn_->Init(r, MultiSelectButton::Style::Button,
                    "gires4/经典红木/窗口底图/关闭按钮.tcp", "", "", 23, 23);
    closeBtn_->OnClick = [this]() { Close(); };

    okBtn_.reset(new MultiSelectButton());
    okBtn_->Init(r, MultiSelectButton::Style::Button,
                 "gires4/经典红木/元件按钮/按钮.tcp", "确定", "", 50, 24);
    okBtn_->OnClick = [this]()
    {
        if (!locked_)
        {
            if (OnToast) OnToast("#Y请先点「确认」锁定物品和银两。");
            return;
        }
        std::string err;
        if (!PlayerTrade::ConfirmSettle(&err))
        {
            if (OnToast) OnToast("#Y" + err);
            return;
        }
        confirmed_ = true;
        Log("[TRADE] 我方确定，等待对方确定\n");
    };

    myConfirmBtn_.reset(new MultiSelectButton());
    myConfirmBtn_->Init(r, MultiSelectButton::Style::Checkbox, "ui/duoxuank.tcp");
    myConfirmBtn_->OnToggle = [this](bool on)
    {
        if (!on)
        {
            // lua：点过确认就不允许再取消（置禁止）
            if (locked_) myConfirmBtn_->SetSelected(true, false);
            return;
        }
        LockOffer();
    };

    peerConfirmBtn_.reset(new MultiSelectButton());
    peerConfirmBtn_->Init(r, MultiSelectButton::Style::Checkbox, "ui/duoxuank.tcp");
    peerConfirmBtn_->SetEnabled(false);

    TTF_Font* f = TextRender::Get().Font(14, false);
    silverBox_.reset(new TextBox(f, SDL_Color{ 255, 255, 255, 255 }, 117, 15));
    silverBox_->SetDigitsOnly(true);
    silverBox_->SetMaxLength(12);
    silverBox_->SetFocused(false);
    silverBox_->SetHintText("");

    return true;
}

void TradeWindow::Layout()
{
    if (closeBtn_)     closeBtn_->SetBounds(windowX + kPanelW - 39, windowY, 23, 23);
    if (okBtn_)        okBtn_->SetBounds(windowX + 175, windowY + 277, 50, 24);
    if (myConfirmBtn_) myConfirmBtn_->SetBounds(windowX + 142, windowY + 286, 0, 0);
    if (peerConfirmBtn_) peerConfirmBtn_->SetBounds(windowX + 477, windowY + 256, 0, 0);
    if (silverBox_)    silverBox_->SetPosition(windowX + 56, windowY + 268);
}

void TradeWindow::CenterOn(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    windowX = (screenW - kPanelW) / 2;
    windowY = (screenH - kPanelH) / 2;
    Layout();
}

bool TradeWindow::Begin(int screenW, int screenH, const PlayerTrade::Session& s,
                        const RoleInfo* role)
{
    if (!Init(r_, screenW, screenH))
    {
        Log("[TRADE] 交易窗初始化失败\n");
        return false;
    }
    role_ = role;
    session_ = s;
    myRid_ = (s.fromRid == PlayerTrade::LocalRid()) ? s.fromRid : s.toRid;

    locked_ = false;
    confirmed_ = false;
    offer_.clear();
    peer_ = PlayerTrade::PeerOffer();
    hoverBag_ = -1;
    hoverOffer_ = -1;

    if (silverBox_) { silverBox_->Clear(); silverBox_->SetFocused(false); }
    if (myConfirmBtn_) { myConfirmBtn_->SetSelected(false, false); myConfirmBtn_->SetEnabled(true); }
    if (okBtn_) okBtn_->SetEnabled(true);
    if (peerConfirmBtn_) peerConfirmBtn_->SetSelected(false, false);

    RefreshBag();

    CenterOn(screenW, screenH);
    Open();
    Activate();
    Log("[TRADE] 打开交易窗：%s <-> %s 会话=%s\n",
        s.fromName.c_str(), s.toName.c_str(), s.id.c_str());
    return true;
}

void TradeWindow::RefreshBag()
{
    slots_ = Inventory::Get().Slots();
    RebuildCellMap();
}

void TradeWindow::RebuildCellMap()
{
    cellSlots_.fill(-1);
    bool used[24] = {};
    for (int i = 0; i < (int)slots_.size(); ++i)
    {
        const int pos = slots_[i].pos;
        if (pos < 1 || pos > 24) continue;
        int cell = pos - 1;
        if (used[cell])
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
    hoverBag_ = -1;
}

bool TradeWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kPanelW &&
           my >= windowY && my < windowY + kPanelH;
}

bool TradeWindow::IsDragArea(int mx, int my) const
{
    // 全窗空白可拖（lua 窗口口径）；格子/银两输入框/按钮会认领按下
    return IsInWindow(mx, my);
}

void TradeWindow::OnMove()
{
    Layout();
}

int TradeWindow::SlotAt(int mx, int my) const
{
    const int gx = windowX + kBagX, gy = windowY + kBagY;
    if (mx < gx || mx >= gx + kBagW || my < gy || my >= gy + kBagH) return -1;
    const int col = (mx - gx) / kBagStep;
    const int row = (my - gy) / kBagStep;
    if (col < 0 || col >= 6 || row < 0 || row >= 4) return -1;
    const int cell = row * 6 + col;
    const int idx = cellSlots_[cell];
    if (idx < 0 || idx >= (int)slots_.size() || slots_[idx].count <= 0) return -1;
    return idx;
}

int TradeWindow::OfferSlotAt(int mx, int my) const
{
    for (int i = 0; i < 10; ++i)
    {
        const int x = windowX + kOfferBaseX + kOfferSlots[i][0];
        const int y = windowY + kOfferBaseY + kOfferSlots[i][1];
        if (mx >= x && mx < x + 50 && my >= y && my < y + 50) return i;
    }
    return -1;
}

int TradeWindow::PeerSlotAt(int mx, int my) const
{
    for (int i = 0; i < 10; ++i)
    {
        const int x = windowX + kPeerBaseX + kPeerSlots[i][0];
        const int y = windowY + kPeerBaseY + kPeerSlots[i][1];
        if (mx >= x && mx < x + 50 && my >= y && my < y + 50) return i;
    }
    return -1;
}

SDL_Texture* TradeWindow::IconTexture(int itemId)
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
        Log("[TRADE] 图标缺失: %s\n", rel.c_str());
        return nullptr;
    }
    icons_[itemId] = img;
    return img->AcquireTexture(r_);
}

void TradeWindow::ClearIcons()
{
    for (auto& kv : icons_) if (kv.second) kv.second->Release();
    icons_.clear();
    iconMissing_.clear();
}

long long TradeWindow::SilverValue() const
{
    if (!silverBox_ || silverBox_->GetText().empty()) return 0;
    return std::atoll(silverBox_->GetText().c_str());
}

std::vector<PlayerTrade::OfferItem> TradeWindow::OfferItems() const
{
    std::vector<PlayerTrade::OfferItem> out;
    for (const auto& e : offer_) out.push_back(e.item);
    return out;
}

bool TradeWindow::PublishCurrent(bool lock)
{
    if (myRid_ != PlayerTrade::LocalRid())
    {
        if (OnToast) OnToast("#Y交易会话不属于当前角色。");
        return false;
    }
    const long long silver = SilverValue();
    const long long have = role_ ? role_->DBNum("银子") : 0;
    if (silver > have)
    {
        if (OnToast) OnToast("#Y你身上只有 " + std::to_string(have) + " 两银子。");
        return false;
    }

    std::string err;
    if (!PlayerTrade::PublishOffer(silver, OfferItems(), lock, &err))
    {
        if (OnToast) OnToast("#Y" + err);
        return false;
    }
    return true;
}

void TradeWindow::LockOffer()
{
    if (locked_) return;
    if (!PublishCurrent(true))
    {
        if (myConfirmBtn_) myConfirmBtn_->SetSelected(false, false);
        return;
    }
    locked_ = true;
    if (myConfirmBtn_) { myConfirmBtn_->SetSelected(true, false); myConfirmBtn_->SetEnabled(false); }
    if (silverBox_) silverBox_->SetFocused(false);
    Log("[TRADE] 我方确认：银两=%lld 物品=%d 件\n", SilverValue(), (int)offer_.size());
}

void TradeWindow::DrawBagGrid()
{
    const int gx = windowX + kBagX, gy = windowY + kBagY;

    for (int cellIndex = 0; cellIndex < 24; ++cellIndex)
    {
        const int idx = cellSlots_[cellIndex];
        const int col = cellIndex % 6, row = cellIndex / 6;
        const SDL_Rect cell{ gx + col * kBagStep, gy + row * kBagStep, 50, 50 };

        if (idx < 0 || idx >= (int)slots_.size() || slots_[idx].count <= 0) continue;

        bool offered = false;
        for (const auto& e : offer_) if (e.bagSlot == idx) { offered = true; break; }

        SDL_Texture* tex = IconTexture(slots_[idx].itemId);
        if (tex)
        {
            const SDL_Rect dst{ cell.x + 2, cell.y + 2, 46, 46 };
            UiDraw::Blit(r_, tex, nullptr, &dst);
        }
        if (offered)
            UiDraw::Fill(r_, cell.x + 2, cell.y + 2, 46, 46, 0, 0, 0, 110);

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

void TradeWindow::DrawOfferGrid()
{
    for (int i = 0; i < (int)offer_.size(); ++i)
    {
        const int x = windowX + kOfferBaseX + kOfferSlots[i][0];
        const int y = windowY + kOfferBaseY + kOfferSlots[i][1];
        SDL_Texture* tex = IconTexture(offer_[i].item.itemId);
        if (tex)
        {
            const SDL_Rect dst{ x + 2, y + 2, 46, 46 };
            UiDraw::Blit(r_, tex, nullptr, &dst);
        }
        TextStyle st;
        st.size = 12;
        st.bold = true;
        st.color = SDL_Color{ 255, 230, 120, 255 };
        st.align = TextAlign::Right;
        SDL_Rect numRect{ x, y + 34, 46, 14 };
        TextRender::Get().DrawIn(std::to_string(offer_[i].item.count), numRect, st);
    }
}

void TradeWindow::DrawPeerGrid()
{
    for (int i = 0; i < (int)peer_.items.size() && i < 10; ++i)
    {
        const int x = windowX + kPeerBaseX + kPeerSlots[i][0];
        const int y = windowY + kPeerBaseY + kPeerSlots[i][1];
        SDL_Texture* tex = IconTexture(peer_.items[i].itemId);
        if (tex)
        {
            const SDL_Rect dst{ x + 2, y + 2, 46, 46 };
            UiDraw::Blit(r_, tex, nullptr, &dst);
        }
        TextStyle st;
        st.size = 12;
        st.bold = true;
        st.color = SDL_Color{ 255, 230, 120, 255 };
        st.align = TextAlign::Right;
        SDL_Rect numRect{ x, y + 34, 46, 14 };
        TextRender::Get().DrawIn(std::to_string(peer_.items[i].count), numRect, st);
    }
}

void TradeWindow::DrawTexts()
{
    // 我方现金（照 lua 银两颜色：金黄 + 千分位）
    {
        TextStyle st;
        st.size = 14;
        st.bold = true;
        st.color = SDL_Color{ 255, 230, 90, 255 };
        const long long have = role_ ? role_->DBNum("银子") : 0;
        TextRender::Get().Draw(FormatSilver(have), windowX + 56, windowY + 246, st);
    }

    // 对方名字：lua "#B等级 级#Y名字"
    {
        TextStyle st;
        st.size = 16;
        st.bold = true;
        st.color = SDL_Color{ 120, 200, 255, 255 };
        char lv[32];
        snprintf(lv, sizeof(lv), "%d 级", session_.host ? session_.toLevel : session_.fromLevel);
        TextRender::Get().Draw(lv, windowX + 280, windowY + 280, st);

        const int w = TextRender::Get().Width(lv, st.size, st.bold);
        st.color = SDL_Color{ 255, 230, 90, 255 };
        TextRender::Get().Draw(session_.host ? session_.toName : session_.fromName,
                               windowX + 280 + w + 2, windowY + 280, st);
    }

    // 对方银两（对方确认后显示）
    if (peer_.locked && peer_.silver > 0)
    {
        TextStyle st;
        st.size = 14;
        st.bold = true;
        st.color = SDL_Color{ 255, 230, 90, 255 };
        TextRender::Get().Draw(FormatSilver(peer_.silver), windowX + 350, windowY + 258, st);
    }
}

void TradeWindow::Render()
{
    if (!IsOpen() || !r_) return;

    const WasFrame* f0 = panelWas_.GetFrame(0);
    if (f0 && f0->tex)
    {
        const SDL_Rect dst{ windowX, windowY, f0->width, f0->height };
        UiDraw::Blit(r_, f0->tex, nullptr, &dst);
    }

    DrawBagGrid();
    DrawOfferGrid();
    DrawPeerGrid();
    DrawTexts();

    if (silverBox_) silverBox_->Draw(r_, windowX + 56, windowY + 268);

    if (closeBtn_)      closeBtn_->Render();
    if (myConfirmBtn_)  myConfirmBtn_->Render();
    if (okBtn_)         okBtn_->Render();
    if (peerConfirmBtn_) peerConfirmBtn_->Render();
}

void TradeWindow::Update()
{
    if (!IsOpen()) return;

    static unsigned long long lastPoll = 0;
    const unsigned long long now = SDL_GetTicks();
    if (now - lastPoll < 120) return;
    lastPoll = now;

    // 我方报价若已被锁定（例如脚本/自动流程写入），UI 也要同步成「已确认」
    PlayerTrade::PeerOffer mine;
    if (PlayerTrade::ReadMyOffer(&mine) && mine.locked && !locked_)
    {
        locked_ = true;
        if (myConfirmBtn_) { myConfirmBtn_->SetSelected(true, false); myConfirmBtn_->SetEnabled(false); }
        if (silverBox_) silverBox_->SetFocused(false);
    }

    PlayerTrade::PeerOffer po;
    if (PlayerTrade::ReadPeerOffer(&po) && !SameOffer(po, peer_))
    {
        peer_ = po;
        // lua：对方「角色_交易确认」（锁定报价）就把对方确认置选中
        if (peerConfirmBtn_) peerConfirmBtn_->SetSelected(peer_.locked || peer_.confirmed, false);
        Log("[TRADE] 对方报价更新：银子=%lld 确认=%d 物品=%d\n",
            peer_.silver, (int)peer_.locked, (int)peer_.items.size());
    }
}

bool TradeWindow::HandleEvent(const SDL_Event& e)
{
    if (!IsOpen()) return false;

    bool consumed = UIWindow::HandleEvent(e);
    if (!IsOpen()) return consumed;

    int mx = 0, my = 0;
    if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP)
    { mx = e.button.x; my = e.button.y; }
    else if (e.type == SDL_MOUSEMOTION)
    { mx = e.motion.x; my = e.motion.y; }

    if (closeBtn_)      consumed |= closeBtn_->HandleEventAt(e, mx, my);
    if (myConfirmBtn_)  consumed |= myConfirmBtn_->HandleEventAt(e, mx, my);
    if (okBtn_)         consumed |= okBtn_->HandleEventAt(e, mx, my);
    if (peerConfirmBtn_) peerConfirmBtn_->HandleEventAt(e, mx, my);

    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT && silverBox_)
        silverBox_->SetFocused(!locked_ && mx >= windowX + 56 && mx < windowX + 173 &&
                               my >= windowY + 268 && my < windowY + 283);

    if (!locked_ && silverBox_) consumed |= silverBox_->HandleEvent(e);

    if (e.type == SDL_MOUSEMOTION)
    {
        hoverBag_ = SlotAt(mx, my);
        hoverOffer_ = OfferSlotAt(mx, my);
        return consumed;
    }

    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT)
    {
        const int bagIdx = SlotAt(mx, my);
        if (bagIdx >= 0)
        {
            if (locked_)
            {
                if (OnToast) OnToast("#Y已经确认，不能再改物品。");
                return true;
            }
            // 已提交的格子再点一次 → 收回
            for (size_t i = 0; i < offer_.size(); ++i)
            {
                if (offer_[i].bagSlot == bagIdx)
                {
                    offer_.erase(offer_.begin() + i);
                    PublishCurrent(false);
                    return true;
                }
            }
            if (offer_.size() >= 10)
            {
                if (OnToast) OnToast("#Y最多只能放 10 格物品。");
                return true;
            }
            OfferEntry en;
            en.bagSlot = bagIdx;
            en.item.itemId = slots_[bagIdx].itemId;
            en.item.count  = slots_[bagIdx].count;
            en.item.name   = slots_[bagIdx].name;
            offer_.push_back(en);
            PublishCurrent(false);
            return true;
        }

        const int offerIdx = OfferSlotAt(mx, my);
        if (offerIdx >= 0 && offerIdx < (int)offer_.size())
        {
            if (locked_)
            {
                if (OnToast) OnToast("#Y已经确认，不能再改物品。");
                return true;
            }
            offer_.erase(offer_.begin() + offerIdx);
            PublishCurrent(false);
            return true;
        }

        if (IsInWindow(mx, my)) return true;
    }

    return consumed;
}

void TradeWindow::Close()
{
    if (!IsOpen()) return;
    PlayerTrade::Cancel("交易已关闭");
    if (myConfirmBtn_) myConfirmBtn_->SetSelected(false, false);
    locked_ = false;
    confirmed_ = false;
    UIWindow::Close();
}
