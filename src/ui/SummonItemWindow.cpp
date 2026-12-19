#include "ui/SummonItemWindow.h"
#include "InputScale.h"

#include "TextRender.h"
#include "ui/UiDraw.h"
#include "ui/NoticeWindow.h"
#include "ui/ItemTip.h"
#include "utils.hpp"
#include "core/ItemLibrary.hpp"
#include "core/ItemStore.hpp"
#include "core/EquipCatalog.hpp"
#include "core/NeidanSkill.hpp"    // 内丹提示：lua 取描述（技能说明 + 技能等级）
#include "core/SummonUsableItems.hpp"
#include "war/BattleItems.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>

namespace
{

bool ReadLoose(const char* rel, std::vector<uint8_t>& out)
{
    std::ifstream in(ResDataPathGbk(rel).c_str(), std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return !out.empty();
}

// lua 物品.lua：道具网格 @ (30,40)，创建格子(50,50,1,1,4,6)
const int kGridX = 30, kGridY = 40;
const int kCell = 50, kPitch = 51;
const int kCols = 6, kRows = 4;

std::string StripMarkup(const std::string& in)
{
    std::string out;
    out.reserve(in.size());
    for (size_t i = 0; i < in.size();)
    {
        if (in[i] == '#' && i + 1 < in.size())
        {
            const char n = in[i + 1];
            if (n == '#') { out += '#'; i += 2; continue; }
            if (n == 'r') { out += '\n'; i += 2; continue; }
            if (n == 'n' || n == 'b' || n == 'u' || n == 'K' || n == 'k' ||
                n == 'R' || n == 'G' || n == 'B' || n == 'W' || n == 'Y' || n == 'C')
            { i += 2; continue; }
            if (n == 'c' && i + 7 < in.size()) { i += 8; continue; }
            if (n >= '0' && n <= '9')
            {
                size_t j = i + 1;
                while (j < in.size() && in[j] >= '0' && in[j] <= '9' && j - i <= 3) ++j;
                i = j;
                continue;
            }
        }
        out += in[i];
        ++i;
    }
    return out;
}

} // namespace

SummonItemWindow::SummonItemWindow() = default;

SummonItemWindow::~SummonItemWindow()
{
    ClearIcons();
    closeBtn_.reset();
    releaseBtn_.reset();
    useBtn_.reset();
    panelWas_.Destroy();
    selWas_.Destroy();
    hiWas_.Destroy();
    tipWas_.Destroy();
    panelTex_ = nullptr;
    selTex_ = nullptr;
    hiTex_ = nullptr;
}

void SummonItemWindow::ClearIcons()
{
    for (auto& kv : icons_)
        if (kv.second) kv.second->Release();
    icons_.clear();
    iconMissing_.clear();
}

SDL_Texture* SummonItemWindow::IconTexture(int itemId)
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
        Log("[SUMMONITEM] 图标缺失: %s\n", rel.c_str());
        return nullptr;
    }
    icons_[itemId] = img;
    return img->AcquireTexture(r_);
}

