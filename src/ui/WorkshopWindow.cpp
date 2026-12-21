#include "ui/WorkshopWindow.h"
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
const int kW = 536;
const int kH = 542;
const int kCell = 52;          // lua: 物品栏-格子.tcp 原始 52x52，不做缩放
const int kBagX = 192;
const int kBagY = 296;
const int kBagStep = 51;       // lua: 51 步进，最后格与右边框重叠 1px

const char* kShopCat[5] = { "(帽子)", "(武器)", "(衣服)", "(鞋子)", "(项链)" };
const char* kProduce[5] = { "11~14级帽子", "11~14级武器", "11~14级衣服", "11~14级鞋子", "11~14级项链" };

// ---- 公式查询 文本组合 ----------------------------------------------------
// lua 炼化装备.lua / 炼器.lua：创建文本组合('文本组合', 345, 71, 155, 16)
//   组合本体 155x16，列表按钮在 (w-20, 0) = (135, 0)
//   弹出 (0, h=16) 155x120（纯黑 alpha 200），列表 (5, 5) 130x110
const int kComboX  = 345;
const int kComboY  = 71;
const int kComboW  = 155;
const int kComboH  = 16;
const int kArrowX  = 480;              // 345 + 135
const int kArrowY  = 71;
const int kPopupX  = 345;              // 弹出 (0, h) → 345, 87
const int kPopupY  = 87;
const int kPopupW  = 155;
const int kPopupH  = 120;
const int kPopupPad = 5;
const int kListW   = 130;
const int kListH   = 110;
const int kRowH    = 18;               // lua 列表默认行高（聊天栏 #list*18+7 同一口径）

struct FormulaDef
{
    const char* name;
    const char* cell[6];               // 提交格 1..6 的背景文字，nullptr = 不画
};

// 炼化装备.lua 公式数据
const FormulaDef kFormulaEnchant[] = {
    { "公式查询", { "装备\n\n武器", "?", "?", "?", "?", "?" } },
    { "炼化", { "装备\n\n武器", "内丹\n\n精华", "血玲\n珑",
               "九彩\n云龙\n珠", "九彩\n云龙\n珠", "九彩\n云龙\n珠" } },
    { "11级装备生产锻造", { "装备\n\n武器", "千年\n\n寒铁", "血玲\n珑", "--", "--", "--" } },
    { "12级装备生产锻造", { "11级\n\n武器", "天外\n\n飞石", "血玲\n珑", "--", "--", "--" } },
    { "13级装备生产锻造", { "12级\n\n武器", "盘古\n\n精铁", "血玲\n珑", "--", "--", "--" } },
    { "14级装备生产锻造", { "13级\n\n武器", "补天\n\n神石", "血玲\n珑", "--", "--", "--" } },
    { "高级装备重铸", { "高级\n\n装备", "补天\n\n神石", "内丹\n\n精华", "--", "--", "--" } },
};
const int kFormulaEnchantCount = (int)(sizeof(kFormulaEnchant) / sizeof(kFormulaEnchant[0]));

// 炼器.lua 公式数据（炼器页提交格 5 个）
const FormulaDef kFormulaForge[] = {
    { "公式查询", { "装备\n\n武器", "?", "?", "?", "?", nullptr } },
    { "开光", { "装备\n\n武器", "九玄\n\n仙玉", "--", "--", "--", nullptr } },
    { "炼器", { "装备\n\n武器", "落魂\n\n砂", "--", "--", "神工\n\n笔录", nullptr } },
};
const int kFormulaForgeCount = (int)(sizeof(kFormulaForge) / sizeof(kFormulaForge[0]));

// 提交格背景文字：lua 提交网格:置背景 → 灰字居中，行高 14
void DrawGreyCellText(const char* text, int x, int y, int w, int h)
{
    if (!text || !*text) return;
    std::vector<std::string> lines;
    const char* p = text;
    while (true)
    {
        const char* nl = strchr(p, '\n');
        lines.push_back(nl ? std::string(p, nl - p) : std::string(p));
        if (!nl) break;
        p = nl + 1;
    }

    const int lineH = 14;
    const int totalH = (int)lines.size() * lineH;
    int ly = y + (h - totalH) / 2;

    TextStyle st;
    st.size = 13;
    st.bold = false;
    st.align = TextAlign::Center;
    st.color = SDL_Color{ 153, 153, 153, 255 };
    for (const auto& line : lines)
    {
        if (!line.empty())
            TextRender::Get().DrawIn(line, SDL_Rect{ x, ly, w, lineH }, st);
        ly += lineH;
    }
}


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

// lua 取拉伸图像_宽度：左右两侧按 p1/p2 原样，中间横向拉伸，高度取素材原高
void StretchH(SDL_Renderer* r, SDL_Texture* tex, int texW, int texH,
              int x, int y, int w, int h, int left, int right)
{
    if (!r || !tex || texW <= 0 || texH <= 0 || w <= 0 || h <= 0) return;
    left  = std::min(left,  std::min(w, texW));
    right = std::min(right, std::min(w - left, texW - left));
    const int midSrc = texW - left - right;
    const int midDst = w - left - right;
    if (left > 0)
    {
        SDL_Rect s{ 0, 0, left, texH }, d{ x, y, left, h };
        UiDraw::Blit(r, tex, &s, &d);
    }
    if (midDst > 0 && midSrc > 0)
    {
        SDL_Rect s{ left, 0, midSrc, texH }, d{ x + left, y, midDst, h };
        UiDraw::Blit(r, tex, &s, &d);
    }
    if (right > 0)
    {
        SDL_Rect s{ texW - right, 0, right, texH }, d{ x + w - right, y, right, h };
        UiDraw::Blit(r, tex, &s, &d);
    }
}

} // namespace

WorkshopWindow::~WorkshopWindow()
{
    for (auto& kv : icons_)
        if (kv.second) kv.second->Release();
    icons_.clear();
}

bool WorkshopWindow::Init(SDL_Renderer* r, int screenW, int screenH)
{
    renderer_ = r;
    screenW_ = screenW;
    screenH_ = screenH;
    LoadAssets();

    // 右侧 4 个竖排物品栏标签：与 BagWindow 完全同一素材和分页口径
    //   lua 创建单选按钮('物品栏'..i,323,238+i*52-52)，0 转只显示 1 个，1 转 2 个……最高 4 个
    for (int i = 0; i < 4; ++i)
    {
        tabBtn_[i].reset(new MultiSelectButton());
        if (!tabBtn_[i]->Init(renderer_, MultiSelectButton::Style::Tab, "gires2/0x56F796BC.tcp"))
        {
            Log("[WORKSHOP] 物品栏标签素材缺失：gires2/0x56F796BC.tcp\n");
            tabBtn_[i].reset();
            continue;
        }
        tabBtn_[i]->OnToggle = [this, i](bool on) {
            if (!on)
            {
                if (tabBtn_[i]) tabBtn_[i]->SetSelected(true, false);
                return;
            }
            SetBagPage(i + 1);
        };
    }

    CenterOn(screenW, screenH);
    return true;
}

