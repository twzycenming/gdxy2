#include "ui/StallWindow.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "ui/TextRender.h"
#include "ui/TextBox.h"
#include "InputScale.h"
#include "core/DatabaseInit.hpp"
#include "core/ItemLibrary.hpp"
#include "core/ItemStore.hpp"
#include "core/ShopLibrary.hpp"
#include "core/StallStore.hpp"
#include "res/Image.h"
#include "ui/RichText.h"
#include "ui/UiDraw.h"
#include "utils.hpp"

namespace
{
const int kW = 392, kH = 516;
const int kRecX = 393, kRecY = 9, kRecW = 271, kRecH = 450;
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

std::string GroupTypeOf(const std::string& child)
{
    if (child == "不限制属性物品" || child == "最近收购列表") return "我的收购";
    if (child == "原料") return "作坊";
    if (child == "培养物品" || child == "合成物品") return "召唤兽";
    if (child == "矿石" || child == "高级培养") return "打造";
    if (child == "百分比药" || child == "双加药") return "药品";
    if (child == "生育用品" || child == "引导物品" || child == "培养用品" || child == "学习用品") return "养育系统";
    return "其他";
}

long long ParseNum(const std::string& s)
{
    if (s.empty()) return 0;
    return std::atoll(s.c_str());
}

void DrawLabel(const char* text, int x, int y, int w, int h, SDL_Color c = kGold, int size = 14, bool center = true)
{
    TextStyle st;
    st.size = size;
    st.color = c;
    if (center)
    {
        st.align = TextAlign::Center;
        TextRender::Get().DrawIn(text, SDL_Rect{ x, y, w, h }, st);
    }
    else
        TextRender::Get().Draw(text, x, y, st);
}
} // namespace

StallWindow::StallWindow() = default;

StallWindow::~StallWindow()
{
    delete adText_;
    delete recordText_;
    // itemIcons_/faces_/summonFaces_ 是 map<..., unique_ptr<Image>>，由 unique_ptr 自动
    // 析构并 delete；这里不能再调 Image::Release()，否则 delete 一次后 unique_ptr 再 delete
    // 第二次 → 关闭窗口/退出时 ntdll 堆校验崩溃（0xC0000005）。
}

bool StallWindow::Init(SDL_Renderer* r, int screenW, int screenH)
{
    renderer_ = r;
    screenW_ = screenW;
    screenH_ = screenH;
    LoadAssets();
    TTF_Font* f = TextRender::Get().Font(14);
    nameBox_.reset(new TextBox(f, kWhite, 173, 14));
    nameBox_->SetMaxLength(6);
    searchBox_.reset(new TextBox(f, kWhite, 137, 14));
    sellPriceBox_.reset(new TextBox(f, kWhite, 156, 14));
    sellPriceBox_->SetDigitsOnly(true);
    buyPriceBox_.reset(new TextBox(f, kWhite, 126, 14));
    buyPriceBox_->SetDigitsOnly(true);
    buyCountBox_.reset(new TextBox(f, kWhite, 50, 14));
    buyCountBox_->SetDigitsOnly(true);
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
    categoryOpen_["我的收购"] = true;
    CenterOn(screenW, screenH);
    return true;
}

void StallWindow::LoadAssets()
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
    LoadWas(smallBtnWas_, renderer_, "gires4/经典红木/元件按钮/小按钮.tcp");
    LoadWas(plusWas_, renderer_, "gires4/经典红木/元件按钮/+按钮.tcp");
    LoadWas(minusWas_, renderer_, "gires4/经典红木/元件按钮/-按钮.tcp");
    LoadWas(selectFrame_, renderer_, "gires2/dialog/selectframe.tcp");
    LoadWas(highlightFrame_, renderer_, "gires2/dialog/high_light_frame.tcp");
    assetsLoaded_ = true;
}

void StallWindow::CenterOn(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    windowX = (screenW - 712) / 2;
    windowY = (screenH - 516) / 2;
    if (windowX < 0) windowX = 0;
    if (windowY < 0) windowY = 0;
    LayoutControls();
}

void StallWindow::LayoutControls()
{
    auto place = [&](TextBox* b, int x, int y) { if (b) b->SetPosition(windowX + x, windowY + y); };
    place(nameBox_.get(), 72, 49);
    place(searchBox_.get(), 163, 267);
    place(sellPriceBox_.get(), 135, 417);
    place(buyPriceBox_.get(), 70, 303);
    place(buyCountBox_.get(), 211, 348);
    if (adText_) adText_->SetWidth(242);
    if (recordText_) recordText_->SetWidth(244);
}

void StallWindow::OnMove()
{
    LayoutControls();
}

void StallWindow::Toggle(RoleInfo* role, int screenW, int screenH)
{
    if (IsOpen()) { Close(); return; }
    OpenWith(role, screenW, screenH);
}

void StallWindow::OpenWith(RoleInfo* role, int screenW, int screenH)
{
    role_ = role;
    if (getenv("GDXY2_STALLBUYTAB")) sellTab_ = false;
    CenterOn(screenW, screenH);
    if (role_ && nameBox_) nameBox_->SetText(StallStore::StallName(*role_));
    if (searchBox_) searchBox_->SetText("");
    if (sellPriceBox_) sellPriceBox_->SetText("");
    if (buyPriceBox_) buyPriceBox_->SetText("");
    if (buyCountBox_) buyCountBox_->SetText("");
    TextBox::ClearActiveFocus();
    for (TextBox* b : { nameBox_.get(), searchBox_.get(), sellPriceBox_.get(), buyPriceBox_.get(), buyCountBox_.get() })
        if (b) b->SetFocused(false);
    itemPage_ = 0;
    summonPage_ = 0;
    selKind_ = 0;
    selObj_ = StallStore::SaleItem();
    selOrder_ = -1;
    selTreeIdx_ = -1;
    selCategory_.clear();
    selItemName_.clear();
    itemNames_.clear();
    sellable_.clear();
    RebuildTree();
    Reload();
    Open();
    Activate();
    Log("[STALL] 打开摆摊盘点 role=%d 开=%d\n", role_ ? (int)role_->DBNum("id") : 0, snap_.open ? 1 : 0);
}