bool SummonItemWindow::Init(SDL_Renderer* r, int screenW, int screenH)
{
    r_ = r;
    screenW_ = screenW;
    screenH_ = screenH;
    if ((screenW_ <= 0 || screenH_ <= 0) && r_)
        SDL_GetRendererOutputSize(r_, &screenW_, &screenH_);

    if (!inited_)
    {
        std::vector<uint8_t> buf;
        // lua 物品.lua:9 → gires2/0x6E7274CB.tcp
        if (ReadLoose("gires2/0x6E7274CB.tcp", buf) &&
            panelWas_.LoadFromMemory(r_, buf.data(), buf.size()))
        {
            const WasFrame* pf = panelWas_.GetFrame(0);
            panelTex_ = pf ? pf->tex : nullptr;
            panelW_ = pf ? pf->width : kPanelW;
            panelH_ = pf ? pf->height : kPanelH;
        }
        if (!panelTex_)
            Log("[SUMMONITEM] 背景 gires2/0x6E7274CB.tcp 缺失，使用纯色兜底\n");
        else
            Log("[SUMMONITEM] 背景 0x6E7274CB %dx%d（lua 窗口逻辑 %dx%d）\n",
                panelW_, panelH_, kPanelW, kPanelH);

        // 选中框 / 悬停高亮（lua 物品网格2: selectframe / high_light_frame）
        if (ReadLoose("gires2/dialog/selectframe.tcp", buf) &&
            selWas_.LoadFromMemory(r_, buf.data(), buf.size()))
        {
            const WasFrame* f = selWas_.GetFrame(0);
            selTex_ = f ? f->tex : nullptr;
            selW_ = f ? f->width : 0;
            selH_ = f ? f->height : 0;
        }
        if (ReadLoose("gires2/dialog/high_light_frame.tcp", buf) &&
            hiWas_.LoadFromMemory(r_, buf.data(), buf.size()))
        {
            const WasFrame* f = hiWas_.GetFrame(0);
            hiTex_ = f ? f->tex : nullptr;
            hiW_ = f ? f->width : 0;
            hiH_ = f ? f->height : 0;
        }

        // 与 BagWindow 完全同一份提示底框，避免召唤兽物品窗提示样式漂移
        if (ReadLoose("gires4/经典红木/元件按钮/透明框_2.tcp", buf) &&
            tipWas_.LoadFromMemory(r_, buf.data(), buf.size()))
        {
            const WasFrame* f = tipWas_.GetFrame(0);
            Log("[SUMMONITEM] 物品提示底框 透明框_2 帧0=%dx%d\n",
                f ? f->width : -1, f ? f->height : -1);
        }
        else
            Log("[SUMMONITEM] 物品提示底框 透明框_2 缺失，使用纯色兜底\n");

        closeBtn_.reset(new MultiSelectButton());
        closeBtn_->Init(r_, MultiSelectButton::Style::Button,
                        "gires4/经典红木/窗口底图/关闭按钮.tcp", "", "", 23, 23);
        closeBtn_->OnClick = [this]() { Close(); };

        releaseBtn_.reset(new MultiSelectButton());
        releaseBtn_->Init(r_, MultiSelectButton::Style::Button,
                          "gires4/经典红木/元件按钮/按钮.tcp", "放   生", "", 86, 24);
        releaseBtn_->OnClick = [this]()
        {
            if (!summonNid_.empty() && OnRelease) OnRelease(summonNid_);
        };

        useBtn_.reset(new MultiSelectButton());
        useBtn_->Init(r_, MultiSelectButton::Style::Button,
                      "gires4/经典红木/元件按钮/按钮.tcp", "使   用", "", 86, 24);
        useBtn_->OnClick = [this]()
        {
            if (selected_ < 0 || selected_ >= (int)slots_.size()) return;
            if (!summonNid_.empty() && OnUseItem) OnUseItem(summonNid_, selected_);
        };

        // 右侧 4 个物品栏标签：lua 召唤物品窗用的是 创建物品网格2（同角色背包分页）
        for (int i = 0; i < 4; ++i)
        {
            tabBtn_[i].reset(new MultiSelectButton());
            if (!tabBtn_[i]->Init(r_, MultiSelectButton::Style::Tab, "gires2/0x56F796BC.tcp"))
            {
                Log("[SUMMONITEM] 物品栏标签素材缺失：gires2/0x56F796BC.tcp\n");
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

        inited_ = true;
    }

    // lua 打开：置坐标(410, (引擎.高度 - 315) // 2)
    CenterRight(screenW_, screenH_);
    Layout();
    return true;
}

void SummonItemWindow::SetSummon(const std::string& nid, const std::string& name)
{
    summonNid_ = nid;
    summonName_ = name;
}

void SummonItemWindow::CenterRight(int screenW, int screenH)
{
    if (screenW > 0) screenW_ = screenW;
    if (screenH > 0) screenH_ = screenH;
    windowX = 410;                                  // lua 置坐标(410, ...)
    windowY = std::max(0, (screenH_ - kPanelH) / 2);
}

void SummonItemWindow::Toggle(int screenW, int screenH)
{
    if (isOpen)
    {
        Close();
        return;
    }
    CenterRight(screenW, screenH);
    Layout();
    Open();
    Refresh();
    Log("[SUMMONITEM] 打开 召唤nid=%s 名称=%s 格子=%d\n",
        summonNid_.c_str(), summonName_.c_str(), (int)slots_.size());
}

void SummonItemWindow::Refresh()
{
    if (roleId_ > 0)
    {
        Inventory::Get().SetRole(roleId_);
        Inventory::Get().ReloadFromDb();
    }
    slots_ = Inventory::Get().Slots();

    if (tabPage_ < 1) tabPage_ = 1;
    if (tabPage_ > PageCount()) tabPage_ = PageCount();
    RebuildCellMap();
    LayoutTabs();

    int usable = 0;
    for (int i = 0; i < (int)slots_.size(); ++i)
        if (SlotUsable(i)) ++usable;
    Log("[SUMMONITEM] 刷新背包 格子=%d 页=%d/%d 召唤可用=%d\n",
        (int)slots_.size(), tabPage_, PageCount(), usable);
}

void SummonItemWindow::SetBagPages(int pages)
{
    if (pages < 1) pages = 1;
    if (pages > 4) pages = 4;
    bagPages_ = pages;
    if (tabPage_ > bagPages_) tabPage_ = bagPages_;
    if (isOpen)
    {
        RebuildCellMap();
        LayoutTabs();
    }
}

void SummonItemWindow::RebuildCellMap()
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

void SummonItemWindow::SetPage(int page)
{
    if (page < 1) page = 1;
    if (page > PageCount()) page = PageCount();
    tabPage_ = page;
    selected_ = -1;
    hover_ = -1;
    rightDown_ = -1;
    RebuildCellMap();
    LayoutTabs();
    Log("[SUMMONITEM] 切换物品栏 %d（每页 24 格，共 %d 页）\n", tabPage_, PageCount());
}

bool SummonItemWindow::SlotUsable(int idx) const
{
    if (idx < 0 || idx >= (int)slots_.size()) return false;
    const InvSlot& s = slots_[idx];
    if (s.count <= 0 || s.name.empty()) return false;
    // lua 物品:召唤是否可用 = 脚本「对象 & 2」；按脚本目录白名单判定
    return SummonUsable::Is(s.name.c_str());
}

void SummonItemWindow::Layout()
{
    if (closeBtn_)   closeBtn_->SetBounds(windowX + kPanelW - 26, windowY + 2, 23, 23);
    if (releaseBtn_) releaseBtn_->SetBounds(windowX + 63, windowY + 265, 86, 24);
    if (useBtn_)     useBtn_->SetBounds(windowX + 207, windowY + 265, 86, 24);
    LayoutTabs();
}

void SummonItemWindow::LayoutTabs()
{
    for (int i = 0; i < 4; ++i)
    {
        if (!tabBtn_[i]) continue;
        // lua 创建物品网格2：x+310, y+i*49-49（网格 30,40）
        tabBtn_[i]->SetBounds(windowX + 340, windowY + 40 + i * 49, 0, 0);
        tabBtn_[i]->SetVisible(i < PageCount());
        tabBtn_[i]->SetSelected(i == tabPage_ - 1, false);
    }
}

int SummonItemWindow::SlotAt(int mx, int my) const
{
    const int lx = mx - (windowX + kGridX);
    const int ly = my - (windowY + kGridY);
    if (lx < 0 || ly < 0) return -1;
    int col = lx / kPitch, row = ly / kPitch;
    if (col >= kCols || row >= kRows) return -1;
    if (lx % kPitch >= kCell || ly % kPitch >= kCell) return -1;   // 1px 间距不算格子
    const int cell = row * kCols + col;
    return cellSlots_[cell];
}

bool SummonItemWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kPanelW &&
           my >= windowY && my < windowY + kPanelH;
}

bool SummonItemWindow::IsDragArea(int mx, int my) const
{
    // 全窗空白可拖（lua 窗口口径）；格子上不拖窗（格子要拿取），按钮自己认领按下
    if (!IsInWindow(mx, my)) return false;
    if (SlotAt(mx, my) >= 0) return false;
    return true;
}

void SummonItemWindow::DrawGrid()
{
    TextStyle cnt;
    cnt.size = 14;
    cnt.color = SDL_Color{ 255, 255, 255, 255 };
    cnt.shadow = true;
    cnt.align = TextAlign::Left;

    for (int cell = 0; cell < kCols * kRows; ++cell)
    {
        const int idx = cellSlots_[cell];
        if (idx < 0 || idx >= (int)slots_.size()) continue;
        if (slots_[idx].count <= 0) continue;
        const int col = cell % kCols, row = cell / kCols;
        const int x = windowX + kGridX + col * kPitch;
        const int y = windowY + kGridY + row * kPitch;

        SDL_Rect clip{ x, y, kCell, kCell };
        SDL_RenderSetClipRect(r_, &clip);
        SDL_Texture* icon = IconTexture(slots_[idx].itemId);
        if (icon)
        {
            SDL_Rect dst{ x, y, kCell, kCell };       // lua 物品:置拉伸(50,50)
            UiDraw::Blit(r_, icon, nullptr, &dst);
        }
        else
            UiDraw::Frame(r_, x, y, kCell, kCell, 120, 110, 90, 200);

        if (slots_[idx].count > 1)
        {
            char buf[16];
            std::snprintf(buf, sizeof(buf), "%d", slots_[idx].count);
            SDL_Rect cb{ x + 1, y, kCell - 2, 16 };
            TextRender::Get().DrawIn(buf, cb, cnt);
        }

        // lua 道具网格:前显示2 → 召唤是否可用=false 盖 50x50 黑 (0,0,0,180)
        if (!SlotUsable(idx))
            UiDraw::Fill(r_, x, y, kCell, kCell, 0, 0, 0, 180);

        SDL_RenderSetClipRect(r_, nullptr);

        if (idx == selected_ && selTex_)
        {
            SDL_Rect sb{ x, y, selW_ > 0 ? selW_ : kCell, selH_ > 0 ? selH_ : kCell };
            UiDraw::Blit(r_, selTex_, nullptr, &sb);
        }
        if (idx == hover_ && hiTex_)
        {
            SDL_Rect hb{ x, y, hiW_ > 0 ? hiW_ : kCell, hiH_ > 0 ? hiH_ : kCell };
            UiDraw::Blit(r_, hiTex_, nullptr, &hb);
        }
    }
}

void SummonItemWindow::DrawTooltip(int idx, int mx, int my)
{
    if (idx < 0 || idx >= (int)slots_.size()) return;
    const InvSlot& s = slots_[idx];
    if (s.count <= 0) return;

    const ItemDef* idef = ItemById(s.itemId);
    const BattleItemDef* bdef = BattleItemByName(s.name.c_str());
    std::string name = !s.name.empty() ? s.name
                     : (idef ? idef->name : (bdef ? bdef->name : "未知物品"));
    // 与 BagWindow 一样保留 #G/#Y/#R 标记，交给 ItemTip 的富文本解析
    std::string desc = (idef && idef->desc) ? idef->desc : (bdef && bdef->desc ? bdef->desc : "");

    std::string attr;
    std::string category;
    if (!s.nid.empty())
    {
        LuaValue d;
        if (ItemStore::LoadItemData(s.nid, &d))
        {
            const bool isEquip =
                (d.Has("是否装备") && d["是否装备"].AsBool()) ||
                EquipCatalog::ByName(name) != nullptr ||
                d.Has("等级需求") || d.Has("基本属性") || d.Has("装备类别");
            if (isEquip) attr = ItemTip::BuildEquipDescText(d);
            // 召唤兽内丹：lua scripts\item\召唤兽\召唤兽内丹.lua:取描述() 的「技能说明 + 技能等级」
            else if (name == "召唤兽内丹") attr = NeidanSkill::ItemDescText(d);
            if (d.Has("类别")) category = d["类别"].AsStr();
        }
    }

    int iconId = s.itemId;
    if (iconId <= 0 && idef) iconId = idef->id;

    // BagWindow::DrawTipPanel 的锚点是鼠标 +50,+50；这里完全照搬。
    ItemTip::Draw(r_, tipWas_, name, desc, attr, iconId,
                  mx + 50, my + 50, screenW_, screenH_,
                  [this](int id) { return IconTexture(id); },
                  category);
}

void SummonItemWindow::Render()
{
    if (!isOpen || !r_) return;

    if (panelTex_)
    {
        SDL_Rect dst{ windowX, windowY, panelW_, panelH_ };
        UiDraw::Blit(r_, panelTex_, nullptr, &dst);
    }
    else
    {
        UiDraw::Fill(r_, windowX, windowY, kPanelW, kPanelH, 30, 22, 18, 240);
        UiDraw::Frame(r_, windowX, windowY, kPanelW, kPanelH, 200, 170, 120);
    }

    DrawGrid();

    for (int i = 0; i < 4; ++i)
        if (tabBtn_[i]) tabBtn_[i]->Render();

    if (closeBtn_)   closeBtn_->Render();
    if (releaseBtn_) releaseBtn_->Render();
    if (useBtn_)     useBtn_->Render();

    // 与 BagWindow 一致：物品提示必须最后画，盖住格子/按钮/标签，不能被按钮遮住下半截
    if (hover_ >= 0)
    {
        int mx = 0, my = 0;
        inputs::Mouse(&mx, &my);
        DrawTooltip(hover_, mx, my);
    }

    // 提示统一走公共弹窗（lua 窗口层:提示窗口），窗口内不再画那行小字
}

bool SummonItemWindow::HandleEvent(const SDL_Event& e)
{
    if (!isOpen) return false;

    // 右侧物品栏标签：左键按下/弹起先交给单选按钮
    if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP ||
        e.type == SDL_MOUSEMOTION)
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

    // lua 右键弹起 = 使用：右键必须先在这里判，命中格子就吃掉，不能落到基类的"右键关窗"
    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_RIGHT)
    {
        const int idx = SlotAt(e.button.x, e.button.y);
        if (idx >= 0 && idx < (int)slots_.size() && slots_[idx].count > 0)
        {
            rightDown_ = idx;
            selected_ = idx;
            Layout();
            return true;
        }
        return UIWindow::HandleEvent(e);       // 不在格子上 → 右键关窗（同 lua 窗口）
    }
    if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_RIGHT)
    {
        const int idx = SlotAt(e.button.x, e.button.y);
        if (rightDown_ >= 0)
        {
            const int hit = rightDown_;
            rightDown_ = -1;
            if (idx == hit && hit < (int)slots_.size())
            {
                if (!SlotUsable(hit))
                {
                    ShowToast("#R该物品无法使用。");
                    return true;
                }
                if (!summonNid_.empty() && OnUseItem) OnUseItem(summonNid_, hit);
            }
            return true;
        }
    }

    bool consumed = UIWindow::HandleEvent(e);
    if (!IsOpen()) return consumed;

    int mx = 0, my = 0;
    if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP)
    { mx = e.button.x; my = e.button.y; }
    else if (e.type == SDL_MOUSEMOTION)
    { mx = e.motion.x; my = e.motion.y; }

    consumed |= closeBtn_->HandleEventAt(e, mx, my);
    consumed |= releaseBtn_->HandleEventAt(e, mx, my);
    consumed |= useBtn_->HandleEventAt(e, mx, my);

    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT)
    {
        const int idx = SlotAt(mx, my);
        if (idx >= 0 && idx < (int)slots_.size() && slots_[idx].count > 0)
        {
            selected_ = idx;                    // lua 左键=选中
            Layout();
            consumed = true;
        }
        else if (IsInWindow(mx, my))
        {
            if (!consumed) KeepPendingDrag(); // 空白处：这一下照样能拖窗
            consumed = true;
        }
    }

    if (e.type == SDL_MOUSEMOTION)
    {
        const int idx = SlotAt(mx, my);
        hover_ = (idx >= 0 && idx < (int)slots_.size()) ? idx : -1;
    }

    return consumed;
}

void SummonItemWindow::Update()
{
    if (!isOpen) return;
}

void SummonItemWindow::ShowToast(const std::string& text, int ms)
{
    // lua 窗口层:提示窗口(str)：屏幕中央公共提示弹窗（+ sound/addon/sysmsg.wav）。
    //   以前是在格子下面画一行小黄字，跟 BagWindow 的口径不一致，这里统一走弹窗。
    (void)ms;
    toast_.clear();
    toastUntil_ = 0;
    if (text.empty()) return;
    NoticeWindow::Get().Add(text);
}