void WorkshopWindow::LoadAssets()
{
    if (!renderer_ || assetsLoaded_) return;
    LoadWas(panelBase_, renderer_, "gires4/经典红木/窗口底图/普通界面底.tcp");
    LoadWas(panelFlower_, renderer_, "gires4/经典红木/窗口底图/普通界面花.tcp");
    LoadWas(listBg_, renderer_, "gires4/经典红木/元件按钮/列表框底图.tcp");
    LoadWas(listTitle_, renderer_, "gires4/经典红木/元件按钮/列表框标题.tcp");
    LoadWas(tagBar_, renderer_, "gires4/经典红木/元件按钮/标签栏底图.tcp");
    LoadWas(animBox_, renderer_, "gires4/经典红木/元件按钮/动画展示框.tcp");
    LoadWas(cellBg_, renderer_, "gires4/经典红木/元件按钮/物品栏-格子.tcp");
    LoadWas(cellFrame_, renderer_, "gires4/经典红木/元件按钮/物品栏-边框.tcp");
    LoadWas(submitCell_, renderer_, "gires3/拼合元素老界面/单个物品格子.tcp");
    LoadWas(tabWas_, renderer_, "gires4/经典红木/元件按钮/标签.tcp");
    LoadWas(smallBtn_, renderer_, "gires4/经典红木/元件按钮/小按钮.tcp");
    LoadWas(checkWas_, renderer_, "gires4/水墨书卷/元件按钮/多选框.tcp");
    closeLoaded_ = LoadWas(closeWas_, renderer_, "gires4/经典红木/窗口底图/关闭按钮.tcp");
    tipLoaded_ = LoadWas(tipWas_, renderer_, "gires4/经典红木/元件按钮/透明框_2.tcp");
    downLoaded_ = LoadWas(downWas_, renderer_, "gires4/经典红木/元件按钮/下键按钮.tcp");
    assetsLoaded_ = true;

    // 关闭按钮统一 WasButton
    closeBtn_ = std::make_unique<WasButton>();
    closeBtn_->InitFromSprite(renderer_, &closeWas_);
    closeBtn_->SetFrameForState(0, 0, 0, 0);
    closeBtn_->SetStretch(true, 0);
    closeBtn_->OnPress = [this]() { Close(); };

    submitBtn_ = std::make_unique<WasButton>();
    submitBtn_->InitFromSprite(renderer_, &smallBtn_);
    submitBtn_->SetStretch(true, 0);          // lua 是整图拉伸 60x24
    submitBtn_->SetFrameForState(0, 0, 0, 0);
    submitBtn_->OnPress = [this]() { DoSubmit(); };

    retainBtn_ = std::make_unique<WasButton>();
    retainBtn_->InitFromSprite(renderer_, &checkWas_);
    retainBtn_->SetStretch(true, 0);
    retainBtn_->OnClick = [this]() { retain_ = !retain_; RefreshPreview(); };

    Log("[WORKSHOP] 素材 底图=%s 花=%s 列表框=%s 标签=%s 关闭=%s 下键=%s\n",
        FrameTex(panelBase_) ? "OK" : "FAIL",
        FrameTex(panelFlower_) ? "OK" : "FAIL",
        FrameTex(listBg_) ? "OK" : "FAIL",
        FrameTex(tabWas_) ? "OK" : "FAIL",
        closeLoaded_ ? "OK" : "FAIL",
        downLoaded_ ? "OK" : "FAIL");
}

void WorkshopWindow::SetRole(RoleInfo* role)
{
    role_ = role;
    if (IsOpen()) Reload();
}

void WorkshopWindow::CenterOn(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    windowX = (screenW - kW) / 2;
    windowY = (screenH - kH) / 2;
    if (windowX < 0) windowX = 0;
    if (windowY < 0) windowY = 0;
    LayoutControls();
}

void WorkshopWindow::OnMove()
{
    // 拖动时 windowX/windowY 由 UIWindow 更新，这里把子控件重新跟过去
    LayoutControls();
}

void WorkshopWindow::LayoutControls()
{
    if (closeBtn_)
    {
        closeBtn_->SetBounds(windowX + kW - 26, windowY + 1, 24, 25);
        closeBtn_->SetDrawRect(windowX + kW - 26, windowY + 1,
                               closeWas_.GetWidth() > 0 ? closeWas_.GetWidth() : 24,
                               closeWas_.GetHeight() > 0 ? closeWas_.GetHeight() : 23);
    }
    if (submitBtn_) submitBtn_->SetBounds(windowX + 432, windowY + 134, 60, 24);
    if (retainBtn_) retainBtn_->SetBounds(windowX + 425, windowY + 188, 16, 16);
    LayoutBagTabs();
}

void WorkshopWindow::Close()
{
    formulaOpen_ = false;
    formulaHover_ = -1;
    formulaArrowDown_ = false;
    UIWindow::Close();
}

void WorkshopWindow::Toggle(int screenW, int screenH)
{
    if (IsOpen())
    {
        Close();
        return;
    }
    CenterOn(screenW, screenH);
    // lua 区域 可见事件：文本组合:置文本('公式查询') + 选中事件(1)
    formulaIdx_ = 0;
    formulaOpen_ = false;
    formulaHover_ = -1;
    formulaScroll_ = 0;
    formulaArrowDown_ = false;
    formulaArrowHover_ = false;
    Reload();
    Open();
    Activate();
}

void WorkshopWindow::SetPreset(const std::string& name, const std::string& achievement,
                               const std::string& rank, const std::string& proficiency,
                               const std::string& level)
{
    preset_ = true;
    presetName_ = name;
    presetAchievement_ = achievement;
    presetRank_ = rank;
    presetProficiency_ = proficiency;
    presetLevel_ = level;
    // lua 预置数据只改左侧展示，不动角色实际作坊数据；作坊主按名称定位到对应页
    for (int i = 0; i < (int)shops_.size(); ++i)
    {
        if (shops_[i].name == name) { selectedShop_ = i; break; }
    }
}

void WorkshopWindow::Reload()
{
    preset_ = false;
    if (!role_)
    {
        shops_.clear();
        return;
    }
    WorkshopStore::Load(*role_, shops_, true);
    if (tab_ == 1)
        selectedShop_ = 5;
    else if (selectedShop_ < 0 || selectedShop_ >= (int)shops_.size())
        selectedShop_ = 0;
    silver_ = WorkshopStore::Silver(*role_);
    stamina_ = WorkshopStore::Stamina(*role_);
    good_ = role_->DataNumDefault("好心值", 0);
    ReloadBag();
    LayoutBagTabs();
    submitUsed_.fill(false);
    submit_.fill(WorkshopStore::SubmitItem{});
    selectedBag_ = -1;
    RefreshPreview();
    Log("[WORKSHOP] 刷新 作坊=%d 背包=%d 银子=%lld 体力=%lld\n",
        (int)shops_.size(), (int)bag_.size(), silver_, stamina_);
}

