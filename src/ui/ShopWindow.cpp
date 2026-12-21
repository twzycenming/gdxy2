// ============================================================================
//  ShopWindow.cpp -- 多宝阁（lua 界面\窗口\商城\多宝商城.lua）
//  布局/素材/字号逐项照 lua，见 ShopWindow.h 顶部注释
// ============================================================================

#include "ui/ShopWindow.h"

#include "TextRender.h"
#include "core/ItemLibrary.hpp"
#include "core/ItemStore.hpp"
#include "core/ShopLibrary.hpp"
#include "ui/ItemTip.h"
#include "ui/UiDraw.h"
#include "ui/NoticeWindow.h"
#include "utils.hpp"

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

// lua 颜色：红木金 (187,165,75)；默认文字 (240,230,190)
const SDL_Color kGold { 187, 165, 75, 255 };
const SDL_Color kText { 240, 230, 190, 255 };
const SDL_Color kGreen{  90, 240,  90, 255 };
const SDL_Color kWhite{ 255, 255, 255, 255 };

// 富文本仅需 #G/#W（价格行），逐段按 lua 的 #G%s#W 顺序画
void DrawMarkup(SDL_Renderer* r, const std::string& s, int x, int y, int size, SDL_Color defColor)
{
    SDL_Color cur = defColor;
    std::string buf;
    auto flush = [&](int& cx) {
        if (buf.empty()) return;
        TextStyle st;
        st.size = size;
        st.bold = false;
        st.color = cur;
        st.shadow = true;
        TextRender::Get().Draw(buf, cx, y, st);
        cx += TextRender::Get().Width(buf, size, false);
        buf.clear();
    };

    int cx = x;
    for (size_t i = 0; i < s.size(); )
    {
        if (s[i] == '#' && i + 1 < s.size())
        {
            const char n = s[i + 1];
            if (n == 'G') { flush(cx); cur = kGreen; i += 2; continue; }
            if (n == 'W') { flush(cx); cur = kWhite; i += 2; continue; }
            if (n == 'Y') { flush(cx); cur = SDL_Color{255,230,90,255}; i += 2; continue; }
            if (n == 'R') { flush(cx); cur = SDL_Color{255,90,90,255};  i += 2; continue; }
            if (n == 'B') { flush(cx); cur = SDL_Color{120,200,255,255};i += 2; continue; }
            if (n == '#') { buf += '#'; i += 2; continue; }
        }
        buf += s[i];
        ++i;
    }
    flush(cx);
}
} // namespace

ShopWindow::ShopWindow() = default;

ShopWindow::~ShopWindow()
{
    for (auto& kv : icons_)
        if (kv.second) kv.second->Release();
    icons_.clear();
    iconMissing_.clear();

    flowerWas_.Destroy();
    panelWas_.Destroy();
    tabWas_.Destroy();
    smallBtnWas_.Destroy();
    listBgWas_.Destroy();
    tabBarWas_.Destroy();
    closeWas_.Destroy();
    cellWas_.Destroy();
    hotWas_.Destroy();
    arrowLWas_.Destroy();
    arrowRWas_.Destroy();
    tipWas_.Destroy();
}

