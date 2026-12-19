// ============================================================================
//  ChildWindow.cpp -- 孩子窗口（lua 界面\窗口\界面\孩子.lua）
// ============================================================================

#include "ui/ChildWindow.h"

#include "DatabaseInit.hpp"
#include "ui/UiDraw.h"
#include "ui/TextRender.h"
#include "ui/ItemTip.h"
#include "core/ActivityLimit.hpp"
#include "core/ItemLibrary.hpp"
#include "core/utils.hpp"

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

// 装备属性表 → 孩子五维（lua 角色_穿戴孩子装备）
long long EquipAttrOf(const LuaValue& data, const char* key)
{
    if (!data.tab) return 0;
    auto it = data.tab->find("装备属性");
    if (it == data.tab->end() || !it->second.tab) return 0;
    auto a = it->second.tab->find(key);
    if (a == it->second.tab->end()) return 0;
    const LuaValue& v = a->second;
    return v.isfloat ? (long long)v.fval : v.num;
}

void ApplyEquipAttrs(Child& c, const LuaValue& data, int sign)
{
    c.qizhi  += sign * EquipAttrOf(data, "气质");
    c.wuxing += sign * EquipAttrOf(data, "悟性");
    c.zhili  += sign * EquipAttrOf(data, "智力");
    c.naili  += sign * EquipAttrOf(data, "耐力");
    c.neili  += sign * EquipAttrOf(data, "内力");
}

} // namespace

ChildWindow::ChildWindow() = default;

ChildWindow::~ChildWindow()
{
    for (auto& kv : icons_) delete kv.second;
    icons_.clear();
    panel_.Destroy();
    tipWas_.Destroy();
}