void WorkshopWindow::ReloadBag()
{
    bag_.clear();
    if (!role_) return;
    ItemStore::LoadBag(role_->DBNum("id"), bag_);
    // 物品「位置」最多 4 页 × 24 格；装备位（位置 & 256）不属于背包，不显示
    bag_.erase(std::remove_if(bag_.begin(), bag_.end(), [](const DbItem& it) {
        return it.pos < 1 || it.pos > 96;
    }), bag_.end());
    std::sort(bag_.begin(), bag_.end(), [](const DbItem& a, const DbItem& b2) {
        return a.pos < b2.pos;
    });

    if (tabPage_ < 1) tabPage_ = 1;
    if (tabPage_ > PageCount()) tabPage_ = PageCount();
    RebuildBagMap();
}

int WorkshopWindow::PageCount() const
{
    if (!role_) return 1;
    long long reborn = role_->DBNum("转生");
    const long long dataReborn = role_->DataNumDefault("转生", 0);
    if (dataReborn > reborn) reborn = dataReborn;
    if (reborn < 0) reborn = 0;
    if (reborn > 3) reborn = 3;
    return (int)reborn + 1;
}

// 与 BagWindow 相同：数据库「位置」= 固定格；当前页只映射本页 24 格。
void WorkshopWindow::RebuildBagMap()
{
    cellBag_.fill(-1);

    const int pageBase = (tabPage_ - 1) * 24;
    bool used[24] = {};
    for (int i = 0; i < (int)bag_.size(); ++i)
    {
        const int pos = bag_[i].pos;
        if (pos < pageBase + 1 || pos > pageBase + 24) continue;

        int cell = pos - pageBase - 1;
        if (cell < 0 || cell >= 24 || used[cell])
        {
            // 坏档同一位置出现两行时退回第一个空格，避免重叠
            cell = -1;
            for (int c = 0; c < 24; ++c)
                if (!used[c]) { cell = c; break; }
        }
        if (cell >= 0)
        {
            used[cell] = true;
            cellBag_[cell] = i;
        }
    }

    if (selectedBag_ >= (int)bag_.size()) selectedBag_ = -1;
    if (selectedBag_ >= 0 &&
        std::find(cellBag_.begin(), cellBag_.end(), selectedBag_) == cellBag_.end())
        selectedBag_ = -1;
    hoverBag_ = -1;
}

void WorkshopWindow::LayoutBagTabs()
{
    for (int i = 0; i < 4; ++i)
    {
        if (!tabBtn_[i]) continue;
        // 背包格右边缘 x = windowX+192+6*51-6 ≈ +492；标签放在 +499，15×49 不挡格子
        tabBtn_[i]->SetBounds(windowX + 499, windowY + 298 + i * 52, 0, 0);
        tabBtn_[i]->SetVisible(i < PageCount());
        tabBtn_[i]->SetSelected(i == tabPage_ - 1, false);
    }
}

void WorkshopWindow::SetBagPage(int page)
{
    const int pages = PageCount();
    if (page < 1) page = 1;
    if (page > pages) page = pages;
    tabPage_ = page;
    selectedBag_ = -1;
    hoverBag_ = -1;
    RebuildBagMap();
    for (int i = 0; i < 4; ++i)
        if (tabBtn_[i]) tabBtn_[i]->SetSelected(i == tabPage_ - 1, false);
    Log("[WORKSHOP] 切换物品栏 %d（每页 24 格，共 %d 页）\n", tabPage_, pages);
}

void WorkshopWindow::SetTab(int tab)
{
    if (tab_ == tab) return;
    tab_ = tab;
    // lua 标签页切换 = 另一块区域的 可见事件：各自的公式组合归位到 公式查询
    formulaIdx_ = 0;
    formulaOpen_ = false;
    formulaHover_ = -1;
    formulaScroll_ = 0;
    formulaArrowDown_ = false;
    formulaArrowHover_ = false;
    selectedShop_ = tab_ == 1 ? 5 : 0;
    submitUsed_.fill(false);
    submit_.fill(WorkshopStore::SubmitItem{});
    selectedBag_ = -1;
    RefreshPreview();
}

void WorkshopWindow::SelectShop(int actualIndex)
{
    if (actualIndex < 0 || actualIndex >= (int)shops_.size()) return;
    selectedShop_ = actualIndex;
    RefreshPreview();
}

// ============================================================================
//  公式查询 文本组合
// ============================================================================
int WorkshopWindow::FormulaCount() const
{
    return tab_ == 0 ? kFormulaEnchantCount : kFormulaForgeCount;
}

const char* WorkshopWindow::FormulaName(int idx) const
{
    const FormulaDef* table = tab_ == 0 ? kFormulaEnchant : kFormulaForge;
    if (idx < 0 || idx >= FormulaCount()) idx = 0;
    return table[idx].name;
}

const char* WorkshopWindow::FormulaCellLabel(int idx, int slot) const
{
    if (slot < 0 || slot >= 6) return nullptr;
    if (idx < 0 || idx >= FormulaCount()) idx = 0;
    const FormulaDef* table = tab_ == 0 ? kFormulaEnchant : kFormulaForge;
    return table[idx].cell[slot];
}

int WorkshopWindow::FormulaVisibleRows() const
{
    const int rows = kListH / kRowH;
    const int count = FormulaCount();
    return rows < count ? rows : count;
}

int WorkshopWindow::FormulaMaxScroll() const
{
    const int rows = kListH / kRowH;
    const int count = FormulaCount();
    return count > rows ? count - rows : 0;
}

bool WorkshopWindow::InFormulaCombo(int mx, int my) const
{
    return mx >= windowX + kComboX && mx < windowX + kComboX + kComboW &&
           my >= windowY + kComboY && my < windowY + kComboY + kComboH;
}

bool WorkshopWindow::InFormulaPopup(int mx, int my) const
{
    if (!formulaOpen_) return false;
    return mx >= windowX + kPopupX && mx < windowX + kPopupX + kPopupW &&
           my >= windowY + kPopupY && my < windowY + kPopupY + kPopupH;
}

int WorkshopWindow::FormulaRowAt(int mx, int my) const
{
    if (!formulaOpen_) return -1;
    const int lx = windowX + kPopupX + kPopupPad;
    const int ly = windowY + kPopupY + kPopupPad;
    if (mx < lx || mx >= lx + kListW || my < ly || my >= ly + kListH) return -1;
    const int row = (my - ly) / kRowH + formulaScroll_;
    return row >= 0 && row < FormulaCount() ? row : -1;
}

void WorkshopWindow::ApplyFormula(int idx)
{
    if (idx < 0 || idx >= FormulaCount()) return;
    formulaIdx_ = idx;
    // lua 文本组合:选中事件 → 提交网格:清空()（不清 道具网格 的选中）
    submitUsed_.fill(false);
    submit_.fill(WorkshopStore::SubmitItem{});
    RefreshPreview();
    Log("[WORKSHOP] 公式查询 选择 %d:%s\n", idx + 1, FormulaName(idx));
}