bool ShopWindow::Init(SDL_Renderer* r, const RoleInfo* role, int screenW, int screenH)
{
    renderer = r;
    role_ = role;
    if ((screenW <= 0 || screenH <= 0) && renderer)
        SDL_GetRendererOutputSize(renderer, &screenW, &screenH);

    uid_ = role_ ? (long long)role_->DBNum("uid") : 0;

    std::vector<uint8_t> bytes;
    auto load = [&](const char* rel, Was& was) {
        bytes.clear();
        if (ReadLooseRes(rel, bytes)) return was.LoadFromMemory(renderer, bytes.data(), bytes.size());
        Log("[SHOP] 素材缺失: %s\n", rel);
        return false;
    };

    bool ok = true;
    ok &= load("gires4/经典红木/窗口底图/普通界面花.tcp", flowerWas_);
    ok &= load("gires4/经典红木/窗口底图/普通界面底.tcp", panelWas_);
    ok &= load("gires4/经典红木/元件按钮/标签.tcp",           tabWas_);
    ok &= load("gires4/经典红木/元件按钮/小按钮.tcp",         smallBtnWas_);
    ok &= load("gires4/经典红木/元件按钮/列表框底图.tcp",     listBgWas_);
    ok &= load("gires4/经典红木/元件按钮/标签栏底图.tcp",     tabBarWas_);
    ok &= load("gires4/经典红木/窗口底图/关闭按钮.tcp",       closeWas_);
    ok &= load("gires4/经典红木/窗口底图/简单面板.tcp",       cellWas_);
    ok &= load("gires/common/商城/多宝_热卖.tcp",             hotWas_);
    load("gires4/经典红木/元件按钮/左键按钮.tcp", arrowLWas_);
    load("gires4/经典红木/元件按钮/右键按钮.tcp", arrowRWas_);
    load("gires4/经典红木/元件按钮/透明框_2.tcp", tipWas_);
    hasAssets_ = ok;

    Log("[SHOP] 素材 花=%dx%d 底=%dx%d 标签=%dx%d(%d帧) 小按钮=%dx%d(%d帧) 列表框=%dx%d 关闭=%dx%d 简单面板=%dx%d 热卖=%dx%d\n",
        flowerWas_.GetWidth(), flowerWas_.GetHeight(),
        panelWas_.GetWidth(), panelWas_.GetHeight(),
        tabWas_.GetWidth(), tabWas_.GetHeight(), tabWas_.GetTotalFrames(),
        smallBtnWas_.GetWidth(), smallBtnWas_.GetHeight(), smallBtnWas_.GetTotalFrames(),
        listBgWas_.GetWidth(), listBgWas_.GetHeight(),
        closeWas_.GetWidth(), closeWas_.GetHeight(),
        cellWas_.GetWidth(), cellWas_.GetHeight(),
        hotWas_.GetWidth(), hotWas_.GetHeight());

    // lua: 置坐标((800-736)//2,(600-485)//2)
    windowX = (screenW - kPanelW) / 2;
    windowY = (screenH - kPanelH) / 2;
    if (windowY < 0) windowY = 0;

    Layout();
    EnsureXianYu();
    Open();
    return true;
}