bool ChildWindow::Init(SDL_Renderer* r, int screenW, int screenH)
{
    r_ = r;
    renderer = r;

    std::vector<uint8_t> buf;
    if (!ReadLooseRes("gires2/0xCB73AC69.tcp", buf)) return false;
    if (!panel_.LoadFromMemory(r, buf.data(), buf.size())) return false;
    if (ReadLooseRes("gires4/经典红木/元件按钮/物品栏-格子.tcp", buf))
        cellWas_.LoadFromMemory(r, buf.data(), buf.size());
    if (ReadLooseRes("gires4/经典红木/元件按钮/透明框_2.tcp", buf))
        tipLoaded_ = tipWas_.LoadFromMemory(r, buf.data(), buf.size());

    closeBtn_.reset(new MultiSelectButton());
    closeBtn_->Init(r, MultiSelectButton::Style::Button,
                    "gires4/经典红木/窗口底图/关闭按钮.tcp", "", "", 23, 23);
    closeBtn_->OnClick = [this]() { Close(); };

    auto makeMid = [&](const char* text) {
        std::unique_ptr<MultiSelectButton> b(new MultiSelectButton());
        b->Init(r, MultiSelectButton::Style::Button,
                "gires4/经典红木/元件按钮/按钮.tcp", text, "", 75, 24);
        return b;
    };

    for (int k = 0; k < 3; ++k)
    {
        talentBtn_[k] = makeMid(k == 0 ? "天资一" : (k == 1 ? "天资二" : "天资三"));
        talentBtn_[k]->OnClick = [this, k]()
        {
            if (current_ < 1 || current_ > (int)children_.size()) return;
            if (!pendingTalent_.empty())
            {
                children_[current_ - 1].talent[k] = pendingTalent_;
                ChildStore::RefreshRating(children_[current_ - 1]);
                Save();
                if (OnToast) OnToast("#Y你的孩子获得新的天资#G" + pendingTalent_);
                pendingTalent_.clear();
                return;
            }
            std::string desc = ChildStore::TalentDescription(children_[current_ - 1], k + 1);
            if (!desc.empty() && OnShowTalent) OnShowTalent(desc);
        };
    }

    renameBtn_ = makeMid("更改乳名");
    renameBtn_->OnClick = [this]()
    {
        if (current_ < 1 || current_ > (int)children_.size()) return;
        std::string n = nameBox_ ? nameBox_->GetText() : std::string();
        if (n.empty())
        {
            if (OnToast) OnToast("#Y名称不能为空");
            return;
        }
        if (n.size() > 60) n = n.substr(0, 60);
        children_[current_ - 1].name = n;
        Save();
        if (OnToast) OnToast("#Y改名成功！");
    };

    fightBtn_.reset(new MultiSelectButton());
    fightBtn_->Init(r, MultiSelectButton::Style::Button,
                    "gires4/经典红木/元件按钮/小按钮.tcp", "参战", "", 58, 22);
    fightBtn_->OnClick = [this]()
    {
        if (current_ < 1 || current_ > (int)children_.size()) return;
        ChildStore::ToggleFight(children_, current_);
        Save();
        if (OnToast) OnToast(children_[current_ - 1].fighting ? "已参战" : "已取消参战");
    };

    useBtn_.reset(new MultiSelectButton());
    useBtn_->Init(r, MultiSelectButton::Style::Button,
                  "gires4/经典红木/元件按钮/小按钮.tcp", "使用", "", 58, 22);
    useBtn_->OnClick = [this]()
    {
        if (selectedBag_ >= 0 && selectedBag_ < (int)bag_.size())
            UseBagItem(selectedBag_, false);
    };

    useAllBtn_ = makeMid("整组使用");
    useAllBtn_->OnClick = [this]()
    {
        if (selectedBag_ >= 0 && selectedBag_ < (int)bag_.size())
            UseBagItem(selectedBag_, true);
    };

    // 右侧 4 个物品栏标签：lua 孩子物品网格 创建 '物品栏1..4'，
    // 位置 (x+308, y + i*52 - 52)，素材 gires/0xC3622E6B.tcp。
    for (int i = 0; i < 4; ++i)
    {
        tabBtn_[i].reset(new MultiSelectButton());
        if (!tabBtn_[i]->Init(r, MultiSelectButton::Style::Tab,
                              "gires/0xC3622E6B.tcp"))
        {
            Log("[CHILD] 物品栏标签素材缺失：gires/0xC3622E6B.tcp\n");
            break;
        }
        tabBtn_[i]->OnToggle = [this, i](bool on)
        {
            if (!on)
            {
                if (tabBtn_[i]) tabBtn_[i]->SetSelected(true, false);
                return;
            }
            tabPage_ = i + 1;
            for (int k = 0; k < 4; ++k)
                if (k != i && tabBtn_[k]) tabBtn_[k]->SetSelected(false, false);
            selectedBag_ = -1;
            RebuildBagMap();
            Log("[CHILD] 切换物品栏 %d（每页 24 格，共 %d 页）\n", tabPage_, PageCount());
        };
    }
    if (tabBtn_[0]) tabBtn_[0]->SetSelected(true, false);

    TTF_Font* f = TextRender::Get().Font(14, false);
    nameBox_.reset(new TextBox(f, SDL_Color{ 255, 255, 255, 255 }, 150, 18));
    nameBox_->SetMaxLength(20);
    nameBox_->SetFocused(false);

    screenW_ = screenW;
    screenH_ = screenH;
    windowX = (screenW > 0) ? (screenW - kPanelW) / 2 : 0;
    windowY = (screenH > 0) ? (screenH - kPanelH) / 2 : 0;

    Layout();
    return true;
}

void ChildWindow::CenterOn(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    windowX = (screenW - kPanelW) / 2;
    windowY = (screenH - kPanelH) / 2;
    Layout();
}

void ChildWindow::Toggle(int screenW, int screenH)
{
    if (IsOpen())
    {
        Close();
        return;
    }
    CenterOn(screenW, screenH);
    Refresh();
    Open();
    Activate();          // 打开即活动：第一次点击右侧物品栏/按钮就能直接生效
}

void ChildWindow::SetRole(RoleInfo* role)
{
    role_ = role;
    rid_ = role ? role->DBNum("id") : 0;
}

void ChildWindow::Refresh()
{
    children_.clear();
    if (role_ && role_->HasData()) ChildStore::LoadAll(*role_, children_);
    current_ = children_.empty() ? 0 : 1;
    equips_.clear();
    selectedBag_ = -1;
    pendingTalent_.clear();
    LoadBag();
    if (!children_.empty()) SelectChild(1);
    else if (nameBox_) nameBox_->SetText("");
    Layout();
}

void ChildWindow::SelectChild(int idx)
{
    if (idx < 1 || idx > (int)children_.size()) return;
    current_ = idx;
    if (nameBox_) nameBox_->SetText(children_[idx - 1].name);
    LoadEquips();
    EnsureAnim();
}