bool WorkshopWindow::HandleFormulaEvent(const SDL_Event& e)
{
    int mx = 0, my = 0;
    switch (e.type)
    {
    case SDL_MOUSEMOTION:  mx = e.motion.x; my = e.motion.y; break;
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP: mx = e.button.x; my = e.button.y; break;
    case SDL_MOUSEWHEEL:   inputs::Mouse(&mx, &my); break;
    default: return false;
    }

    const bool inCombo = InFormulaCombo(mx, my);
    const bool inPopup = InFormulaPopup(mx, my);

    if (!formulaOpen_)
    {
        if (e.type == SDL_MOUSEMOTION)
        {
            formulaArrowHover_ = inCombo;
            return false;
        }
        if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT)
        {
            if (!inCombo) return false;
            formulaHover_ = -1;
            formulaArrowDown_ = true;
            formulaArrowHover_ = true;
            formulaOpen_ = true;
            // 让当前选中项落在可见范围内（对齐 lua 列表选中行可见）
            const int visible = FormulaVisibleRows();
            if (formulaIdx_ < formulaScroll_) formulaScroll_ = formulaIdx_;
            else if (formulaIdx_ >= formulaScroll_ + visible)
                formulaScroll_ = formulaIdx_ - visible + 1;
            if (formulaScroll_ < 0) formulaScroll_ = 0;
            if (formulaScroll_ > FormulaMaxScroll()) formulaScroll_ = FormulaMaxScroll();
            hoverBag_ = -1;                 // 下拉展开时不要挂着物品提示
            Activate();
            return true;
        }
        if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT && inCombo)
        {
            formulaArrowDown_ = false;
            return true;
        }
        return false;
    }

    switch (e.type)
    {
    case SDL_MOUSEMOTION:
        formulaArrowHover_ = inCombo;
        formulaHover_ = FormulaRowAt(mx, my);
        formulaArrowDown_ = formulaArrowDown_ && inCombo && (inputs::Mouse(nullptr, nullptr) & SDL_BUTTON_LMASK);
        return IsInWindow(mx, my);

    case SDL_MOUSEWHEEL:
        if (inPopup)
        {
            const int maxScroll = FormulaMaxScroll();
            formulaScroll_ -= e.wheel.y;
            if (formulaScroll_ < 0) formulaScroll_ = 0;
            if (formulaScroll_ > maxScroll) formulaScroll_ = maxScroll;
            return true;
        }
        return IsInWindow(mx, my);

    case SDL_MOUSEBUTTONDOWN:
        if (e.button.button == SDL_BUTTON_RIGHT)
        {
            formulaOpen_ = false;
            formulaHover_ = -1;
            formulaArrowDown_ = false;
            return true;
        }
        if (e.button.button != SDL_BUTTON_LEFT) return true;
        if (inCombo)
        {
            // 再点一次组合框 = 收起
            formulaOpen_ = false;
            formulaHover_ = -1;
            formulaArrowDown_ = false;
            return true;
        }
        formulaArrowDown_ = false;
        if (inPopup) return true;
        // 点在下拉外面：先收起这一层，点本身照常走窗口逻辑
        formulaOpen_ = false;
        formulaHover_ = -1;
        return IsInWindow(mx, my) ? true : false;

    case SDL_MOUSEBUTTONUP:
        if (e.button.button != SDL_BUTTON_LEFT) return true;
        formulaArrowDown_ = false;
        if (inPopup)
        {
            const int row = FormulaRowAt(mx, my);
            formulaOpen_ = false;
            formulaHover_ = -1;
            if (row >= 0) ApplyFormula(row);
            return true;
        }
        if (inCombo) return true;          // 打开那一下的弹起：保持展开
        formulaOpen_ = false;
        formulaHover_ = -1;
        return IsInWindow(mx, my) ? true : false;
    }

    return false;
}


WorkshopStore::SubmitItem* WorkshopWindow::SubmitAt(int slot)
{
    if (slot < 0 || slot >= SlotCount() || !submitUsed_[slot]) return nullptr;
    return &submit_[slot];
}

int WorkshopWindow::SubmitCount() const
{
    int n = 0;
    for (int i = 0; i < SlotCount(); ++i)
        if (submitUsed_[i]) n++;
    return n;
}

int WorkshopWindow::SubmittedSameNid(const std::string& nid) const
{
    int n = 0;
    for (int i = 0; i < SlotCount(); ++i)
        if (submitUsed_[i] && submit_[i].nid == nid) n++;
    return n;
}

void WorkshopWindow::RefreshPreview()
{
    preview_ = WorkshopStore::Result{};
    if (!role_ || shops_.empty()) return;
    std::vector<WorkshopStore::SubmitItem> items;
    for (int i = 0; i < SlotCount(); ++i)
        if (submitUsed_[i]) items.push_back(submit_[i]);
    preview_ = WorkshopStore::Preview(*role_, ShopForExec(), items, tab_ == 1, retain_);
}

void WorkshopWindow::AddBagItem(int bagIndex)
{
    if (bagIndex < 0 || bagIndex >= (int)bag_.size()) return;
    const DbItem& item = bag_[bagIndex];
    if (SubmittedSameNid(item.nid) >= item.count)
    {
        if (OnToast) OnToast("该物品已经全部提交");
        return;
    }
    int free = -1;
    for (int i = 0; i < SlotCount(); ++i)
        if (!submitUsed_[i]) { free = i; break; }
    if (free < 0)
    {
        if (OnToast) OnToast("提交格已满");
        return;
    }
    submit_[free].nid = item.nid;
    submit_[free].name = item.name;
    submit_[free].count = 1;
    submit_[free].data = LuaValue::Nil();
    mp::Packer p;
    item.data.PackTo(p);
    std::vector<unsigned char> bytes(p.buf.begin(), p.buf.end());
    submit_[free].data = LuaValue::Unpack(bytes);
    submitUsed_[free] = true;
    selectedBag_ = bagIndex;
    RefreshPreview();
}

void WorkshopWindow::RemoveSubmit(int slot)
{
    if (slot < 0 || slot >= SlotCount()) return;
    submitUsed_[slot] = false;
    submit_[slot] = WorkshopStore::SubmitItem{};
    RefreshPreview();
}

void WorkshopWindow::DoSubmit()
{
    if (!role_ || !preview_.valid || preview_.action.empty()) return;
    std::vector<WorkshopStore::SubmitItem> items;
    for (int i = 0; i < SlotCount(); ++i)
        if (submitUsed_[i]) items.push_back(submit_[i]);

    std::string success;
    std::string err = WorkshopStore::Execute(*role_, ShopForExec(), items, tab_ == 1, retain_,
                                             nullptr, &success);
    if (!err.empty())
    {
        if (OnToast) OnToast(TextRender::StripMarkup(err));
        return;
    }
    if (OnToast) OnToast(TextRender::StripMarkup(success.empty() ? "#Y操作成功" : success));
    if (OnBagChanged) OnBagChanged();
    if (OnChanged) OnChanged();
    Reload();
}

bool WorkshopWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kW && my >= windowY && my < windowY + kH;
}

bool WorkshopWindow::IsDragArea(int mx, int my) const
{
    // 全窗空白可拖（lua 窗口口径）；材料格/成品格/按钮/输入框会认领按下
    return IsInWindow(mx, my);
}