void ShopWindow::Layout()
{
    // 分类标签：x = 42 + i*72，y=26，命中区 70x41（绘制按选中态 41/32 高，见 Render）
    if ((int)tabBtns_.size() != ShopCategoryCount())
    {
        tabBtns_.clear();
        for (int i = 0; i < ShopCategoryCount(); ++i)
        {
            auto b = std::make_unique<WasButton>();
            b->InitFromSprite(renderer, &tabWas_);
            b->SetStretch(true, 10);          // 标签底图九宫拉伸（命中区固定，绘制见 Render）
            b->SetFrameForState(0, 0, 0, 0);  // 标签只有一帧底图，选中态靠绘制高度区分
            b->OnPress = [this, i]() {
                cat_ = i;
                page_ = 1;
                Log("[SHOP] 切分类 → %s（%d 件）\n", ShopCategoryName(cat_), ShopItemCount(cat_));
            };
            tabBtns_.push_back(std::move(b));
        }
    }
    for (int i = 0; i < (int)tabBtns_.size(); ++i)
        tabBtns_[i]->SetBounds(windowX + 42 + i * 72, windowY + 26, 70, 41);

    // 每页 9 件（3 列 3 行），列表原点 (20,100)
    if (buyBtns_.empty())
    {
        for (int i = 0; i < ItemsPerPage(); ++i)
        {
            auto b = std::make_unique<WasButton>();
            b->InitFromSprite(renderer, &smallBtnWas_);
            b->SetStretch(true, 8);
            b->SetFrameForState(0, 0, 0, 0);
            b->SetText("购 买", 13, kGold, false, TextAlign::Center);
            b->OnPress = [this, i]() {
                const int idx = (page_ - 1) * ItemsPerPage() + i;
                ShopItemView v;
                if (ShopItemInfo(cat_, idx, v))
                {
                    Log("[SHOP] 点击购买 分类=%s 第%d件 %s 价格=%d\n",
                        ShopCategoryName(cat_), idx + 1, v.name, v.price);
                    if (OnBuy) OnBuy(cat_, idx);
                }
            };
            buyBtns_.push_back(std::move(b));
        }
    }
    for (int i = 0; i < (int)buyBtns_.size(); ++i)
    {
        const int col = i % 3, row = i / 3;
        buyBtns_[i]->SetBounds(windowX + 20 + col * 234 + 93, windowY + 100 + row * 100 + 69, 51, 17);
    }

    // 底部按钮：首页(256,436,34) 末页(393,436,34) 上一页(290,435) 下一页(373,435)
    if (pageBtns_.empty())
    {
        auto b = std::make_unique<WasButton>();
        b->InitFromSprite(renderer, &smallBtnWas_);
        b->SetStretch(true, 8);
        b->SetFrameForState(0, 0, 0, 0);
        b->SetText("首页", 13, kGold, false, TextAlign::Center);
        b->OnPress = [this]() { page_ = 1; ClampPage(); Log("[SHOP] 翻页 → %d/%d\n", page_, PageCount()); };
        pageBtns_.push_back(std::move(b));

        b = std::make_unique<WasButton>();
        b->InitFromSprite(renderer, &smallBtnWas_);
        b->SetStretch(true, 8);
        b->SetFrameForState(0, 0, 0, 0);
        b->SetText("末页", 13, kGold, false, TextAlign::Center);
        b->OnPress = [this]() { page_ = PageCount(); ClampPage(); Log("[SHOP] 翻页 → %d/%d\n", page_, PageCount()); };
        pageBtns_.push_back(std::move(b));

        b = std::make_unique<WasButton>();
        b->InitFromSprite(renderer, &arrowLWas_);
        b->SetStretch(true, 0);
        b->SetFrameForState(0, 0, 0, 0);
        b->OnPress = [this]() { page_ -= 1; ClampPage(); Log("[SHOP] 翻页 → %d/%d\n", page_, PageCount()); };
        pageBtns_.push_back(std::move(b));

        b = std::make_unique<WasButton>();
        b->InitFromSprite(renderer, &arrowRWas_);
        b->SetStretch(true, 0);
        b->SetFrameForState(0, 0, 0, 0);
        b->OnPress = [this]() { page_ += 1; ClampPage(); Log("[SHOP] 翻页 → %d/%d\n", page_, PageCount()); };
        pageBtns_.push_back(std::move(b));
    }
    pageBtns_[0]->SetBounds(windowX + 256, windowY + 436, 34, 17);
    pageBtns_[1]->SetBounds(windowX + 393, windowY + 436, 34, 17);
    pageBtns_[2]->SetBounds(windowX + 290, windowY + 435,
                           arrowLWas_.GetWidth() > 0 ? arrowLWas_.GetWidth() : 41,
                           arrowLWas_.GetHeight() > 0 ? arrowLWas_.GetHeight() : 31);
    pageBtns_[3]->SetBounds(windowX + 373, windowY + 435,
                           arrowRWas_.GetWidth() > 0 ? arrowRWas_.GetWidth() : 41,
                           arrowRWas_.GetHeight() > 0 ? arrowRWas_.GetHeight() : 31);

    // 关闭按钮：命中区沿用 lua 的 30x25，绘制按素材实际尺寸
    if (!closeBtn_)
    {
        closeBtn_ = std::make_unique<WasButton>();
        closeBtn_->InitFromSprite(renderer, &closeWas_);
        closeBtn_->SetFrameForState(0, 0, 0, 0);
        closeBtn_->SetStretch(true, 0);           // 原图直贴到 drawRect
        closeBtn_->OnPress = [this]() { Close(); };
    }
    closeBtn_->SetBounds(windowX + kPanelW - 25, windowY, 30, 25);
    closeBtn_->SetDrawRect(windowX + kPanelW - 25, windowY,
                           closeWas_.GetWidth() > 0 ? closeWas_.GetWidth() : 24,
                           closeWas_.GetHeight() > 0 ? closeWas_.GetHeight() : 23);
}