void StallWindow::Reload()
{
    if (!role_) return;
    snap_ = StallStore::TakeSnapshot(*role_);
    if (nameBox_ && !nameBox_->IsFocused()) nameBox_->SetText(snap_.stallName);
    if (adText_) adText_->SetText(snap_.ad);
    if (recordText_)
    {
        std::string s;
        for (size_t i = 0; i < snap_.records.size(); ++i)
        {
            const auto& r = snap_.records[i];
            char pid[64];
            long long v = r.player + 10000000LL;
            std::snprintf(pid, sizeof pid, "%lld", v);
            std::string xid(pid);
            if (xid.size() > 4)
                xid = xid.substr(0, xid.size() - 4) + "****";
            // lua: reverse → 替换首个4位数字 → reverse，实际是把末尾 4 位换成 ****
            // 例如 10000001 → 1000****；上面写法对齐该口径。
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
        recordText_->SetText(s);
    }
    if (snap_.items.empty()) itemPage_ = 0;
    int itemPages = ((int)snap_.items.size() + 23) / 24;
    if (itemPages < 1) itemPages = 1;
    if (itemPage_ >= itemPages) itemPage_ = itemPages - 1;
    if (itemPage_ < 0) itemPage_ = 0;
    int sumPages = ((int)snap_.summons.size() + 5) / 6;
    if (sumPages < 1) sumPages = 1;
    if (summonPage_ >= sumPages) summonPage_ = sumPages - 1;
    if (summonPage_ < 0) summonPage_ = 0;
    buyPrepaid_ = 0;
    for (const auto& b : snap_.buys) buyPrepaid_ += b.unitPrice * b.count;
}

void StallWindow::RebuildTree()
{
    tree_.clear();
    std::vector<std::string> order;
    for (const auto& g : StallStore::RecycleList())
    {
        const std::string type = GroupTypeOf(g.category);
        if (std::find(order.begin(), order.end(), type) == order.end()) order.push_back(type);
    }
    static const char* kTypeOrder[] = { "我的收购", "作坊", "召唤兽", "打造", "药品", "养育系统", "其他" };
    for (const char* type : kTypeOrder)
    {
        TreeRow cat;
        cat.isCategory = true;
        cat.category = type;
        tree_.push_back(cat);
        if (categoryOpen_[type])
        {
            for (const auto& g : StallStore::RecycleList())
            {
                if (GroupTypeOf(g.category) != type) continue;
                TreeRow child;
                child.isCategory = false;
                child.category = g.category;
                child.label = g.category;
                tree_.push_back(child);
            }
        }
    }
}

void StallWindow::SelectTreeChild(const std::string& category, const std::string& name)
{
    selCategory_ = category;
    selItemName_.clear();
    itemNames_.clear();
    itemScroll_ = 0;
    if (name == "最近收购列表")
    {
        for (const auto& b : snap_.buys)
            if (std::find(itemNames_.begin(), itemNames_.end(), b.name) == itemNames_.end())
                itemNames_.push_back(b.name);
        return;
    }
    for (const auto& g : StallStore::RecycleList())
    {
        if (g.category != name) continue;
        itemNames_ = g.items;
        break;
    }
    if (itemNames_.empty()) itemNames_ = { name };
}

void StallWindow::RefreshItemList(const std::string& filter)
{
    itemNames_.clear();
    itemScroll_ = 0;
    if (filter.empty()) return;
    for (const auto& g : StallStore::RecycleList())
    {
        if (g.category == "最近收购列表") continue;
        for (const auto& n : g.items)
            if (n.find(filter) != std::string::npos) itemNames_.push_back(n);
    }
}

void StallWindow::ParseMouse()
{
    unitPrice_ = sellPriceBox_ ? ParseNum(sellPriceBox_->GetText()) : 0;
    buyUnit_ = buyPriceBox_ ? ParseNum(buyPriceBox_->GetText()) : 0;
    buyCount_ = buyCountBox_ ? (int)ParseNum(buyCountBox_->GetText()) : 0;
}

void StallWindow::SelectSaleIndex(int idx, bool summon)
{
    const auto& list = summon ? snap_.summons : snap_.items;
    int base = summon ? summonPage_ * 6 : itemPage_ * 24;
    int i = base + idx;
    if (i < 0 || i >= (int)list.size()) return;
    selKind_ = summon ? 2 : 1;
    selIndex_ = idx;
    selObj_ = list[i];
    selCount_ = selObj_.count;
    // lua 道具网格:左键弹起 —— 只有已上架（单价>0）才回填单价输入框；未上架留空等用户输入
    if (sellPriceBox_)
    {
        if (selObj_.price > 0)
        {
            char buf[32];
            std::snprintf(buf, sizeof buf, "%lld", selObj_.price);
            sellPriceBox_->SetText(buf);
        }
        else
        {
            sellPriceBox_->SetText("");
        }
        sellPriceBox_->SetFocused(false);
    }
    ParseMouse();
}

void StallWindow::DoSellToggle()
{
    if (!role_ || selKind_ == 0) return;
    ParseMouse();
    // 已上架则下架，否则按输入框单价上架
    bool listed = selObj_.price > 0;
    std::string msg;
    if (listed)
    {
        if (StallStore::ClearPrice(*role_, selObj_.nid, selKind_ == 2, &msg))
        {
            if (OnToast) OnToast("#Y已下架");
            if (OnChanged) OnChanged();
            Reload();
        }
        return;
    }
    if (unitPrice_ <= 0)
    {
        if (OnToast) OnToast("#Y商品单价必须大于0并且总价不能超过4亿。");
        return;
    }
    bool ok = selKind_ == 2 ? StallStore::SetSummonPrice(*role_, selObj_.nid, unitPrice_, &msg)
                            : StallStore::SetItemPrice(*role_, selObj_.nid, unitPrice_, &msg);
    if (ok)
    {
        if (OnToast && !msg.empty()) OnToast(msg);
        if (OnChanged) OnChanged();
        Reload();
        // 刷新选中对象价格
        int base = selKind_ == 2 ? summonPage_ * 6 : itemPage_ * 24;
        const auto& list = selKind_ == 2 ? snap_.summons : snap_.items;
        if (base + selIndex_ < (int)list.size()) selObj_ = list[base + selIndex_];
    }
    else if (OnToast && !msg.empty()) OnToast(msg);
}

void StallWindow::DoUpdate()
{
    if (!role_ || selKind_ == 0) return;
    ParseMouse();
    if (unitPrice_ <= 0) return;
    std::string msg;
    bool ok = selKind_ == 2 ? StallStore::SetSummonPrice(*role_, selObj_.nid, unitPrice_, &msg)
                            : StallStore::SetItemPrice(*role_, selObj_.nid, unitPrice_, &msg);
    if (ok)
    {
        if (OnToast && !msg.empty()) OnToast(msg);
        if (OnChanged) OnChanged();
        Reload();
        int base = selKind_ == 2 ? summonPage_ * 6 : itemPage_ * 24;
        const auto& list = selKind_ == 2 ? snap_.summons : snap_.items;
        if (base + selIndex_ < (int)list.size()) selObj_ = list[base + selIndex_];
    }
    else if (OnToast && !msg.empty()) OnToast(msg);
}

void StallWindow::DoBuyAdd()
{
    if (!role_) return;
    ParseMouse();
    if (selItemName_.empty())
    {
        if (OnToast) OnToast("#Y请先选择要收购的物品。");
        return;
    }
    if (buyUnit_ <= 0)
    {
        if (OnToast) OnToast("#Y请先输入收购物品单价！");
        return;
    }
    if (buyCount_ <= 0)
    {
        if (OnToast) OnToast("#Y请先输入收购物品数量！");
        return;
    }
    std::string msg;
    if (StallStore::AddBuyOrder(*role_, selItemName_, buyUnit_, buyCount_, &msg))
    {
        if (OnToast && !msg.empty()) OnToast(msg);
        if (OnChanged) OnChanged();
        Reload();
    }
    else if (OnToast && !msg.empty()) OnToast(msg);
}

void StallWindow::DoRemoveByOrder(int idx)
{
    if (!role_) return;
    if (StallStore::RemoveBuyOrder(*role_, idx, nullptr))
    {
        if (OnToast) OnToast("#Y已下架收购信息");
        if (OnChanged) OnChanged();
        selOrder_ = -1;
        Reload();
    }
}

bool StallWindow::IsInWindow(int mx, int my) const
{
    return IsOpen() && mx >= windowX && mx < windowX + 712 &&
           my >= windowY && my < windowY + kH;
}

bool StallWindow::IsDragArea(int mx, int my) const
{
    return IsInWindow(mx, my);
}

bool StallWindow::HandleEvent(const SDL_Event& e)
{
    if (!IsOpen()) return false;
    auto in = [&](int x, int y, int w, int h, int mx, int my) {
        return mx >= windowX + x && mx < windowX + x + w && my >= windowY + y && my < windowY + y + h;
    };
    auto activeBoxes = [&]() -> std::vector<TextBox*> {
        if (sellTab_) return { nameBox_.get(), sellPriceBox_.get() };
        return { nameBox_.get(), searchBox_.get(), buyPriceBox_.get(), buyCountBox_.get() };
    };

    if (e.type == SDL_MOUSEBUTTONDOWN)
    {
        const int mx = e.button.x, my = e.button.y;
        // 输入框优先
        for (TextBox* b : activeBoxes())
        {
            if (!b) continue;
            const SDL_Rect& rc = b->GetBounds();
            // bounds 以 Draw 时位置为准，这里按已知坐标重算一次（窗口可能刚移动）
            int bx = 0, by = 0, bw = 0, bh = 0;
            if (b == nameBox_.get()) { bx = windowX + 72; by = windowY + 49; bw = 173; bh = 16; }
            else if (b == searchBox_.get()) { bx = windowX + 163; by = windowY + 267; bw = 137; bh = 16; }
            else if (b == sellPriceBox_.get()) { bx = windowX + 135; by = windowY + 417; bw = 156; bh = 16; }
            else if (b == buyPriceBox_.get()) { bx = windowX + 70; by = windowY + 303; bw = 126; bh = 16; }
            else if (b == buyCountBox_.get()) { bx = windowX + 211; by = windowY + 348; bw = 50; bh = 16; }
            (void)rc;
            if (e.button.button == SDL_BUTTON_LEFT && mx >= bx && mx < bx + bw && my >= by && my < by + bh)
            {
                for (TextBox* o : { nameBox_.get(), searchBox_.get(), sellPriceBox_.get(), buyPriceBox_.get(), buyCountBox_.get() })
                    if (o && o != b) o->SetFocused(false);
                b->SetFocused(true);
                SDL_Event ev = e;
                ev.button.x = mx - bx;
                ev.button.y = my - by;
                b->HandleEvent(ev);
                return true;
            }
        }
        // 点空白失焦
        TextBox::ClearActiveFocus();
        for (TextBox* o : { nameBox_.get(), searchBox_.get(), sellPriceBox_.get(), buyPriceBox_.get(), buyCountBox_.get() })
            if (o) o->SetFocused(false);

        if (e.button.button == SDL_BUTTON_RIGHT)
        {
            if (!sellTab_ && in(24, 375, 306, 102, mx, my))
            {
                int col = (mx - (windowX + 24)) / 51;
                int row = (my - (windowY + 375)) / 51;
                int idx = row * 6 + col;
                if (col >= 0 && col < 6 && row >= 0 && row < 2 && idx < (int)snap_.buys.size())
                {
                    DoRemoveByOrder(idx);
                    return true;
                }
            }
            // 右键其它位置：交给基类（右键关闭窗口）
            return UIWindow::HandleEvent(e);
        }
        if (e.button.button != SDL_BUTTON_LEFT) return UIWindow::HandleEvent(e);

        // 关闭窗口
        if (closeLoaded_ && in(361, 5, 24, 24, mx, my)) { Close(); return true; }
        // 改名
        if (in(255, 45, 50, 25, mx, my))
        {
            std::string nm = nameBox_ ? nameBox_->GetText() : "";
            if (!nm.empty() && role_ && StallStore::Rename(*role_, nm))
            {
                if (OnToast) OnToast("#Y摊位名称已更改");
                if (OnChanged) OnChanged();
                Reload();
            }
            return true;
        }
        // 收摊
        if (in(320, 45, 50, 25, mx, my))
        {
            if (role_) StallStore::Close(*role_);
            if (OnChanged) OnChanged();
            if (OnToast) OnToast("#Y已收摊");
            Close();
            return true;
        }
        // 展开/收起记录（缩进_右.tcp 单帧 13×37，对齐 lua 创建按钮不传宽高 → 取精灵尺寸）
        if (in(376, 220, 13, 37, mx, my)) { recordVisible_ = !recordVisible_; return true; }
        // 记录面板里的「更改」广告
        if (recordVisible_ && in(kRecX + 218, kRecY + 118, 40, 17, mx, my))
        {
            if (OnEditAd && role_)
            {
                RoleInfo* role = role_;
                OnEditAd(StallStore::Ad(*role), [this, role](const std::string& text) {
                    std::string err;
                    if (StallStore::SetAd(*role, text, &err))
                    {
                        if (OnChanged) OnChanged();
                        Reload();
                    }
                    else if (OnToast && !err.empty()) OnToast(err);
                });
            }
            return true;
        }
        // 小标签
        if (in(18, 90, 41, 25, mx, my)) { sellTab_ = true; Reload(); return true; }
        if (in(58, 90, 41, 25, mx, my)) { sellTab_ = false; Reload(); return true; }

        if (sellTab_)
        {
            // 道具网格 4x6
            if (in(20, 116, 306, 204, mx, my))
            {
                int col = (mx - (windowX + 20)) / 51;
                int row = (my - (windowY + 116)) / 51;
                int idx = row * 6 + col;
                if (col >= 0 && col < 6 && row >= 0 && row < 4) SelectSaleIndex(idx, false);
                return true;
            }
            // 召唤网格 1x6
            if (in(20, 348, 306, 51, mx, my))
            {
                int col = (mx - (windowX + 20)) / 51;
                int idx = col;
                if (col >= 0 && col < 6) SelectSaleIndex(idx, true);
                return true;
            }
            // 上下翻页
            if (in(360, 346, 26, 24, mx, my))
            {
                if (summonPage_ > 0) { --summonPage_; selIndex_ = -1; }
                return true;
            }
            if (in(360, 383, 26, 24, mx, my))
            {
                int pages = ((int)snap_.summons.size() + 5) / 6;
                if (summonPage_ + 1 < pages) { ++summonPage_; selIndex_ = -1; }
                return true;
            }
            // 上架/下架
            if (in(300, 412, 50, 25, mx, my)) { DoSellToggle(); return true; }
            // 更新
            if (in(300, 438, 50, 25, mx, my))
            {
                ParseMouse();
                if (selKind_ != 0 && selObj_.price > 0) DoUpdate();
                return true;
            }
            // 预览
            if (in(300, 464, 50, 25, mx, my))
            {
                if (OnPreview && role_) OnPreview(role_);
                return true;
            }
        }
        else
        {
            // 树形列表
            if (in(22, 138, 122, 148, mx, my))
            {
                int row = treeScroll_ + (my - (windowY + 138)) / 20;
                if (row >= 0 && row < (int)tree_.size())
                {
                    selTreeIdx_ = row;
                    const TreeRow& tr = tree_[row];
                    if (tr.isCategory)
                    {
                        categoryOpen_[tr.category] = !categoryOpen_[tr.category];
                        RebuildTree();
                    }
                    else SelectTreeChild(tr.category, tr.label);
                }
                return true;
            }
            // 物品列表
            if (in(159, 138, 184, 117, mx, my))
            {
                int row = itemScroll_ + (my - (windowY + 138)) / 20;
                if (row >= 0 && row < (int)itemNames_.size())
                {
                    selItemName_ = itemNames_[row];
                    if (buyCountBox_) { buyCountBox_->SetText("1"); buyCountBox_->SetFocused(false); }
                    sellable_ = StallStore::SellableItems(*role_, selItemName_);
                    sellableScroll_ = 0;
                    sellableSel_ = -1;
                }
                return true;
            }
            // 搜索按钮
            if (in(321, 261, 50, 25, mx, my))
            {
                std::string q = searchBox_ ? searchBox_->GetText() : "";
                if (!q.empty()) { selCategory_.clear(); RefreshItemList(q); }
                return true;
            }
            // 收购按钮
            if (in(282, 343, 50, 25, mx, my)) { DoBuyAdd(); return true; }
            // 收购网格 2x6（左键选中订单，回填输入框）
            if (in(24, 375, 306, 106, mx, my))
            {
                int col = (mx - (windowX + 24)) / 51;
                int row = (my - (windowY + 375)) / 51;
                int idx = row * 6 + col;
                if (col >= 0 && col < 6 && row >= 0 && row < 2 && idx < (int)snap_.buys.size())
                {
                    selOrder_ = idx;
                    const auto& o = snap_.buys[idx];
                    selItemName_ = o.name;
                    if (buyPriceBox_) { char b[32]; std::snprintf(b, sizeof b, "%lld", o.unitPrice); buyPriceBox_->SetText(b); buyPriceBox_->SetFocused(false); }
                    if (buyCountBox_) { char b[32]; std::snprintf(b, sizeof b, "%d", o.count); buyCountBox_->SetText(b); buyCountBox_->SetFocused(false); }
                    sellable_ = StallStore::SellableItems(*role_, o.name);
                    sellableSel_ = -1;
                }
                return true;
            }
        }
        // 空白处左键：交给基类做拖窗待命（不吞事件，移动超过阈值才真正拖动）
        return UIWindow::HandleEvent(e);
    }

    if (e.type == SDL_MOUSEBUTTONUP || e.type == SDL_MOUSEMOTION)
    {
        for (TextBox* b : activeBoxes())
            if (b && b->IsFocused())
            {
                SDL_Event ev = e;
                if (e.type == SDL_MOUSEBUTTONUP) { ev.button.x -= windowX; ev.button.y -= windowY; }
                if (e.type == SDL_MOUSEMOTION) { ev.motion.x -= windowX; ev.motion.y -= windowY; }
                // TextBox 的鼠标坐标用绝对屏幕坐标（bounds 也存绝对）
                b->HandleEvent(e);
                return true;
            }
    }

    if (e.type == SDL_MOUSEWHEEL && IsInWindow(e.wheel.mouseX, e.wheel.mouseY))
    {
        int mx = e.wheel.mouseX, my = e.wheel.mouseY;
        if (sellTab_)
        {
            if (in(20, 116, 306, 204, mx, my))
            {
                itemPage_ -= e.wheel.y;
                int pages = std::max(1, ((int)snap_.items.size() + 23) / 24);
                if (itemPage_ < 0) itemPage_ = 0;
                if (itemPage_ >= pages) itemPage_ = pages - 1;
                return true;
            }
            if (in(20, 348, 306, 51, mx, my))
            {
                int pages = std::max(1, ((int)snap_.summons.size() + 5) / 6);
                summonPage_ -= e.wheel.y;
                if (summonPage_ < 0) summonPage_ = 0;
                if (summonPage_ >= pages) summonPage_ = pages - 1;
                return true;
            }
        }
        else
        {
            if (in(22, 138, 122, 148, mx, my))
            {
                treeScroll_ -= e.wheel.y;
                int maxS = std::max(0, (int)tree_.size() - 7);
                if (treeScroll_ < 0) treeScroll_ = 0;
                if (treeScroll_ > maxS) treeScroll_ = maxS;
                return true;
            }
            if (in(159, 138, 184, 117, mx, my))
            {
                itemScroll_ -= e.wheel.y;
                int maxS = std::max(0, (int)itemNames_.size() - 5);
                if (itemScroll_ < 0) itemScroll_ = 0;
                if (itemScroll_ > maxS) itemScroll_ = maxS;
                return true;
            }
        }
    }

    if (e.type == SDL_KEYDOWN || e.type == SDL_TEXTINPUT)
    {
        for (TextBox* b : activeBoxes())
            if (b && b->IsFocused() && b->HandleEvent(e)) return true;
    }

    // 基类处理：左键拖动窗口 / 松开结束拖动 / 右键关闭
    if (UIWindow::HandleEvent(e)) return true;
    if (e.type == SDL_MOUSEMOTION) return IsInWindow(e.motion.x, e.motion.y);
    return false;
}

SDL_Texture* StallWindow::FaceTex(int shape)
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

SDL_Texture* StallWindow::SummonTex(int shape)
{
    // lua 召唤头像按钮:置头像：
    //   gires3/button/召唤兽头像/<shape>.tcp（tcp 必须走 Was 解码）；缺失时回落 gires/main/pet.tca
    if (shape < 0 || (shape > 0 && summonFaceMissing_[shape])) return nullptr;
    if (shape == 0 && summonFaceMissing_[0]) return nullptr;
    auto it = summonFaces_.find(shape);
    if (it != summonFaces_.end())
        return (it->second && it->second->GetFrame(0)) ? it->second->GetFrame(0)->tex : nullptr;

    char p[128];
    if (shape > 0) std::snprintf(p, sizeof p, "gires3/button/召唤兽头像/%d.tcp", shape);
    else           std::snprintf(p, sizeof p, "gires/main/pet.tca");

    std::unique_ptr<Was> w(new Was());
    if (!w->Load(renderer_, ResDataPathGbk(p).c_str()) || !w->GetFrame(0))
    {
        summonFaceMissing_[shape] = true;
        return nullptr;
    }
    SDL_Texture* tex = w->GetFrame(0)->tex;
    summonFaces_[shape] = std::move(w);
    return tex;
}

SDL_Texture* StallWindow::ItemTex(const std::string& name)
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

void StallWindow::DrawClassicPanel(SDL_Texture* base, SDL_Texture* flower, int x, int y, int w, int h, const char* title)
{
    if (flower)
    {
        SDL_Rect src{ 0, 0, std::min(w - 6, panelFlower_.GetWidth()), std::min(h - 3, panelFlower_.GetHeight()) };
        SDL_Rect dst{ x + 3, y, w - 6, h - 3 };
        UiDraw::Blit(renderer_, flower, &src, &dst);
    }
    if (base)
        UiDraw::NineSliceTiled(renderer_, base, panelBase_.GetWidth(), panelBase_.GetHeight(),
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

void StallWindow::DrawButton(int x, int y, int w, const char* text, bool enabled)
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

void StallWindow::DrawCell(int x, int y, int w, int h)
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

void StallWindow::DrawOverlay(Was& w, int x, int y)
{
    if (!w.GetFrame(0) || !w.GetFrame(0)->tex) return;
    const int fw = w.GetWidth(), fh = w.GetHeight();
    SDL_Rect src{ 0, 0, fw, fh };
    SDL_Rect dst{ windowX + x, windowY + y, fw, fh };
    UiDraw::Blit(renderer_, w.GetFrame(0)->tex, &src, &dst);
}

void StallWindow::DrawItemIcon(const std::string& name, int x, int y, int w, int h)
{
    SDL_Texture* t = ItemTex(name);
    if (t)
    {
        SDL_Rect dst{ windowX + x, windowY + y, w, h };
        UiDraw::Blit(renderer_, t, nullptr, &dst);
    }
    else
    {
        TextStyle st;
        st.size = 10;
        st.align = TextAlign::Center;
        st.color = SDL_Color{ 235, 225, 190, 255 };
        TextRender::Get().DrawIn(name, SDL_Rect{ windowX + x, windowY + y, w, h }, st);
    }
}

void StallWindow::DrawSummonFace(int shape, int x, int y, int w, int h)
{
    SDL_Texture* t = SummonTex(shape);
    if (!t) t = SummonTex(0);   // lua：头像 tcp 缺失回落 pet.tca
    if (t)
    {
        SDL_Rect dst{ windowX + x, windowY + y, w, h };
        UiDraw::Blit(renderer_, t, nullptr, &dst);
    }
    else
    {
        DrawLabel("宝宝", windowX + x, windowY + y, w, h, kText, 11, true);
    }
}

void StallWindow::DrawFace(int shape, int x, int y, int w, int h)
{
    SDL_Texture* t = FaceTex(shape);
    if (t)
    {
        SDL_Rect dst{ windowX + x, windowY + y, w, h };
        UiDraw::Blit(renderer_, t, nullptr, &dst);
    }
}

void StallWindow::DrawSmallTab(int x, int y, const char* text, bool on)
{
    // lua 创建小标签按钮：41×25，未选中 41×20 @ y+5（置中心(0,-5)）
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
    DrawLabel(text, windowX + x, windowY + drawY, 41, 25, kGold, 14, true);
}

void StallWindow::DrawBox(TextBox* box)
{
    if (!box) return;
    if (box == nameBox_.get()) box->Draw(renderer_, windowX + 72, windowY + 49);
    else if (box == searchBox_.get()) box->Draw(renderer_, windowX + 163, windowY + 267);
    else if (box == sellPriceBox_.get()) box->Draw(renderer_, windowX + 135, windowY + 417);
    else if (box == buyPriceBox_.get()) box->Draw(renderer_, windowX + 70, windowY + 303);
    else if (box == buyCountBox_.get()) box->Draw(renderer_, windowX + 211, windowY + 348);
}

void StallWindow::DrawPanelBase()
{
    SDL_Texture* base = panelBase_.GetFrame(0) ? panelBase_.GetFrame(0)->tex : nullptr;
    SDL_Texture* flower = panelFlower_.GetFrame(0) ? panelFlower_.GetFrame(0)->tex : nullptr;
    DrawClassicPanel(base, flower, windowX, windowY, kW, kH, "摆摊盘点");

    // 头像框 (19,31,46,46) + 角色头像
    SDL_Texture* av = avatarFrameWas_.GetFrame(0) ? avatarFrameWas_.GetFrame(0)->tex : nullptr;
    if (av)
        UiDraw::NineSlice(renderer_, av, avatarFrameWas_.GetWidth(), avatarFrameWas_.GetHeight(),
                          windowX + 19, windowY + 31, 46, 46, 10);
    else
        UiDraw::Frame(renderer_, windowX + 19, windowY + 31, 46, 46, 180, 150, 100);
    DrawFace(snap_.faceShape, 23, 35, 38, 38);
    // 摊位名称框 (71,47,212,20)
    SDL_Texture* box = boxWas_.GetFrame(0) ? boxWas_.GetFrame(0)->tex : nullptr;
    if (box)
        UiDraw::NineSlice(renderer_, box, boxWas_.GetWidth(), boxWas_.GetHeight(),
                          windowX + 71, windowY + 47, 212, 20, 5);
    DrawBox(nameBox_.get());
    DrawButton(255, 45, 50, "更改");
    DrawButton(320, 45, 50, "收摊");
    // 关闭按钮 (361,5)
    if (closeLoaded_ && closeWas_.GetFrame(0))
    {
        SDL_Rect src{ 0, 0, closeWas_.GetWidth(), closeWas_.GetHeight() };
        SDL_Rect dst{ windowX + 361, windowY + 5, 24, 24 };
        UiDraw::Blit(renderer_, closeWas_.GetFrame(0)->tex, &src, &dst);
    }
    // 标签栏底图 (15,110) 宽 360 —— lua 取拉伸图像_宽度(标签栏底图.tcp,360)，p1/p2=13，高 10
    SDL_Texture* bar = tabBarWas_.GetFrame(0) ? tabBarWas_.GetFrame(0)->tex : nullptr;
    if (bar)
    {
        const WasFrame* bf = tabBarWas_.GetFrame(0);
        UiDraw::StretchWidth(renderer_, bar, bf->width, bf->height,
                             windowX + 15, windowY + 110, 360, 13, 13);
    }
    DrawSmallTab(18, 90, "出售", sellTab_);
    DrawSmallTab(58, 90, "收购", !sellTab_);
    // 展开记录按钮 (376,220)：lua 置正常精灵(tcp:取精灵(1))，13×37 不缩放
    SDL_Texture* ex = expandWas_.GetFrame(0) ? expandWas_.GetFrame(0)->tex : nullptr;
    if (ex)
    {
        const WasFrame* ef = expandWas_.GetFrame(0);
        SDL_Rect src{ 0, 0, ef->width, ef->height };
        SDL_Rect dst{ windowX + 376, windowY + 220, ef->width, ef->height };
        UiDraw::Blit(renderer_, ex, &src, &dst);
    }
    else DrawLabel(recordVisible_ ? ">" : "<", windowX + 376, windowY + 220, 13, 37, kGold, 14, true);
}

void StallWindow::DrawSellTab()
{
    // 旧区域框
    DrawLabel("出售", windowX + 16, windowY + 58, 0, 0, kGold, 12, false);
    // 道具网格 4x6
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 6; ++c)
            DrawCell(20 + c * 51, 116 + r * 51, 51, 51);
    int itemBase = itemPage_ * 24;
    int mouseX = 0, mouseY = 0;
    inputs::Mouse(&mouseX, &mouseY);
    for (int i = 0; i < 24 && itemBase + i < (int)snap_.items.size(); ++i)
    {
        const auto& it = snap_.items[itemBase + i];
        int c = i % 6, r = i / 6;
        const int cx = windowX + 20 + c * 51, cy = windowY + 116 + r * 51;
        DrawItemIcon(it.name, 20 + c * 51 + 4, 116 + r * 51 + 4, 44, 44);
        if (it.count > 1)
        {
            char b[16];
            std::snprintf(b, sizeof b, "%d", it.count);
            DrawLabel(b, windowX + 20 + c * 51 + 28, windowY + 116 + r * 51 + 34, 22, 14, SDL_Color{255,245,180,255}, 11, false);
        }
        // lua 物品网格2:子前显示：选中 selectframe 在前、悬停 high_light_frame 在后
        if (selKind_ == 1 && selIndex_ == i) DrawOverlay(selectFrame_, 20 + c * 51, 116 + r * 51);
        if (mouseX >= cx && mouseX < cx + 51 && mouseY >= cy && mouseY < cy + 51)
            DrawOverlay(highlightFrame_, 20 + c * 51, 116 + r * 51);
    }
    // 召唤网格 1x6
    for (int c = 0; c < 6; ++c) DrawCell(20 + c * 51, 348, 51, 51);
    int sumBase = summonPage_ * 6;
    for (int i = 0; i < 6 && sumBase + i < (int)snap_.summons.size(); ++i)
    {
        const auto& s = snap_.summons[sumBase + i];
        DrawSummonFace(s.originShape > 0 ? s.originShape : s.shape, 20 + i * 51 + 8, 348 + 8, 35, 35);
    }
    if (summonPage_ > 0 && upWas_.GetFrame(0))
    {
        SDL_Rect src{ 0, 0, upWas_.GetWidth(), upWas_.GetHeight() };
        SDL_Rect dst{ windowX + 362, windowY + 348, 20, 20 };
        UiDraw::Blit(renderer_, upWas_.GetFrame(0)->tex, &src, &dst);
    }
    else DrawLabel("▲", windowX + 362, windowY + 348, 20, 20, kGold, 12, true);
    if ((summonPage_ + 1) * 6 < (int)snap_.summons.size() && downWas_.GetFrame(0))
    {
        SDL_Rect src{ 0, 0, downWas_.GetWidth(), downWas_.GetHeight() };
        SDL_Rect dst{ windowX + 362, windowY + 385, 20, 20 };
        UiDraw::Blit(renderer_, downWas_.GetFrame(0)->tex, &src, &dst);
    }
    else DrawLabel("▼", windowX + 362, windowY + 385, 20, 20, kGold, 12, true);

    // 选中对象框 (22,411) 58x55
    DrawCell(22, 411, 58, 55);
    if (selKind_ == 1) DrawItemIcon(selObj_.name, 26, 415, 50, 47);
    else if (selKind_ == 2)
        DrawSummonFace(selObj_.originShape > 0 ? selObj_.originShape : selObj_.shape, 29, 416, 44, 44);

    // 单价 (128,415) / 总价 (128,441) / 现金 (128,467)
    SDL_Texture* box = boxWas_.GetFrame(0) ? boxWas_.GetFrame(0)->tex : nullptr;
    if (box)
        for (int y : { 415, 441, 467 })
            UiDraw::NineSlice(renderer_, box, boxWas_.GetWidth(), boxWas_.GetHeight(),
                              windowX + 128, windowY + y, 162, 20, 5);
    DrawBox(sellPriceBox_.get());
    // 数量文本 (22,470,57,20) — lua 是输入框显示当前数量，这里只读显示
    if (box)
        UiDraw::NineSlice(renderer_, box, boxWas_.GetWidth(), boxWas_.GetHeight(),
                          windowX + 22, windowY + 470, 57, 20, 5);
    if (selKind_ != 0)
    {
        char b[32];
        std::snprintf(b, sizeof b, "%d", selCount_);
        DrawLabel(b, windowX + 25, windowY + 470, 51, 20, kWhite, 14, true);
    }
    ParseMouse();
    const long long total = unitPrice_ * selCount_;
    DrawLabel(ShopFormatMoney(total).c_str(), windowX + 131, windowY + 441, 156, 20, ShopMoneyColor(total), 14, false);
    DrawLabel(ShopFormatMoney(snap_.silver).c_str(), windowX + 131, windowY + 467, 156, 20, ShopMoneyColor(snap_.silver), 14, false);

    const bool listed = selKind_ != 0 && selObj_.price > 0;
    DrawButton(300, 412, 50, listed ? "下架" : "上架");
    DrawButton(300, 438, 50, "更新", listed);
    DrawButton(300, 464, 50, "预览");
}

void StallWindow::DrawBuyTab()
{
    SDL_Texture* box = boxWas_.GetFrame(0) ? boxWas_.GetFrame(0)->tex : nullptr;
    auto drawBoxAt = [&](int x, int y, int w, int h, int border = 5) {
        if (box) UiDraw::NineSlice(renderer_, box, boxWas_.GetWidth(), boxWas_.GetHeight(),
                                   windowX + x, windowY + y, w, h, border);
        else UiDraw::Frame(renderer_, windowX + x, windowY + y, w, h, 140, 115, 80);
    };
    // 搜索框/三行金额/数量/等级框
    drawBoxAt(158, 265, 141, 20);
    drawBoxAt(65, 301, 130, 20);
    drawBoxAt(65, 324, 130, 20);
    drawBoxAt(65, 347, 130, 20);
    drawBoxAt(206, 347, 54, 20);
    drawBoxAt(302, 301, 61, 20);
    drawBoxAt(22, 119, 130, 169);
    drawBoxAt(157, 119, 208, 138);
    // 列表框标题.tcp (299×20)：lua 取拉伸图像_宽度(…,130/208)，p1/p2=25，高度保持原图 20
    if (titleWas_.GetFrame(0))
    {
        const WasFrame* tf = titleWas_.GetFrame(0);
        UiDraw::StretchWidth(renderer_, tf->tex, tf->width, tf->height,
                             windowX + 22, windowY + 119, 130, 25, 25);
        UiDraw::StretchWidth(renderer_, tf->tex, tf->width, tf->height,
                             windowX + 157, windowY + 119, 208, 25, 25);
    }
    int mouseX = 0, mouseY = 0;
    inputs::Mouse(&mouseX, &mouseY);
    // 树形列表（lua GUI树形列表：选中蓝条 (0,0,240,128)、焦点悬停黄条 (255,255,0,128)，白字）
    SDL_Rect treeClip{ windowX + 24, windowY + 142, 106, 140 };
    SDL_RenderSetClipRect(renderer_, &treeClip);
    for (int i = treeScroll_; i < (int)tree_.size() && i < treeScroll_ + 7; ++i)
    {
        const int y = windowY + 140 + (i - treeScroll_) * 20;
        const auto& tr = tree_[i];
        const bool inTreeBox = mouseX >= windowX + 24 && mouseX < windowX + 24 + 106 &&
                               mouseY >= windowY + 142 && mouseY < windowY + 142 + 140;
        const bool hover = inTreeBox && mouseY >= y && mouseY < y + 20;
        if (i == selTreeIdx_)
        {
            SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(renderer_, 0, 0, 240, 128);
            SDL_Rect r{ windowX + 24, y, 106, 20 };
            SDL_RenderFillRect(renderer_, &r);
        }
        if (hover)
        {
            SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(renderer_, 255, 255, 0, 128);
            SDL_Rect r{ windowX + 24, y, 106, 20 };
            SDL_RenderFillRect(renderer_, &r);
        }
        if (tr.isCategory)
        {
            DrawLabel(categoryOpen_[tr.category] ? "-" : "+", windowX + 28, y, 16, 20, kWhite, 14, true);
            DrawLabel(tr.category.c_str(), windowX + 46, y, 84, 20, kWhite, 13, false);
        }
        else
        {
            DrawLabel(tr.label.c_str(), windowX + 46, y, 84, 20, kWhite, 13, false);
        }
    }
    SDL_RenderSetClipRect(renderer_, nullptr);
    // 物品列表（lua GUI列表：选中蓝条 / 悬停黄条）
    SDL_Rect listClip{ windowX + 161, windowY + 142, 184, 112 };
    SDL_RenderSetClipRect(renderer_, &listClip);
    for (int i = itemScroll_; i < (int)itemNames_.size() && i < itemScroll_ + 6; ++i)
    {
        const int y = windowY + 140 + (i - itemScroll_) * 20;
        const bool inListBox = mouseX >= windowX + 159 && mouseX < windowX + 159 + 184 &&
                               mouseY >= windowY + 138 && mouseY < windowY + 138 + 117;
        const bool hover = inListBox && mouseY >= y && mouseY < y + 20;
        if (itemNames_[i] == selItemName_)
        {
            SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(renderer_, 0, 0, 240, 128);
            SDL_Rect r{ windowX + 159, y, 184, 20 };
            SDL_RenderFillRect(renderer_, &r);
        }
        if (hover)
        {
            SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(renderer_, 255, 255, 0, 128);
            SDL_Rect r{ windowX + 159, y, 184, 20 };
            SDL_RenderFillRect(renderer_, &r);
        }
        DrawLabel(itemNames_[i].c_str(), windowX + 164, y, 180, 20, kWhite, 13, false);
    }
    SDL_RenderSetClipRect(renderer_, nullptr);
    // 搜索按钮 / 输入框
    DrawButton(321, 261, 50, "搜索");
    DrawBox(searchBox_.get());
    // 选中对象框 (204,287) 58x55
    DrawCell(204, 287, 58, 55);
    if (!selItemName_.empty()) DrawItemIcon(selItemName_, 208, 291, 50, 47);
    // 标签 / 输入框
    static const std::pair<const char*, std::pair<int, int>> kLabels[] = {
        { "列表", { 71, 121 } }, { "详细物品", { 227, 121 } },
        { "单 价", { 22, 302 } }, { "总 价", { 22, 325 } }, { "现 金", { 22, 349 } }, { "等 级", { 260, 303 } },
    };
    for (const auto& kv : kLabels)
        DrawLabel(kv.first, windowX + kv.second.first, windowY + kv.second.second, 0, 0, kGold, 14, false);
    DrawBox(buyPriceBox_.get());
    DrawBox(buyCountBox_.get());
    ParseMouse();
    const long long total = buyUnit_ * buyCount_;
    DrawLabel(ShopFormatMoney(total).c_str(), windowX + 68, windowY + 324, 126, 20, ShopMoneyColor(total), 14, false);
    DrawLabel(ShopFormatMoney(snap_.silver).c_str(), windowX + 68, windowY + 347, 126, 20, ShopMoneyColor(snap_.silver), 14, false);
    DrawLabel("--", windowX + 305, windowY + 301, 57, 20, kWhite, 14, true);
    // 收购网格 2x6 @(24,375)
    for (int r = 0; r < 2; ++r)
        for (int c = 0; c < 6; ++c)
            DrawCell(24 + c * 51, 375 + r * 51, 51, 51);
    for (int i = 0; i < (int)snap_.buys.size() && i < 12; ++i)
    {
        int c = i % 6, r = i / 6;
        const auto& o = snap_.buys[i];
        const int cx = windowX + 24 + c * 51, cy = windowY + 375 + r * 51;
        DrawItemIcon(o.name, 24 + c * 51 + 4, 375 + r * 51 + 4, 44, 44);
        char b[24];
        std::snprintf(b, sizeof b, "%d", o.count);
        DrawLabel(b, windowX + 24 + c * 51 + 26, windowY + 375 + r * 51 + 34, 22, 14, SDL_Color{255,245,180,255}, 11, false);
        // lua 商店网格:子前显示：选中 selectframe 在前、悬停 high_light_frame 在后
        if (i == selOrder_) DrawOverlay(selectFrame_, 24 + c * 51, 375 + r * 51);
        if (mouseX >= cx && mouseX < cx + 51 && mouseY >= cy && mouseY < cy + 51)
            DrawOverlay(highlightFrame_, 24 + c * 51, 375 + r * 51);
    }
    DrawButton(282, 343, 50, "收购");
}

void StallWindow::DrawRecordPanel()
{
    if (!recordVisible_) return;
    const int rx = windowX + kRecX, ry = windowY + kRecY;
    SDL_Texture* base = panelBase_.GetFrame(0) ? panelBase_.GetFrame(0)->tex : nullptr;
    SDL_Texture* flower = panelFlower_.GetFrame(0) ? panelFlower_.GetFrame(0)->tex : nullptr;
    // 记录面板是独立 271×450 经典红木窗口（在总窗右侧）
    if (flower)
    {
        SDL_Rect src{ 0, 0, std::min(kRecW - 6, panelFlower_.GetWidth()), std::min(kRecH - 3, panelFlower_.GetHeight()) };
        SDL_Rect dst{ rx + 3, ry, kRecW - 6, kRecH - 3 };
        UiDraw::Blit(renderer_, flower, &src, &dst);
    }
    if (base)
        UiDraw::NineSliceTiled(renderer_, base, panelBase_.GetWidth(), panelBase_.GetHeight(),
                               rx, ry, kRecW, kRecH, 110, 110, 50, 50, 45);
    else
    {
        UiDraw::Fill(renderer_, rx, ry, kRecW, kRecH, 42, 28, 18, 245);
        UiDraw::Frame(renderer_, rx, ry, kRecW, kRecH, 190, 160, 110);
    }
    SDL_Texture* box = boxWas_.GetFrame(0) ? boxWas_.GetFrame(0)->tex : nullptr;
    if (box)
    {
        UiDraw::NineSlice(renderer_, box, boxWas_.GetWidth(), boxWas_.GetHeight(), rx + 1, ry, 269, 139, 5);
        UiDraw::NineSlice(renderer_, box, boxWas_.GetWidth(), boxWas_.GetHeight(), rx + 1, ry + 140, 269, 308, 5);
    }
    // 列表框标题.tcp 原图 299×20：lua 取拉伸图像_宽度(…,271)，保持高 20、p1/p2=25
    if (titleWas_.GetFrame(0))
    {
        const WasFrame* tf = titleWas_.GetFrame(0);
        UiDraw::StretchWidth(renderer_, tf->tex, tf->width, tf->height, rx, ry, 271, 25, 25);
        UiDraw::StretchWidth(renderer_, tf->tex, tf->width, tf->height, rx, ry + 140, 271, 25, 25);
    }
    DrawLabel("摊位广告", rx + 104, ry + 1, 0, 0, kGold, 14, false);
    DrawLabel("交易记录", rx + 104, ry + 141, 0, 0, kGold, 14, false);
    if (adText_) adText_->Draw(renderer_, rx + 3, ry + 20);
    if (recordText_) recordText_->Draw(renderer_, rx + 3, ry + 160);
    // 更改广告小按钮 (218,118,40)
    SDL_Texture* sb = smallBtnWas_.GetFrame(0) ? smallBtnWas_.GetFrame(0)->tex : nullptr;
    if (sb)
        UiDraw::NineSlice(renderer_, sb, smallBtnWas_.GetWidth(), smallBtnWas_.GetHeight(), rx + 218, ry + 118, 40, 17, 8);
    else
        UiDraw::Fill(renderer_, rx + 218, ry + 118, 40, 17, 92, 68, 42, 230);
    DrawLabel("更改", rx + 218, ry + 118, 40, 17, kGold, 13, true);
}

void StallWindow::Render()
{
    if (!IsOpen() || !renderer_) return;
    DrawPanelBase();
    if (sellTab_) DrawSellTab();
    else DrawBuyTab();
    DrawRecordPanel();
}