void WorkshopWindow::SubmitRect(int slot, int* x, int* y, int* w, int* h) const
{
    static const int sx[6] = { 224, 291, 359, 224, 291, 359 };
    static const int sy[6] = { 96, 96, 96, 161, 161, 161 };
    static const int ex[5] = { 224, 291, 224, 291, 359 };
    static const int ey[5] = { 96, 96, 161, 161, 130 };
    if (tab_ == 0)
    {
        *x = windowX + sx[slot]; *y = windowY + sy[slot]; *w = 59; *h = 57;
    }
    else
    {
        *x = windowX + ex[slot]; *y = windowY + ey[slot]; *w = 59; *h = 57;
    }
}

void WorkshopWindow::BagCellRect(int cell, int* x, int* y, int* w, int* h) const
{
    *x = windowX + kBagX + (cell % 6) * kBagStep;
    *y = windowY + kBagY + (cell / 6) * kBagStep;
    *w = kCell; *h = kCell;
}

int WorkshopWindow::BagCellAt(int mx, int my) const
{
    // 返回 bag_ 数组下标；cellBag_ 已按当前页把「位置」映射到固定 24 格
    for (int cell = 0; cell < 24; ++cell)
    {
        const int i = cellBag_[cell];
        if (i < 0 || i >= (int)bag_.size()) continue;
        int x, y, w, h; BagCellRect(cell, &x, &y, &w, &h);
        if (mx >= x && mx < x + w && my >= y && my < y + h) return i;
    }
    return -1;
}

int WorkshopWindow::SubmitSlotAt(int mx, int my) const
{
    for (int i = 0; i < SlotCount(); ++i)
    {
        int x, y, w, h; SubmitRect(i, &x, &y, &w, &h);
        if (mx >= x && mx < x + w && my >= y && my < y + h) return i;
    }
    return -1;
}

int WorkshopWindow::ShopRowAt(int mx, int my) const
{
    if (tab_ != 0) return -1;
    int ix = mx - (windowX + 26), iy = my - (windowY + 85);
    if (ix < 0 || ix >= 150 || iy < 0 || iy >= 190) return -1;
    int row = iy / 20;
    return row >= 0 && row < 5 ? row : -1;
}

bool WorkshopWindow::HandleEvent(const SDL_Event& e)
{
    if (!IsOpen()) return false;

    // lua 公式查询 文本组合（创建文本组合 345,71 155x16 + 弹出列表）：
    //   必须先于右键/基类处理，弹出层盖住提交格，鼠标不能穿透到下面的网格。
    if (HandleFormulaEvent(e)) return true;

    // lua 界面\窗口\作坊\炼化装备.lua（Windows）：
    //   道具网格:右键弹起 → 把当前格物品镜像到第一个空提交格
    //   提交网格:右键弹起 → 取消该提交格
    // 左键在 Windows 下只走网格基类的“置选中”，不直接加材料。
    // 注意必须抢在 UIWindow::HandleEvent 之前吃掉右键，否则基类会把右键当“关窗”。
    if ((e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) &&
        e.button.button == SDL_BUTTON_RIGHT)
    {
        if (!IsInWindow(e.button.x, e.button.y)) return false;
        if (e.type == SDL_MOUSEBUTTONUP)
        {
            const int sub = SubmitSlotAt(e.button.x, e.button.y);
            if (sub >= 0) { RemoveSubmit(sub); return true; }

            const int bag = BagCellAt(e.button.x, e.button.y);
            if (bag >= 0) { AddBagItem(bag); return true; }
        }
        // 没落在提交格/道具格上：交回基类 → 右键关窗（和打造窗一致）
        return UIWindow::HandleEvent(e);
    }

    if (UIWindow::HandleEvent(e)) return true;

    if (e.type == SDL_MOUSEMOTION)
    {
        // 先让右侧物品栏标签处理悬停/按下态，再算背包格悬停
        for (int i = 0; i < 4; ++i)
            if (tabBtn_[i] && tabBtn_[i]->HandleEventAt(e, e.motion.x, e.motion.y))
                break;
        if (closeBtn_) closeBtn_->HandleEventAt(e, e.motion.x, e.motion.y);
        if (submitBtn_) submitBtn_->HandleEventAt(e, e.motion.x, e.motion.y);
        if (retainBtn_) retainBtn_->HandleEventAt(e, e.motion.x, e.motion.y);
        hoverBag_ = BagCellAt(e.motion.x, e.motion.y);
        // 窗口内移动事件要吃掉，避免鼠标穿透到地图
        return IsInWindow(e.motion.x, e.motion.y);
    }

    // 标签按钮的松开/按下必须交给 MultiSelectButton，否则点击不会切换页
    if (e.type == SDL_MOUSEBUTTONUP || e.type == SDL_MOUSEBUTTONDOWN)
    {
        // 关闭 / 提交 / 保留属性：统一 WasButton
        if (closeBtn_ && closeBtn_->HandleEventAt(e, e.button.x, e.button.y))
            return true;
        if (submitBtn_ && submitBtn_->HandleEventAt(e, e.button.x, e.button.y))
            return true;
        if (retainBtn_ && retainBtn_->HandleEventAt(e, e.button.x, e.button.y))
            return true;

        for (int i = 0; i < 4; ++i)
            if (tabBtn_[i] && tabBtn_[i]->HandleEventAt(e, e.button.x, e.button.y))
            {
                if (e.type == SDL_MOUSEBUTTONDOWN) return true;
                if (IsInWindow(e.button.x, e.button.y)) return true;
                break;
            }
    }

    // 鼠标松开时窗口内也要吃掉，否则地图会把这次点击当成点 NPC / 移动
    if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT &&
        IsInWindow(e.button.x, e.button.y))
        return true;
    if (e.type != SDL_MOUSEBUTTONDOWN || e.button.button != SDL_BUTTON_LEFT)
        return false;

    const int mx = e.button.x, my = e.button.y;
    if (!IsInWindow(mx, my)) return false;

    if (my >= windowY + 17 && my < windowY + 58)
    {
        if (mx >= windowX + 55 && mx < windowX + 145) { SetTab(0); return true; }
        if (mx >= windowX + 145 && mx < windowX + 235) { SetTab(1); return true; }
    }

    int shopRow = ShopRowAt(mx, my);
    if (shopRow >= 0)
    {
        SelectShop(shopRow);
        return true;
    }

    int sub = SubmitSlotAt(mx, my);
    if (sub >= 0)
    {
        RemoveSubmit(sub);
        return true;
    }

    int bagCell = BagCellAt(mx, my);
    if (bagCell >= 0)
    {
        // lua 创建物品网格2 的基类左键弹起：只置选中 i，不加材料。
        // 加材料是 炼化装备.lua 的 道具网格:右键弹起。
        selectedBag_ = bagCell;
        return true;
    }

    KeepPendingDrag();   // 空白处：这一下照样能拖窗
    return true;
}
SDL_Texture* WorkshopWindow::FrameTex(Was& w)
{
    const WasFrame* f = w.GetFrame(0);
    return f ? f->tex : nullptr;
}