void ChildWindow::LoadEquips()
{
    equips_.clear();
    equips_.resize(5);
    if (rid_ > 0 && current_ > 0)
        ChildEquipStore::Load(rid_, current_, &equips_);
}

void ChildWindow::LoadBag()
{
    bag_.clear();
    if (rid_ > 0) ItemStore::LoadBag(rid_, bag_);

    if (tabPage_ < 1) tabPage_ = 1;
    if (tabPage_ > PageCount()) tabPage_ = PageCount();
    RebuildBagMap();
}

int ChildWindow::PageCount() const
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
void ChildWindow::RebuildBagMap()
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
    if (selectedBag_ >= 0 && std::find(cellBag_.begin(), cellBag_.end(), selectedBag_) == cellBag_.end())
        selectedBag_ = -1;
}

void ChildWindow::EnsureAnim()
{
    if (current_ < 1 || current_ > (int)children_.size()) return;
    int shape = (children_[current_ - 1].sex == "女") ? 420 : 400;
    if (anim_ && animShape_ == shape) return;
    anim_.reset(new HeroAnim());
    animShape_ = shape;
    anim_->LoadFromMemory(r_, shape);
    Log("[CHILD] 外形 %d 动画 loaded=%d\n", shape, (int)anim_->loaded);
    anim_->Play(HeroAnim::Action::Stand);
    anim_->SetDirection(0);
}

void ChildWindow::Layout()
{
    if (!closeBtn_) return;
    closeBtn_->SetBounds(windowX + kPanelW - 26, windowY + 1, 23, 23);

    for (int k = 0; k < 3; ++k)
        if (talentBtn_[k]) talentBtn_[k]->SetBounds(windowX + 18, windowY + 158 + k * 28, 75, 24);

    if (renameBtn_)  renameBtn_->SetBounds(windowX + 115, windowY + 190, 75, 24);
    if (fightBtn_)   fightBtn_->SetBounds(windowX + 115, windowY + 220, 58, 22);
    if (useBtn_)     useBtn_->SetBounds(windowX + 178, windowY + 220, 58, 22);
    if (useAllBtn_)  useAllBtn_->SetBounds(windowX + 241, windowY + 220, 75, 24);

    if (nameBox_) nameBox_->SetPosition(windowX + 109, windowY + 164);

    for (int i = 0; i < 4; ++i)
    {
        if (!tabBtn_[i]) continue;
        tabBtn_[i]->SetBounds(windowX + 308 + 35, windowY + 255 + i * 52, 0, 0);
        tabBtn_[i]->SetVisible(i < PageCount());
    }
}

bool ChildWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kPanelW &&
           my >= windowY && my < windowY + kPanelH;
}

bool ChildWindow::IsDragArea(int mx, int my) const
{
    // 全窗空白可拖（lua 窗口口径）；输入框/按钮/列表会认领按下
    return IsInWindow(mx, my);
}

void ChildWindow::OnMove()
{
    Layout();
}

void ChildWindow::Save()
{
    if (!role_ || !role_->HasData()) return;
    std::string err;
    if (!ChildStore::SaveAll(*role_, children_, &err))
    {
        if (OnToast) OnToast("#R保存失败：" + err);
    }
}

SDL_Texture* ChildWindow::IconTexture(const std::string& itemName)
{
    const ItemDef* d = ItemByName(itemName.c_str());
    if (!d || !r_) return nullptr;
    int id = d->id;
    if (icons_.count(id)) return icons_[id] ? icons_[id]->AcquireTexture(r_) : nullptr;
    if (iconMissing_.count(id)) return nullptr;
    const std::string rel = ItemIconRelPath(id);
    Image* img = Image::CreateFromFile(ResDataPathGbk(rel.c_str()).c_str());
    if (!img)
    {
        iconMissing_[id] = true;
        return nullptr;
    }
    icons_[id] = img;
    return img->AcquireTexture(r_);
}