void ShopWindow::OnMove()
{
    // 拖动时 windowX/windowY 已由 UIWindow 更新，这里重排所有依赖窗口坐标的命中/绘制矩形
    Layout();
}

void ShopWindow::EnsureXianYu()
{
    if (uid_ <= 0)
    {
        xianyu_ = 0;
        Log("[SHOP] 角色没有 uid，仙玉按 0 处理\n");
        return;
    }
    long long v = 0;
    ItemStore::EnsureAccount(uid_, &v);
    xianyu_ = v;
    Log("[SHOP] uid=%lld 仙玉=%lld\n", uid_, xianyu_);
}

void ShopWindow::OpenShop()
{
    if (!isOpen)
    {
        Open();
    }
    Layout();
    page_ = 1;
    cat_  = 0;
    EnsureXianYu();
    Log("[SHOP] 打开多宝阁 分类=%d 个 当前位置=(%d,%d)\n", ShopCategoryCount(), windowX, windowY);
    for (int i = 0; i < ShopCategoryCount(); ++i)
        Log("[SHOP]   分类%d %s 商品=%d 件\n", i + 1, ShopCategoryName(i), ShopItemCount(i));
}

void ShopWindow::NotifyPurchaseDone()
{
    EnsureXianYu();
}

void ShopWindow::ShowToast(const std::string& msg, int ms)
{
    // lua 口径：窗口层:提示窗口(str) → 屏幕中央公共提示弹窗（+ sound/addon/sysmsg.wav）
    //   面板顶部那行「瞧一瞧看一看…」是 lua 固定的提示底文，不再被 toast 覆盖。
    (void)ms;
    toast_.clear();
    toastUntil_ = 0;
    if (msg.empty()) return;
    Log("[SHOP] 提示: %s\n", msg.c_str());
    NoticeWindow::Get().Add(msg);
}

int ShopWindow::PageCount() const
{
    const int n = ShopItemCount(cat_);
    if (n <= 0) return 1;
    return (n + ItemsPerPage() - 1) / ItemsPerPage();
}

void ShopWindow::ClampPage()
{
    const int pc = PageCount();
    if (page_ < 1) page_ = 1;
    if (page_ > pc) page_ = pc;
}

SDL_Texture* ShopWindow::ItemIcon(int itemId)
{
    if (itemId <= 0 || !renderer) return nullptr;
    auto it = icons_.find(itemId);
    if (it != icons_.end())
        return it->second ? it->second->AcquireTexture(renderer) : nullptr;
    if (iconMissing_.count(itemId)) return nullptr;

    const std::string rel = ItemIconRelPath(itemId);
    Image* img = Image::CreateFromFile(ResDataPathGbk(rel.c_str()).c_str());
    if (!img)
    {
        iconMissing_[itemId] = true;
        Log("[SHOP] 图标缺失: %s\n", rel.c_str());
        return nullptr;
    }
    icons_[itemId] = img;
    return img->AcquireTexture(renderer);
}

bool ShopWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kPanelW &&
           my >= windowY && my < windowY + kPanelH;
}

bool ShopWindow::IsDragArea(int mx, int my) const
{
    // 全窗空白可拖（lua 窗口口径）；标签/商品格/按钮会认领按下
    return IsInWindow(mx, my);
}