SDL_Texture* WorkshopWindow::IconTexture(int itemId)
{
    if (itemId <= 0 || !renderer_) return nullptr;
    auto it = icons_.find(itemId);
    if (it != icons_.end()) return it->second ? it->second->AcquireTexture(renderer_) : nullptr;
    if (iconMissing_.count(itemId)) return nullptr;
    const std::string rel = ItemIconRelPath(itemId);
    Image* img = Image::CreateFromFile(ResDataPathGbk(rel.c_str()).c_str());
    if (!img)
    {
        iconMissing_[itemId] = true;
        Log("[WORKSHOP] 图标缺失: %s\n", rel.c_str());
        return nullptr;
    }
    icons_[itemId] = img;
    return img->AcquireTexture(renderer_);
}

void WorkshopWindow::Render()
{
    if (!IsOpen() || !renderer_) return;
    DrawPanel();
    DrawTabs();
    DrawShopList();
    DrawStats();
    DrawFormula();
    DrawSubmitGrid();
    DrawBagGrid();
    for (int i = 0; i < 4; ++i)
        if (tabBtn_[i]) tabBtn_[i]->Render();
    DrawPreviewTexts();
    if (closeBtn_) closeBtn_->Render();
    DrawTooltip(hoverBag_);
    DrawFormulaPopup();       // 弹出层压在所有窗口内容（含提交格/按钮）上面
}

void WorkshopWindow::DrawPanel()
{
    // lua 取经典红木窗口：先画 普通界面花(w-6,h-3)@ (3,0)，再画 普通界面底（九宫平铺）压在上面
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
    TextRender::Get().DrawIn("作坊炼化", SDL_Rect{ windowX + 120, windowY + 7, 296, 18 }, st);
}

void WorkshopWindow::DrawTabs()
{
    SDL_Texture* tab = FrameTex(tabWas_);
    const char* names[2] = { "炼化装备", "炼器" };
    for (int i = 0; i < 2; ++i)
    {
        const bool on = (i == tab_);
        const int x = windowX + 55 + i * 90;
        const int y = windowY + 17;
        // lua 作坊.lua:16/21 创建标签按钮(名称, 55+i*90, 17, 名称, 90)
        //   宽 90、命中高 41；选中 标签.tcp 90x41 @ y；未选中 90x32 @ y+6（置中心(0,-6)）
        const int drawY = y + (on ? 0 : 6);
        const int drawH = on ? 41 : 32;
        if (tab)
            UiDraw::NineSlice(renderer_, tab, tabWas_.GetWidth(), tabWas_.GetHeight(),
                              x, drawY, 90, drawH, 10);
        else
        {
            UiDraw::Fill(renderer_, x, drawY, 90, drawH, on ? 92 : 62, 55, 36, 230);
            UiDraw::Frame(renderer_, x, drawY, 90, drawH, 190, 160, 110);
        }
        TextStyle st;
        st.size = 16;
        st.bold = true;
        st.align = TextAlign::Center;
        st.color = SDL_Color{ 187, 165, 75, 255 };
        TextRender::Get().DrawIn(names[i], SDL_Rect{ x, drawY, 90, 41 }, st);
    }
}

void WorkshopWindow::DrawListBox(int x, int y, int w, int h)
{
    // lua 列表框底图 p1..p4=5
    SDL_Texture* lb = FrameTex(listBg_);
    if (lb)
        UiDraw::NineSlice(renderer_, lb, listBg_.GetWidth(), listBg_.GetHeight(), x, y, w, h, 5);
    else
    {
        UiDraw::Fill(renderer_, x, y, w, h, 45, 32, 22, 220);
        UiDraw::Frame(renderer_, x, y, w, h, 150, 125, 85);
    }
}

void WorkshopWindow::DrawShopList()
{
    DrawListBox(windowX + 21, windowY + 66, 165, 225);

    SDL_Texture* lt = FrameTex(listTitle_);
    if (lt)
        StretchH(renderer_, lt, listTitle_.GetWidth(), listTitle_.GetHeight(),
                 windowX + 21, windowY + 66, 165, listTitle_.GetHeight(), 25, 25);
    else
        UiDraw::Fill(renderer_, windowX + 21, windowY + 66, 165, 20, 78, 60, 38, 240);

    TextStyle st;
    st.size = 14;
    st.bold = true;
    st.align = TextAlign::Left;
    st.color = SDL_Color{ 235, 215, 160, 255 };
    if (tab_ == 0)
    {
        TextRender::Get().Draw("已加入作坊", windowX + 65, windowY + 68, st);
        for (int i = 0; i < 5 && i < (int)shops_.size(); ++i)
        {
            const int y = windowY + 85 + i * 20;
            if (i == selectedShop_)
            {
                UiDraw::Fill(renderer_, windowX + 26, y, 150, 20, 48, 85, 140, 170);
                UiDraw::Frame(renderer_, windowX + 26, y, 150, 20, 120, 180, 240);
            }
            st.color = SDL_Color{ 128, 192, 255, 255 };
            st.bold = false;
            TextRender::Get().Draw(shops_[i].name + kShopCat[i], windowX + 28, y + 1, st);
            st.align = TextAlign::Right;
            TextRender::Get().DrawIn(NumText(shops_[i].proficiency),
                                     SDL_Rect{ windowX + 98, y, 58, 18 }, st);
            st.align = TextAlign::Left;
        }
    }
    else
    {
        st.size = 16;
        st.bold = true;
        st.color = SDL_Color{ 110, 200, 150, 255 };
        TextRender::Get().Draw("炼器坊", windowX + 28, windowY + 88, st);
        st.size = 14;
        st.bold = false;
        st.color = SDL_Color{ 240, 230, 190, 255 };
        TextRender::Get().Draw("可生产：", windowX + 28, windowY + 120, st);
        TextRender::Get().Draw("11~16级装备", windowX + 36, windowY + 146, st);
        TextRender::Get().Draw("神兵", windowX + 36, windowY + 168, st);
        TextRender::Get().Draw("仙器", windowX + 36, windowY + 190, st);
    }

    SDL_Texture* ab = FrameTex(animBox_);
    if (ab)
        UiDraw::NineSlice(renderer_, ab, animBox_.GetWidth(), animBox_.GetHeight(),
                          windowX + 191, windowY + 66, 310, 225, 25);
    else
        UiDraw::Frame(renderer_, windowX + 191, windowY + 66, 310, 225, 150, 125, 85);

    SDL_Texture* tb = FrameTex(tagBar_);
    if (tb)
        StretchH(renderer_, tb, tagBar_.GetWidth(), tagBar_.GetHeight(),
                 windowX + 21, windowY + 54, 480, tagBar_.GetHeight(), 13, 13);
    else
        UiDraw::Fill(renderer_, windowX + 21, windowY + 54, 480, 10, 78, 60, 38, 200);
}