void ChildWindow::DrawTexts()
{
    if (current_ < 1 || current_ > (int)children_.size())
    {
        TextStyle st;
        st.size = 15;
        st.color = SDL_Color{ 255, 240, 200, 255 };
        SDL_Rect box = { windowX + 18, windowY + 40, 300, 20 };
        TextRender::Get().DrawIn("还没有孩子，去找 NPC 超级管家领养", box, st);
        return;
    }

    const Child& c = children_[current_ - 1];
    char buf[64];

    struct LabelDef { const char* label; int lx, vx, y; };
    static const LabelDef kLabels[] = {
        { "气质", 20, 56, 37 },
        { "悟性", 20, 56, 58 },
        { "智力", 20, 56, 81 },
        { "耐力", 20, 56, 104 },
        { "内力", 20, 56, 127 },
        { "亲密", 98, 138, 37 },
        { "孝心", 98, 138, 58 },
        { "温饱", 98, 138, 81 },
        { "疲劳", 98, 138, 104 },
        { "状态", 98, 138, 127 },
    };
    const long long kValues[] = {
        c.qizhi, c.wuxing, c.zhili, c.naili, c.neili,
        c.intimacy, c.xiaoxin, c.wenbao, c.pilaio
    };

    for (int i = 0; i < 10; ++i)
    {
        TextStyle st;
        st.size = 15;
        st.color = SDL_Color{ 90, 240, 120, 255 };
        SDL_Rect lb = { windowX + kLabels[i].lx, windowY + kLabels[i].y, 40, 18 };
        TextRender::Get().DrawIn(kLabels[i].label, lb, st);

        st.color = SDL_Color{ 255, 240, 200, 255 };
        std::string v = (i == 9) ? c.status : std::to_string(kValues[i]);
        SDL_Rect vb = { windowX + kLabels[i].vx, windowY + kLabels[i].y, 80, 18 };
        TextRender::Get().DrawIn(v, vb, st);
    }

    // 参战状态 / 职业评价
    TextStyle st;
    st.size = 15;
    st.color = c.fighting ? SDL_Color{ 90, 240, 120, 255 } : SDL_Color{ 220, 220, 220, 255 };
    SDL_Rect fb = { windowX + 300, windowY + 125, 95, 20 };
    TextRender::Get().DrawIn(c.fighting ? "参战中" : "未参战", fb, st);

    st.color = SDL_Color{ 255, 240, 200, 255 };
    SDL_Rect rb = { windowX + 300, windowY + 105, 95, 20 };
    snprintf(buf, sizeof(buf), "评价:%lld", c.rating);
    TextRender::Get().DrawIn(buf, rb, st);

    // 孩子列表
    for (int i = 0; i < (int)children_.size() && i < 6; ++i)
    {
        st.size = 15;
        st.color = (i + 1 == current_) ? SDL_Color{ 255, 220, 80, 255 } : SDL_Color{ 245, 245, 245, 255 };
        SDL_Rect lb = { windowX + 174, windowY + 37 + i * 18, 63, 18 };
        TextRender::Get().DrawIn(children_[i].name, lb, st);
    }
}

void ChildWindow::DrawEquips()
{
    static const int kSlotPos[4][2] = { {0,0}, {63,0}, {0,58}, {0,115} };
    for (int part = 1; part <= 4; ++part)
    {
        SDL_Rect r = { windowX + 260 + kSlotPos[part-1][0], windowY + 42 + kSlotPos[part-1][1], 50, 50 };
        if (cellWas_.GetWidth() > 0) cellWas_.Render(r_, r.x, r.y);
        else UiDraw::Frame(r_, r.x, r.y, r.w, r.h, 70, 60, 40, 200);
        if (part - 1 < (int)equips_.size() && !equips_[part].name.empty())
        {
            SDL_Texture* tex = IconTexture(equips_[part].name);
            if (tex) UiDraw::Blit(r_, tex, nullptr, &r);
            else UiDraw::Fill(r_, r.x, r.y, r.w, r.h, 30, 30, 30, 200);
        }
    }
}