bool ShopWindow::HandleEvent(const SDL_Event& e)
{
    bool consumed = UIWindow::HandleEvent(e);
    if (!IsOpen()) return consumed;
    if (!IsActive()) return consumed;

    // 分类/购买/翻页/关闭统一交给 WasButton：状态、命中、点击都只维护一处
    if (e.type == SDL_MOUSEMOTION)
    {
        const int mx = e.motion.x, my = e.motion.y;
        for (auto& b : tabBtns_)  if (b) b->HandleEventAt(e, mx, my);
        for (auto& b : buyBtns_)  if (b) b->HandleEventAt(e, mx, my);
        for (auto& b : pageBtns_) if (b) b->HandleEventAt(e, mx, my);
        if (closeBtn_) closeBtn_->HandleEventAt(e, mx, my);

        mouseX_ = mx;
        mouseY_ = my;
        hoverItem_ = -1;

        // lua 商品格 r[n].获得鼠标：鼠标在商品图标（格内 (10,10) 70x70）上才提示
        const int start = (page_ - 1) * ItemsPerPage();
        for (int i = 0; i < ItemsPerPage(); ++i)
        {
            ShopItemView v;
            if (!ShopItemInfo(cat_, start + i, v)) break;
            const int col = i % 3, row = i / 3;
            const int ix = windowX + 20 + col * 234 + 10;
            const int iy = windowY + 100 + row * 100 + 10;
            if (mouseX_ >= ix && mouseX_ < ix + 70 &&
                mouseY_ >= iy && mouseY_ < iy + 70)
            {
                hoverItem_ = i;
                break;
            }
        }
        return consumed;
    }

    if ((e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) &&
        e.button.button == SDL_BUTTON_LEFT)
    {
        const int mx = e.button.x, my = e.button.y;
        bool hit = false;
        for (auto& b : tabBtns_)  if (b) hit |= b->HandleEventAt(e, mx, my);
        for (auto& b : buyBtns_)  if (b) hit |= b->HandleEventAt(e, mx, my);
        for (auto& b : pageBtns_) if (b) hit |= b->HandleEventAt(e, mx, my);
        if (closeBtn_) hit |= closeBtn_->HandleEventAt(e, mx, my);

        if (e.type == SDL_MOUSEBUTTONDOWN && IsInWindow(mx, my))
        {
            if (!hit) KeepPendingDrag();      // 空白处：这一下照样能拖窗
            consumed = true;
        }
        return consumed || hit;
    }

    return consumed;
}

void ShopWindow::DrawWindowBg()
{
    // lua: 普通界面花 取区域(0,0,w-6,h-3) @ (3,0)
    SDL_Texture* flower = flowerWas_.GetFrame(0) ? flowerWas_.GetFrame(0)->tex : nullptr;
    if (flower)
    {
        SDL_Rect src{ 0, 0, kPanelW - 6, kPanelH - 3 };
        SDL_Rect dst{ windowX + 3, windowY, kPanelW - 6, kPanelH - 3 };
        UiDraw::Blit(renderer, flower, &src, &dst);
    }
    SDL_Texture* panel = panelWas_.GetFrame(0) ? panelWas_.GetFrame(0)->tex : nullptr;
    if (panel)
        // lua 资源.lua：普通界面底 p1=110,p2=110,p3=50,p4=50，左右中段从 y=45 起平铺
        UiDraw::NineSliceTiled(renderer, panel, panelWas_.GetWidth(), panelWas_.GetHeight(),
                               windowX, windowY, kPanelW, kPanelH, 110, 110, 50, 50, 45);
    else
    {
        UiDraw::Fill(renderer, windowX, windowY, kPanelW, kPanelH, 40, 28, 20, 245);
        UiDraw::Frame(renderer, windowX, windowY, kPanelW, kPanelH, 200, 170, 120);
    }
    // 标题在 Render 末尾统一画（避免被标签栏贴图盖住）
}