void WorkshopWindow::DrawStats()
{
    const long long helpY[6] = { 311, 343, 375, 407, 439, 471 };
    const char* labels[6] = { "作坊主", "段  位", "等  级", "可生产", "熟练度", "成  就" };
    // lua 在左侧数值列铺 6 个 103x22 的列表框底图：x=83，y=309/341/373/405/437/469
    for (int i = 0; i < 6; ++i)
        DrawListBox(windowX + 83, windowY + 309 + i * 32, 103, 22);

    TextStyle st;
    st.size = 14;
    st.bold = false;
    st.color = SDL_Color{ 198, 182, 150, 255 };
    st.align = TextAlign::Right;
    for (int i = 0; i < 6; ++i)
    {
        TextRender::Get().DrawIn(labels[i], SDL_Rect{ windowX + 24, windowY + (int)helpY[i], 60, 16 }, st);
        st.align = TextAlign::Left;
        std::string val = "--";
        if (preset_ && tab_ == 0)
        {
            if (i == 0) val = presetName_;
            else if (i == 1) val = presetRank_;
            else if (i == 2) val = presetLevel_;
            else if (i == 3 && selectedShop_ >= 0 && selectedShop_ < 6) val = kProduce[selectedShop_];
            else if (i == 4) val = presetProficiency_;
            else if (i == 5) val = presetAchievement_;
        }
        else if (tab_ == 0 && selectedShop_ >= 0 && selectedShop_ < (int)shops_.size())
        {
            const WorkshopStore::Entry& e = shops_[selectedShop_];
            if (i == 0) val = e.name;
            else if (i == 1) val = NumText(e.rank);
            else if (i == 2) val = NumText(e.level);
            else if (i == 3) val = kProduce[selectedShop_];
            else if (i == 4) val = NumText(e.proficiency);
            else val = NumText(e.achievement);
        }
        else if (tab_ == 1)
        {
            if (i == 0) val = "炼器坊";
            else if (i == 3) val = "11~16级装备/神兵/仙器";
        }
        st.color = SDL_Color{ 240, 230, 190, 255 };
        TextRender::Get().Draw(val, windowX + 88, windowY + (int)helpY[i], st);
        st.align = TextAlign::Right;
    }
}

void WorkshopWindow::DrawFormula()
{
    SDL_Texture* lb = FrameTex(listBg_);
    if (lb)
        UiDraw::NineSlice(renderer_, lb, listBg_.GetWidth(), listBg_.GetHeight(),
                          windowX + 343, windowY + 70, 159, 20, 5);

    // lua 文本组合：文本 (0,0,w,h)，显示当前公式名（不是提交动作）
    TextStyle st;
    st.size = 14;
    st.bold = false;
    st.align = TextAlign::Left;
    st.color = SDL_Color{ 240, 230, 190, 255 };
    TextRender::Get().Draw(FormulaName(formulaIdx_), windowX + 349, windowY + 73, st);

    // lua 按钮 (w-20, 0)，gires4/经典红木/元件按钮/下键按钮.tcp 三帧：常态/按下/经过
    const int frame = formulaArrowDown_ ? 1 : (formulaArrowHover_ || formulaOpen_) ? 2 : 0;
    const WasFrame* btn = downLoaded_ ? downWas_.GetFrame(frame) : nullptr;
    if (btn && btn->tex && btn->width > 0 && btn->height > 0)
    {
        SDL_Rect dst{ windowX + kArrowX + (20 - btn->width) / 2,
                      windowY + kArrowY + (kComboH - btn->height) / 2,
                      btn->width, btn->height };
        UiDraw::Blit(renderer_, btn->tex, nullptr, &dst);
    }
    else
    {
        const int ax = windowX + kArrowX + 8, ay = windowY + kArrowY + 5;
        UiDraw::Fill(renderer_, ax, ay, 9, 2, 220, 200, 150, 255);
        UiDraw::Fill(renderer_, ax + 1, ay + 2, 7, 2, 220, 200, 150, 255);
        UiDraw::Fill(renderer_, ax + 2, ay + 4, 5, 2, 220, 200, 150, 255);
        UiDraw::Fill(renderer_, ax + 3, ay + 6, 3, 2, 220, 200, 150, 255);
    }
}

void WorkshopWindow::DrawFormulaPopup()
{
    if (!formulaOpen_ || !renderer_) return;

    const int px = windowX + kPopupX;
    const int py = windowY + kPopupY;
    // lua 弹出:置精灵(SDL.精灵(0,0,0,w,120):置颜色(0,0,0,200))
    UiDraw::Fill(renderer_, px, py, kPopupW, kPopupH, 0, 0, 0, 200);

    const int lx = px + kPopupPad;
    const int ly = py + kPopupPad;
    const int visible = kListH / kRowH;

    TextStyle st;
    st.size = 14;
    st.bold = false;
    st.align = TextAlign::Left;
    st.color = SDL_Color{ 255, 255, 255, 255 };

    const int count = FormulaCount();
    for (int v = 0; v < visible; ++v)
    {
        const int idx = formulaScroll_ + v;
        if (idx >= count) break;
        const int rowY = ly + v * kRowH;
        if (idx == formulaIdx_)
            UiDraw::Fill(renderer_, lx, rowY, kListW, kRowH, 88, 92, 232, 190);
        else if (idx == formulaHover_)
            UiDraw::Fill(renderer_, lx, rowY, kListW, kRowH, 88, 92, 232, 90);
        TextRender::Get().DrawIn(FormulaName(idx),
                                 SDL_Rect{ lx + 5, rowY + 1, kListW - 10, kRowH - 2 }, st);
    }

    // 列表滑块（lua 只在 Windows 给列表挂滑块；7 项 6 行可见）
    const int maxScroll = FormulaMaxScroll();
    if (maxScroll > 0)
    {
        const int sx = px + kPopupW - 14;
        UiDraw::Fill(renderer_, sx, ly, 10, kListH, 45, 35, 25, 230);
        const int thumbH = std::max(18, kListH * visible / (visible + maxScroll));
        int thumbY = ly;
        if (maxScroll > 0)
            thumbY += (kListH - thumbH) * formulaScroll_ / maxScroll;
        UiDraw::Fill(renderer_, sx + 1, thumbY, 8, thumbH, 150, 130, 85, 240);
    }
}