void ChildWindow::DrawBag()
{
    for (int i = 0; i < 24; ++i)
    {
        int col = i % 6, row = i / 6;
        SDL_Rect cell = { windowX + 35 + col * 50, windowY + 255 + row * 50, 50, 50 };
        if (cellWas_.GetWidth() > 0) cellWas_.Render(r_, cell.x, cell.y);
        else UiDraw::Frame(r_, cell.x, cell.y, cell.w, cell.h, 70, 60, 40, 200);
    }

    for (int vi = 0; vi < 24; ++vi)
    {
        const int bi = cellBag_[vi];
        if (bi < 0 || bi >= (int)bag_.size()) continue;

        const DbItem& it = bag_[bi];
        int col = vi % 6, row = vi / 6;
        SDL_Rect cell = { windowX + 35 + col * 50, windowY + 255 + row * 50, 50, 50 };
        SDL_Rect inner = { cell.x + 2, cell.y + 2, 46, 46 };
        SDL_Texture* tex = IconTexture(it.name);
        if (tex) UiDraw::Blit(r_, tex, nullptr, &inner);

        // lua 道具栏:前显示2：不属于孩子装备/成长道具的格子盖黑色半透明，仍可看见图标
        const bool usable = ChildStore::IsChildEquip(it.name) ||
                            ChildStore::IsGrowthItem(it.name) ||
                            it.name == "仙童果" || it.name == "孝经" ||
                            it.name == "金丹" || it.name == "猕猴桃";
        if (!usable)
            UiDraw::Fill(r_, cell.x, cell.y, cell.w, cell.h, 0, 0, 0, 180);

        if (bi == selectedBag_)
            UiDraw::Frame(r_, cell.x, cell.y, cell.w, cell.h, 255, 220, 80, 255);

        if (it.count > 1)
        {
            TextStyle st; st.size = 13; st.color = SDL_Color{ 255, 255, 255, 255 };
            char b[16]; snprintf(b, sizeof(b), "%d", it.count);
            SDL_Rect tb = { cell.x + 32, cell.y + 32, 18, 16 };
            TextRender::Get().DrawIn(b, tb, st);
        }
    }
}

void ChildWindow::Render()
{
    if (!isOpen || !r_) return;
    panel_.Render(r_, windowX, windowY);

    // 孩子外形：lua 显示在 (x+345, y+196)
    if (anim_)
        anim_->Render(r_, windowX + 345, windowY + 196);

    DrawEquips();
    DrawBag();
    DrawTexts();

    // 右侧物品栏标签：1~4 页按角色转生显示（与 BagWindow 一致），必须在物品网格之后画
    for (int i = 0; i < 4; ++i)
        if (tabBtn_[i]) tabBtn_[i]->Render();

    if (closeBtn_) closeBtn_->Render();
    for (int k = 0; k < 3; ++k) if (talentBtn_[k]) talentBtn_[k]->Render();
    if (renameBtn_) renameBtn_->Render();
    if (fightBtn_) fightBtn_->Render();
    if (useBtn_) useBtn_->Render();
    if (useAllBtn_) useAllBtn_->Render();
    if (nameBox_) nameBox_->Draw(r_, windowX + 109, windowY + 164);

    DrawTooltip(hoverBag_, hoverX_, hoverY_);
}

void ChildWindow::DrawTooltip(int bagIndex, int mx, int my)
{
    if (!tipLoaded_ || bagIndex < 0 || bagIndex >= (int)bag_.size()) return;
    const DbItem& item = bag_[bagIndex];
    const ItemDef* ed = ItemByName(item.name.c_str());
    std::string desc = ed ? ed->desc : "";
    std::string attr = ItemTip::BuildEquipDescText(item.data);
    int iconId = ed ? ed->id : 0;
    ItemTip::Draw(r_, tipWas_, item.name, desc, attr, iconId,
                  mx + 50, my + 50, screenW_, screenH_,
                  [this, &item](int) { return IconTexture(item.name); });
}

void ChildWindow::Update()
{
    if (!isOpen) return;
    if (anim_) anim_->Update();
    if (closeBtn_) closeBtn_->Update();
    for (int k = 0; k < 3; ++k) if (talentBtn_[k]) talentBtn_[k]->Update();
    if (renameBtn_) renameBtn_->Update();
    if (fightBtn_) fightBtn_->Update();
    if (useBtn_) useBtn_->Update();
    if (useAllBtn_) useAllBtn_->Update();
    if (nameBox_) nameBox_->Update(0.016f);
}

int ChildWindow::HitBag(int mx, int my) const
{
    int gx = mx - (windowX + 35);
    int gy = my - (windowY + 255);
    if (gx < 0 || gy < 0) return -1;
    int col = gx / 50, row = gy / 50;
    if (col < 0 || col > 5 || row < 0 || row > 3) return -1;
    int vi = row * 6 + col;
    return cellBag_[vi];
}