void ShopWindow::Render()
{
    if (!isOpen || !renderer) return;

    DrawWindowBg();

    // 标签栏底图：拉伸宽 700 @ (19,61)
    SDL_Texture* tabBar = tabBarWas_.GetFrame(0) ? tabBarWas_.GetFrame(0)->tex : nullptr;
    if (tabBar)
        UiDraw::NineSlice(renderer, tabBar, tabBarWas_.GetWidth(), tabBarWas_.GetHeight(),
                          windowX + 19, windowY + 61, 700, tabBarWas_.GetHeight(), 10);

    // 提示文本 (21,82,600,20)：lua 里是固定底文，购买结果改由中央公共提示框弹
    TextStyle hint;
    hint.size = 14;
    hint.color = kText;
    const std::string hintText = "瞧一瞧看一看，这里有最时尚、最受欢迎的商品!";
    TextRender::Get().DrawIn(TextRender::StripMarkup(hintText), SDL_Rect{ windowX + 21, windowY + 82, 600, 20 }, hint);

    // 分类标签（lua 创建标签按钮：常态 标签.tcp frame1 拉伸 w×32 @ y-6；选中 w×41 @ y）
    const int activeTab = cat_;
    for (size_t i = 0; i < tabBtns_.size(); ++i)
    {
        const SDL_Rect& rc = tabBtns_[i]->GetRect();
        const bool sel = ((int)i == activeTab);
        // lua 界面\自定义.lua 创建标签按钮：
        //   命中框 (x, 26, 70, 41)
        //   选中态：标签.tcp 拉伸 70x41 @ y      （置中心(0,0)）
        //   未选中：标签.tcp 拉伸 70x32 @ y+6    （置中心(0,-6) → 显示坐标 y-(-6)=y+6，
        //           不是 y-6！未选中按钮整体沉在选中按钮下方）
        //   文字先在 70x41 画布垂直居中，随贴图一起偏移：选中 y，未选中 y+6
        if (tabWas_.GetFrame(0))
        {
            TextStyle t;
            t.size = 16;
            t.bold = true;
            t.color = kGold;
            t.align = TextAlign::Center;
            tabBtns_[i]->SetSelected(sel);
            tabBtns_[i]->SetDrawRect(rc.x, rc.y + (sel ? 0 : 6), rc.w, sel ? 41 : 32);
            tabBtns_[i]->ClearText();   // 背景与文字分开画，文字按 41 高框居中再随状态偏移
            tabBtns_[i]->Render();
            TextRender::Get().DrawIn(ShopCategoryName((int)i),
                                     SDL_Rect{ rc.x, rc.y + (sel ? 0 : 6), rc.w, 41 }, t);
        }
        else
        {
            UiDraw::Fill(renderer, rc.x, rc.y + (sel ? 0 : 6), rc.w, sel ? 41 : 32, 60, 44, 30, 230);
            TextStyle t;
            t.size = 16;
            t.bold = true;
            t.color = kGold;
            t.align = TextAlign::Center;
            TextRender::Get().DrawIn(ShopCategoryName((int)i),
                                     SDL_Rect{ rc.x, rc.y + (sel ? 0 : 6), rc.w, 41 }, t);
        }
    }

    // ---- 商品列表 (20,100) 697x299 ----
    SDL_Rect listClip{ windowX + 20, windowY + 100, 697, 299 };
    SDL_RenderSetClipRect(renderer, &listClip);

    const int start = (page_ - 1) * ItemsPerPage();
    for (int i = 0; i < ItemsPerPage(); ++i)
    {
        const int idx = start + i;
        ShopItemView v;
        if (!ShopItemInfo(cat_, idx, v)) break;

        const int col = i % 3, row = i / 3;
        const int cx = windowX + 20 + col * 234;
        const int cy = windowY + 100 + row * 100;

        // 简单面板 229x90
        SDL_Texture* cell = cellWas_.GetFrame(0) ? cellWas_.GetFrame(0)->tex : nullptr;
        if (cell)
            UiDraw::NineSlice(renderer, cell, cellWas_.GetWidth(), cellWas_.GetHeight(),
                              cx, cy, 229, 90, 12);
        else
            UiDraw::Fill(renderer, cx, cy, 229, 90, 56, 40, 28, 240);

        // 纯黑底格 81x79 @ (x+6,y+6)
        UiDraw::Fill(renderer, cx + 6, cy + 6, 81, 79, 0, 0, 0, 255);

        // 图标 70x70 @ (x+10,y+10)（lua 物品:到商城 → 图标 置拉伸(70,70)）
        const ItemDef* idef = ItemByName(v.name);
        const int itemId = idef ? idef->id : 0;
        SDL_Texture* icon = ItemIcon(itemId);
        if (icon)
        {
            SDL_Rect ib{ cx + 10, cy + 10, 70, 70 };
            UiDraw::Blit(renderer, icon, nullptr, &ib);
        }

        // 热卖标 @ (x+7,y+3)
        if (v.hot)
        {
            SDL_Texture* hot = hotWas_.GetFrame(0) ? hotWas_.GetFrame(0)->tex : nullptr;
            if (hot)
            {
                SDL_Rect hb{ cx + 7, cy + 3, hotWas_.GetWidth(), hotWas_.GetHeight() };
                UiDraw::Blit(renderer, hot, nullptr, &hb);
            }
        }

        // 名称 F14 @ (x+92,y+8)
        TextStyle name;
        name.size = 14;
        name.bold = false;
        name.color = kText;
        TextRender::Get().DrawIn(v.name, SDL_Rect{ cx + 92, cy + 8, 130, 20 }, name);

        // 价格 F13 @ (x+92,y+31)：「价格:#G%s#W仙玉」
        char priceBuf[96];
        snprintf(priceBuf, sizeof(priceBuf), "价格:#G%d#W仙玉", v.price);
        DrawMarkup(renderer, priceBuf, cx + 92, cy + 31, 13, kText);

        // 属性（lua 里没有画在格子上，这里不画，保持与 lua 一致）

        // 购买小按钮 小按钮.tcp 拉伸 51x17 @ (x+93,y+69)，统一走 WasButton（含文字）
        if (i < (int)buyBtns_.size())
        {
            if (smallBtnWas_.GetFrame(0))
            {
                buyBtns_[i]->Render();
            }
            else
            {
                TextStyle bl;
                bl.size = 13;
                bl.bold = false;
                bl.color = kGold;
                bl.align = TextAlign::Center;
                TextRender::Get().DrawIn("购 买", buyBtns_[i]->GetRect(), bl);
            }
        }
    }
    SDL_RenderSetClipRect(renderer, nullptr);

    // ---- 底部：仙玉 + 页数 ----
    SDL_Texture* listBg = listBgWas_.GetFrame(0) ? listBgWas_.GetFrame(0)->tex : nullptr;
    if (listBg)
    {
        // 仙玉数值框 100x22 @ (100,435)；页数框 66x23 @ (310,435)
        UiDraw::NineSlice(renderer, listBg, listBgWas_.GetWidth(), listBgWas_.GetHeight(),
                          windowX + 100, windowY + 435, 100, 22, 8);
        UiDraw::NineSlice(renderer, listBg, listBgWas_.GetWidth(), listBgWas_.GetHeight(),
                          windowX + 310, windowY + 435, 66, 23, 8);
    }
    else
    {
        UiDraw::Frame(renderer, windowX + 100, windowY + 435, 100, 22, 200, 170, 120);
        UiDraw::Frame(renderer, windowX + 310, windowY + 435, 66, 23, 200, 170, 120);
    }

    // JMZ「拥有仙玉」@ (30,435) —— 字模缺失，用同字号文字兜底
    TextStyle lab;
    lab.size = 14;
    lab.bold = false;
    lab.color = kGold;
    TextRender::Get().DrawIn("拥有仙玉", SDL_Rect{ windowX + 30, windowY + 435, 70, 20 }, lab);

    // 仙玉文本 (103,439,92,14)：lua 银两颜色(仙玉)
    TextStyle money;
    money.size = 14;
    money.bold = false;
    money.color = ShopMoneyColor(xianyu_);
    TextRender::Get().DrawIn(ShopFormatMoney(xianyu_),
                             SDL_Rect{ windowX + 103, windowY + 439, 92, 14 }, money);

    // 页数文本 (331,439,58,14)
    char pageBuf[32];
    snprintf(pageBuf, sizeof(pageBuf), "%d/%d", page_, PageCount());
    TextStyle pageStyle;
    pageStyle.size = 14;
    pageStyle.bold = false;
    pageStyle.color = kText;
    pageStyle.align = TextAlign::Center;
    TextRender::Get().DrawIn(pageBuf, SDL_Rect{ windowX + 331, windowY + 439, 58, 14 }, pageStyle);

    // 底部按钮：首页/末页 用 小按钮 拉伸 34x17；上一页/下一页 用 左右键按钮原图
    const char* pageLabels[2] = { "首页", "末页" };
    for (int i = 0; i < 2; ++i)
    {
        if (smallBtnWas_.GetFrame(0))
        {
            pageBtns_[i]->Render();
        }
        else
        {
            const SDL_Rect& rc = pageBtns_[i]->GetRect();
            UiDraw::Fill(renderer, rc.x, rc.y, rc.w, rc.h, 70, 50, 30, 240);
            TextStyle t;
            t.size = 13;
            t.color = kGold;
            t.align = TextAlign::Center;
            TextRender::Get().DrawIn(pageLabels[i], rc, t);
        }
    }
    pageBtns_[2]->Render();
    pageBtns_[3]->Render();

    // 关闭按钮（lua 创建红木关闭按钮）
    closeBtn_->Render();

    // 标题最后画：lua 的 HYF 字模在标签栏之上（标签命中 y=26 起，选中态贴图占 y=26..67，
    // 若先画标题会被标签压到，所以统一最后画）
    TextStyle title;
    title.size = 17;
    title.bold = true;
    title.color = SDL_Color{ 187, 165, 75, 255 };
    title.align = TextAlign::Center;
    TextRender::Get().DrawIn("多宝阁", SDL_Rect{ windowX, windowY + 4, kPanelW, 20 }, title);

    // 悬停提示最后画，压在单元格/按钮之上（lua 提示控件是独立窗口层）
    DrawItemTooltip();
}