void WorkshopWindow::DrawSubmitGrid()
{
    SDL_Texture* cell = FrameTex(submitCell_);
    for (int i = 0; i < SlotCount(); ++i)
    {
        int x, y, w, h; SubmitRect(i, &x, &y, &w, &h);
        if (cell)
        {
            UiDraw::NineSlice(renderer_, cell, submitCell_.GetWidth(), submitCell_.GetHeight(),
                              x, y, w, h, 4);
        }
        else
        {
            UiDraw::Fill(renderer_, x, y, w, h, 46, 33, 22, 220);
            UiDraw::Frame(renderer_, x, y, w, h, 150, 125, 85);
        }

        if (!submitUsed_[i])
        {
            // lua 提交网格:置背景 —— 空格显示当前公式的灰字材料/装备提示
            const char* label = FormulaCellLabel(formulaIdx_, i);
            if (label && label[0])
            {
                DrawGreyCellText(label, x, y, w, h);
                continue;
            }

            TextStyle st;
            st.size = 12;
            st.align = TextAlign::Center;
            st.color = SDL_Color{ 160, 145, 120, 200 };
            TextRender::Get().DrawIn(i == 0 ? "装备" : "材料",
                                     SDL_Rect{ x, y, w, h }, st);
            continue;
        }

        const ItemDef* ed = ItemByName(submit_[i].name.c_str());
        SDL_Texture* icon = ed ? IconTexture(ed->id) : nullptr;
        if (icon)
        {
            SDL_Rect dst{ x + 7, y + 5, w - 14, h - 14 };
            UiDraw::Blit(renderer_, icon, nullptr, &dst);
        }
        else
        {
            TextStyle st;
            st.size = 12;
            st.align = TextAlign::Center;
            st.color = SDL_Color{ 240, 230, 190, 255 };
            TextRender::Get().DrawIn(submit_[i].name, SDL_Rect{ x + 2, y, w - 4, h }, st);
        }
    }
}

void WorkshopWindow::DrawBagGrid()
{
    SDL_Texture* cell = FrameTex(cellBg_);
    int selCell = -1;
    for (int c = 0; c < 24; ++c)
        if (cellBag_[c] == selectedBag_) { selCell = c; break; }
    for (int i = 0; i < 24; ++i)
    {
        int x, y, w, h; BagCellRect(i, &x, &y, &w, &h);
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
        if (i == selCell)
            UiDraw::Frame(renderer_, x, y, w, h, 230, 200, 120);
    }

    SDL_Texture* border = FrameTex(cellFrame_);
    if (border)
        UiDraw::NineSlice(renderer_, border, cellFrame_.GetWidth(), cellFrame_.GetHeight(),
                          windowX + 191, windowY + 295, 309, 207, 5);

    for (int cellIndex = 0; cellIndex < 24; ++cellIndex)
    {
        const int bi = cellBag_[cellIndex];
        if (bi < 0 || bi >= (int)bag_.size()) continue;
        const DbItem& item = bag_[bi];
        int x, y, w, h; BagCellRect(cellIndex, &x, &y, &w, &h);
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
            TextRender::Get().DrawIn(NumText(item.count), SDL_Rect{ x, y + h - 15, w - 2, 13 }, st);
        }
    }
}

void WorkshopWindow::DrawPreviewTexts()
{
    // lua 在数值列铺的列表框底图（取拉伸图像_宽高 99x22 / 87x22 / 74x22）
    DrawListBox(windowX + 248, windowY + 227, 99, 22);
    DrawListBox(windowX + 248, windowY + 248, 99, 22);
    DrawListBox(windowX + 248, windowY + 269, 99, 22);
    DrawListBox(windowX + 411, windowY + 227, 87, 22);
    DrawListBox(windowX + 411, windowY + 248, 87, 22);
    DrawListBox(windowX + 424, windowY + 270, 74, 22);

    TextStyle st;
    st.size = 14;
    st.bold = false;
    st.color = SDL_Color{ 240, 230, 190, 255 };

    // 现金 / 体力 / 好心值
    const char* leftLabels[3] = { "现金", "体力", "好心值" };
    const long long leftVals[3] = { silver_, stamina_, good_ };
    for (int i = 0; i < 3; ++i)
    {
        st.align = TextAlign::Right;
        st.color = SDL_Color{ 198, 182, 150, 255 };
        TextRender::Get().DrawIn(leftLabels[i], SDL_Rect{ windowX + 180, windowY + 230 + i * 21, 68, 16 }, st);
        st.align = TextAlign::Left;
        st.color = SDL_Color{ 240, 230, 190, 255 };
        TextRender::Get().Draw(NumText(leftVals[i]), windowX + 252, windowY + 230 + i * 21, st);
    }

    // 消耗
    const char* costLabels[3] = { "消耗金钱", "消耗体力", "消耗好心值" };
    long long costVals[3] = { preview_.valid ? preview_.silver : 0,
                             preview_.valid ? preview_.stamina : 0, 0 };
    for (int i = 0; i < 3; ++i)
    {
        st.align = TextAlign::Right;
        st.color = SDL_Color{ 198, 182, 150, 255 };
        TextRender::Get().DrawIn(costLabels[i], SDL_Rect{ windowX + 337, windowY + 230 + i * 21, 74, 16 }, st);
        st.align = TextAlign::Left;
        st.color = SDL_Color{ 240, 230, 190, 255 };
        TextRender::Get().Draw(NumText(costVals[i]), windowX + 415, windowY + 230 + i * 21, st);
    }

    // 价值
    st.size = 15;
    st.bold = true;
    st.color = SDL_Color{ 230, 205, 110, 255 };
    TextRender::Get().Draw("价值:", windowX + 425, windowY + 169, st);
    st.color = SDL_Color{ 240, 230, 190, 255 };
    TextRender::Get().Draw(NumText(preview_.valid ? preview_.value : 0),
                           windowX + 470, windowY + 169, st);

    // 提交按钮（统一 WasButton，文字随预览动作变化）
    if (FrameTex(smallBtn_))
    {
        submitBtn_->SetText(preview_.valid ? preview_.action : "?", 14,
                            preview_.valid ? SDL_Color{255, 235, 170, 255}
                                           : SDL_Color{150, 145, 130, 255},
                            true, TextAlign::Center);
        submitBtn_->Render();
    }
    else
    {
        const SDL_Rect& br = submitBtn_->GetRect();
        UiDraw::Fill(renderer_, br.x, br.y, br.w, br.h, 92, 68, 42, 230);
        UiDraw::Frame(renderer_, br.x, br.y, br.w, br.h, 200, 170, 110);
        st.size = 14;
        st.bold = true;
        st.align = TextAlign::Center;
        st.color = preview_.valid ? SDL_Color{ 255, 235, 170, 255 } : SDL_Color{ 150, 145, 130, 255 };
        TextRender::Get().DrawIn(preview_.valid ? preview_.action : "?", br, st);
    }

    // 保留属性（统一 WasButton，2 帧：常态/选中）
    if (FrameTex(checkWas_))
    {
        retainBtn_->SetSelected(retain_);
        retainBtn_->Render();
    }
    else
    {
        UiDraw::Frame(renderer_, windowX + 425, windowY + 188, 16, 16, 220, 200, 140);
    }
    st.size = 13;
    st.bold = false;
    st.align = TextAlign::Left;
    st.color = SDL_Color{ 198, 182, 150, 255 };
    TextRender::Get().Draw("保留属性", windowX + 446, windowY + 190, st);
}

void WorkshopWindow::DrawTooltip(int bagIndex)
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
    const int mx = windowX + kBagX + (cellIndex % 6) * kBagStep + 30;
    const int my = windowY + kBagY + (cellIndex / 6) * kBagStep + 20;
    ItemTip::Draw(renderer_, tipWas_, item.name, desc, attr, iconId,
                  mx, my, screenW_, screenH_,
                  [this](int id) { return IconTexture(id); });
}