int ChildWindow::HitEquip(int mx, int my) const
{
    static const int kSlotPos[4][2] = { {0,0}, {63,0}, {0,58}, {0,115} };
    for (int part = 1; part <= 4; ++part)
    {
        SDL_Rect r = { windowX + 260 + kSlotPos[part-1][0], windowY + 42 + kSlotPos[part-1][1], 50, 50 };
        if (mx >= r.x && mx < r.x + r.w && my >= r.y && my < r.y + r.h) return part;
    }
    return 0;
}

bool ChildWindow::HandleEvent(const SDL_Event& e)
{
    bool consumed = UIWindow::HandleEvent(e);
    if (!IsOpen() || !IsActive()) return consumed;

    int mx = 0, my = 0;
    if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP)
    {
        mx = e.button.x; my = e.button.y;
    }
    else if (e.type == SDL_MOUSEMOTION)
    {
        mx = e.motion.x; my = e.motion.y;
        hoverBag_ = IsInWindow(mx, my) ? HitBag(mx, my) : -1;
        hoverX_ = mx; hoverY_ = my;
    }

    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT)
    {
        if (nameBox_)
            nameBox_->SetFocused(mx >= windowX + 109 && mx < windowX + 259 &&
                                 my >= windowY + 164 && my < windowY + 182);
    }
    if (nameBox_) consumed |= nameBox_->HandleEvent(e);

    if (closeBtn_) consumed |= closeBtn_->HandleEventAt(e, mx, my);
    for (int k = 0; k < 3; ++k) if (talentBtn_[k]) consumed |= talentBtn_[k]->HandleEventAt(e, mx, my);
    if (renameBtn_) consumed |= renameBtn_->HandleEventAt(e, mx, my);
    if (fightBtn_) consumed |= fightBtn_->HandleEventAt(e, mx, my);
    if (useBtn_) consumed |= useBtn_->HandleEventAt(e, mx, my);
    if (useAllBtn_) consumed |= useAllBtn_->HandleEventAt(e, mx, my);
    for (int i = 0; i < 4; ++i)
        if (tabBtn_[i]) consumed |= tabBtn_[i]->HandleEventAt(e, mx, my);

    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT)
    {
        int mx = e.button.x, my = e.button.y;
        // 孩子列表
        if (mx >= windowX + 174 && mx < windowX + 237 &&
            my >= windowY + 37 && my < windowY + 37 + 18 * (int)children_.size())
        {
            int idx = (my - (windowY + 37)) / 18 + 1;
            if (idx >= 1 && idx <= (int)children_.size()) SelectChild(idx);
            return true;
        }
        int bag = HitBag(mx, my);
        if (bag >= 0)
        {
            selectedBag_ = bag;
            return true;
        }
    }
    else if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_RIGHT)
    {
        int mx = e.button.x, my = e.button.y;
        int bag = HitBag(mx, my);
        if (bag >= 0)
        {
            UseBagItem(bag, false);
            return true;
        }
        int part = HitEquip(mx, my);
        if (part > 0)
        {
            UnequipPart(part);
            return true;
        }
    }
    return consumed;
}