void ShopWindow::DebugHoverItem(int idx)
{
    if (idx < 0 || idx >= ItemsPerPage()) return;
    const int col = idx % 3, row = idx / 3;
    const int ix = windowX + 20 + col * 234 + 10;
    const int iy = windowY + 100 + row * 100 + 10;
    mouseX_ = ix + 35;
    mouseY_ = iy + 35;
    hoverItem_ = idx;
    Log("[SHOP] 自检悬停 当前页第%d件 @ %d,%d\n", idx, mouseX_, mouseY_);
}

// lua 多宝商城.lua:58-62
//   商品格 获得鼠标 → self:物品提示(x + 30, y + 30, v)
//   v 来自 界面\数据\物品:到商城()，tooltip 显示 名称/描述/属性/图标
void ShopWindow::DrawItemTooltip()
{
    if (hoverItem_ < 0) return;

    const int idx = (page_ - 1) * ItemsPerPage() + hoverItem_;
    ShopItemView v;
    if (!ShopItemInfo(cat_, idx, v)) return;

    const ItemDef* idef = ItemByName(v.name);
    const std::string desc = (idef && idef->desc) ? idef->desc : "";
    const int iconId = idef ? idef->id : 0;

    int sw = 800, sh = 600;
    if (renderer) SDL_GetRendererOutputSize(renderer, &sw, &sh);   // 窗口缩放后按实时尺寸夹取

    ItemTip::Draw(renderer, tipWas_,
                  v.name, desc, v.attr ? v.attr : "",
                  iconId,
                  mouseX_ + 30, mouseY_ + 30,
                  sw, sh,
                  [this](int id) { return ItemIcon(id); });
}