bool ChildWindow::UseBagItem(int bagIndex, bool all)
{
    if (current_ < 1 || current_ > (int)children_.size()) return false;
    if (bagIndex < 0 || bagIndex >= (int)bag_.size()) return false;
    DbItem& it = bag_[bagIndex];
    Child& c = children_[current_ - 1];

    // 孩子装备：转到装备位
    if (ChildStore::IsChildEquip(it.name)) return EquipBagItem(bagIndex);

    bool advanced = false;
    if (ChildStore::IsTalentItem(it.name, &advanced))
    {
        pendingTalent_ = advanced ? ChildStore::RollAdvancedTalent() : ChildStore::RollRandomTalent();
        // lua 消耗道具 -> 选择窗口；这里消耗后点天资一/二/三覆盖
        if (it.count > 1) ItemStore::UpdateCount(it.nid, it.count - 1);
        else              ItemStore::Delete(it.nid);
        LoadBag();
        if (OnToast) OnToast("#Y请选择要覆盖的天资（点击天资一/二/三）");
        return true;
    }

    if (it.name == "仙童果" || it.name == "孝经")
    {
        std::string key = (it.name == "仙童果") ? "仙童果" : "孝经";
        if (role_)
        {
            int used = ActivityUsed(*role_, key);
            if (used > 10)
            {
                if (OnToast) OnToast("此物不易服用过多,请明日后继续服用");
                return false;
            }
            ActivityBump(*role_, key);
        }
        int n = 1 + std::rand() % 5;
        if (it.name == "仙童果") c.intimacy += n;
        else                     c.xiaoxin  += n;
        ChildStore::RefreshRating(c);
        Save();
        if (it.count > 1) ItemStore::UpdateCount(it.nid, it.count - 1);
        else              ItemStore::Delete(it.nid);
        LoadBag();
        if (OnToast) OnToast("#Y培养成功");
        return true;
    }

    ChildGrowthAttr a;
    if (!ChildStore::GrowthAttrs(it.name, &a))
    {
        if (OnToast) OnToast("#R该物品无法使用。");
        return false;
    }

    if (c.trainCount >= ChildStore::kTrainCap)
    {
        if (OnToast) OnToast("你的孩子培养次数已满");
        return false;
    }

    int times = (all ? it.count : 1);
    int used = 0;
    for (int i = 0; i < times; ++i)
    {
        c.qizhi  += a.qizhi;
        c.wuxing += a.wuxing;
        c.zhili  += a.zhili;
        c.naili  += a.naili;
        c.neili  += a.neili;
        c.trainCount += 1;
        used += 1;
        if (c.trainCount >= ChildStore::kTrainCap) break;
    }
    ChildStore::RefreshRating(c);
    Save();

    if (used >= it.count) ItemStore::Delete(it.nid);
    else                  ItemStore::UpdateCount(it.nid, it.count - used);
    LoadBag();

    if (OnToast)
    {
        char buf[96];
        snprintf(buf, sizeof(buf), "#Y培养成功,剩余可培养次数%lld",
                 (long long)(ChildStore::kTrainCap - c.trainCount));
        OnToast(buf);
    }
    return true;
}

bool ChildWindow::EquipBagItem(int bagIndex)
{
    if (current_ < 1 || current_ > (int)children_.size()) return false;
    DbItem& it = bag_[bagIndex];
    if (it.name.empty()) return false;

    std::string sex = ChildStore::EquipSexLimit(it.name);
    if (!sex.empty() && sex != "通用" && sex != children_[current_ - 1].sex)
    {
        if (OnToast) OnToast("这件装备不适合你的宝宝穿戴");
        return false;
    }
    int part = ChildStore::EquipPart(it.name);
    if (part < 1 || part > 4) return false;

    // 原装备退回背包：先找空位（lua 角色_卸下孩子装备）
    if (part < (int)equips_.size() && !equips_[part].name.empty())
    {
        int slot = ItemStore::FindFreeBagSlot(rid_);
        if (slot <= 0)
        {
            if (OnToast) OnToast("#R没有多余的空位。");
            return false;
        }
        std::string oldNid = equips_[part].nid;
        ChildEquipStore::MoveToBag(oldNid, slot);
        children_[current_ - 1].qizhi  -= EquipAttrOf(equips_[part].data, "气质");
        children_[current_ - 1].wuxing -= EquipAttrOf(equips_[part].data, "悟性");
        children_[current_ - 1].zhili  -= EquipAttrOf(equips_[part].data, "智力");
        children_[current_ - 1].naili  -= EquipAttrOf(equips_[part].data, "耐力");
        children_[current_ - 1].neili  -= EquipAttrOf(equips_[part].data, "内力");
    }

    // 摘下背包里的装备并穿到孩子身上
    ChildEquipStore::MoveToChildEquip(it.nid, current_, part);
    ApplyEquipAttrs(children_[current_ - 1], it.data, +1);
    ChildStore::RefreshRating(children_[current_ - 1]);
    Save();
    LoadBag();
    LoadEquips();
    if (OnToast) OnToast("#Y穿戴成功");
    return true;
}

bool ChildWindow::UnequipPart(int part)
{
    if (current_ < 1 || current_ > (int)children_.size()) return false;
    if (part < 1 || part >= (int)equips_.size() || equips_[part].name.empty()) return false;

    int slot = ItemStore::FindFreeBagSlot(rid_);
    if (slot <= 0)
    {
        if (OnToast) OnToast("#R没有多余的空位。");
        return false;
    }
    ChildEquipStore::MoveToBag(equips_[part].nid, slot);
    ApplyEquipAttrs(children_[current_ - 1], equips_[part].data, -1);
    ChildStore::RefreshRating(children_[current_ - 1]);
    Save();
    LoadBag();
    LoadEquips();
    if (OnToast) OnToast("");
    return true;
}
