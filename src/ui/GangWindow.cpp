#include "ui/GangWindow.h"

#include "core/DatabaseInit.hpp"
#include "core/ItemStore.hpp"
#include "res/Image.h"
#include "ui/ChatBox.h"
#include "ui/TextRender.h"
#include "ui/UiDraw.h"
#include "ui/NoticeWindow.h"
#include "utils.hpp"

#include <algorithm>
#include <cmath>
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

SDL_Color TextColor(int r, int g, int b)
{
    return SDL_Color{ (Uint8)r, (Uint8)g, (Uint8)b, 255 };
}

std::string RaceText(int race)
{
    switch (race)
    {
    case 1: return "人";
    case 2: return "魔";
    case 3: return "仙";
    case 4: return "鬼";
    default: return "";
    }
}

std::string SexText(int sex)
{
    if (sex == 1) return "男";
    if (sex == 2) return "女";
    return "";
}

SDL_Color MemberColor(const GangStore::Member& m)
{
    if (!m.online) return TextColor(150, 150, 150);
    switch (m.rebirth)
    {
    case 1: return TextColor(207, 124, 41);
    case 2: return TextColor(39, 193, 207);
    case 3: return TextColor(208, 39, 39);
    default: return TextColor(10, 237, 0);
    }
}

const int kCreateW = 534, kCreateH = 124;
const int kApplyW = 334, kApplyH = 443;
const int kRespondW = 360, kRespondH = 452;
const int kInfoW = 523, kInfoH = 426;
const int kManageW = 441, kManageH = 451;
const int kPromoteW = 120, kPromoteH = 327;

}   // namespace

GangWindow::GangWindow() = default;

GangWindow::~GangWindow()
{
    if (avatar_)
    {
        avatar_->Release();
        avatar_ = nullptr;
    }
    closeBtn_.reset();
    buttons_.clear();
    panelWas_.Destroy();
    avatarFrameWas_.Destroy();
}

bool GangWindow::Init(SDL_Renderer* r, int screenW, int screenH)
{
    r_ = r;
    screenW_ = screenW;
    screenH_ = screenH;

    closeBtn_.reset(new MultiSelectButton());
    if (!closeBtn_->Init(r, MultiSelectButton::Style::Button,
                         "gires4/经典红木/窗口底图/关闭按钮.tcp", "", "", 23, 23))
        closeBtn_.reset();
    else
        closeBtn_->OnClick = [this]() { Close(); };

    std::vector<uint8_t> buf;
    if (ReadLooseRes("gires4/经典红木/元件按钮/头像框花.tcp", buf))
    {
        avatarFrameWas_.LoadFromMemory(r, buf.data(), buf.size());
        avatarFrameWas_.SetAnchor(Was::Anchor::TopLeft);
        avatarFrameWas_.SetFrame(0);
    }

    TTF_Font* f = TextRender::Get().Font(14, false);
    nameBox_.reset(new TextBox(f, SDL_Color{ 255, 255, 255, 255 }, 215, 15));
    nameBox_->SetMaxLength(20);
    nameBox_->SetFocused(false);
    purposeBox_.reset(new TextBox(f, SDL_Color{ 255, 255, 255, 255 }, 410, 15));
    purposeBox_->SetMaxLength(80);
    purposeBox_->SetFocused(false);
    return true;
}

bool GangWindow::LoadPanel(const char* rel)
{
    std::vector<uint8_t> buf;
    if (!ReadLooseRes(rel, buf)) return false;
    panelWas_.Destroy();
    if (!panelWas_.LoadFromMemory(r_, buf.data(), buf.size())) return false;
    panelWas_.SetAnchor(Was::Anchor::TopLeft);
    panelWas_.SetFrame(0);
    return true;
}

void GangWindow::Center()
{
    windowX = (screenW_ - panelW_) / 2;
    windowY = (screenH_ - panelH_) / 2;
}

void GangWindow::ReloadRole()
{
    if (!role_ || roleId_ <= 0) return;
    LoadRole(roleId_, *role_);
    selfNid_ = role_->DBStr("nid");
    if (selfNid_.empty()) selfNid_ = std::to_string(roleId_);
    selfName_ = role_->DBStr("名称");
}

void GangWindow::ShowToast(const std::string& msg)
{
    // lua 口径：窗口层:提示窗口(str) → 屏幕中央公共提示弹窗（+ sound/addon/sysmsg.wav）
    toast_.clear();
    toastUntil_ = 0;
    if (msg.empty()) return;
    NoticeWindow::Get().Add(msg);
}

void GangWindow::Notify(const std::string& msg)
{
    if (msg.empty()) return;
    ShowToast(msg);
    if (OnNotify)
        OnNotify(msg);
    else
        ChatBox::Get().Add("#Y【帮派】#W" + msg);
}

void GangWindow::Close()
{
    UIWindow::Close();
    focusField_ = 0;
    if (nameBox_) nameBox_->SetFocused(false);
    if (purposeBox_) purposeBox_->SetFocused(false);
}

bool GangWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + panelW_ &&
           my >= windowY && my < windowY + panelH_;
}

bool GangWindow::IsDragArea(int mx, int my) const
{
    // 全窗空白可拖（lua 窗口口径）；列表行/按钮/输入框会认领按下
    return IsInWindow(mx, my);
}

void GangWindow::OnMove()
{
    Layout();
}

void GangWindow::ClearButtons()
{
    buttons_.clear();
}

void GangWindow::AddButton(Action action, const std::string& label, int x, int y, int w, int h,
                           const std::string& arg)
{
    Button b;
    b.action = action;
    b.arg = arg;
    b.rx = x;
    b.ry = y;
    b.rw = w;
    b.rh = h;
    b.btn.reset(new MultiSelectButton());
    if (!b.btn->Init(r_, MultiSelectButton::Style::Button,
                     "gires4/经典红木/元件按钮/按钮.tcp", label, "", w, h))
        return;
    b.btn->OnClick = [this, action, arg]() { OnAction(action, arg); };
    b.btn->SetBounds(windowX + x, windowY + y, w, h);
    buttons_.push_back(std::move(b));
}

void GangWindow::BuildButtons()
{
    ClearButtons();
    switch (mode_)
    {
    case Mode::Create:
        AddButton(Action::Create, "创  建", 330, 32, 86, 24);
        AddButton(Action::Cancel, "取  消", 430, 32, 86, 24);
        break;
    case Mode::Apply:
        AddButton(Action::Join, "加入", 143, 400, 50, 24);
        break;
    case Mode::Respond:
        AddButton(Action::Respond, "响应", 149, 404, 50, 24);
        break;
    case Mode::Info:
        AddButton(Action::None, "帮战战报", 63, 330, 86, 24);
        AddButton(Action::Manage, "帮派管理", 63, 370, 86, 24);
        break;
    case Mode::Manage:
        AddButton(Action::Promote, "任命", 240, 335, 50, 24);
        AddButton(Action::Kick, "逐出", 295, 335, 50, 24);
        AddButton(Action::Friend, "好友", 350, 335, 50, 24);
        AddButton(Action::Approve, "接收", 240, 365, 50, 24);
        AddButton(Action::Reject, "拒收", 295, 365, 50, 24);
        AddButton(Action::Clear, "清空", 350, 365, 50, 24);
        AddButton(Action::Leave, "脱离帮派", 282, 400, 86, 24);
        break;
    case Mode::Promote:
    {
        static const char* kTitles[] = {
            "副帮主", "左护法", "右护法", "长老", "堂主", "香主", "精英", "帮众"
        };
        for (int i = 0; i < 8; ++i)
            AddButton(Action::Title, kTitles[i], 22, 28 + i * 38, 75, 24, kTitles[i]);
        break;
    }
    default:
        break;
    }
}

void GangWindow::Layout()
{
    if (closeBtn_)
    {
        closeBtn_->SetBounds(windowX + panelW_ - 26, windowY + 2, 23, 23);
        // lua 帮派创建窗口把「创建关闭按钮」注释掉了，只有取消按钮
        closeBtn_->SetVisible(mode_ != Mode::Create);
    }

    for (auto& b : buttons_)
    {
        b.btn->SetBounds(windowX + b.rx, windowY + b.ry, b.rw, b.rh);
        if (b.action == Action::Approve || b.action == Action::Reject)
            b.btn->SetEnabled(selectedApp_ >= 0);
        else if (b.action == Action::Clear)
            b.btn->SetEnabled(!info_.applications.empty());
        else if (b.action == Action::Promote || b.action == Action::Kick)
            b.btn->SetEnabled(memberSelected_ && selectedMember_ >= 0);
        else
            b.btn->SetEnabled(true);
    }
}

void GangWindow::UpdateAvatar(int model)
{
    if (model == avatarModel_ && avatar_) return;
    if (avatar_)
    {
        avatar_->Release();
        avatar_ = nullptr;
    }
    avatarModel_ = model;
    if (model <= 0 || !r_) return;
    char rel[128];
    std::snprintf(rel, sizeof(rel), "photo/facelarge/%d.tga", model);
    avatar_ = Image::CreateFromFile(ResDataPathGbk(rel).c_str());
}

bool GangWindow::OpenCreate(RoleInfo* role, long long roleId)
{
    if (!r_ || !role) return false;
    role_ = role;
    roleId_ = roleId;
    ReloadRole();
    mode_ = Mode::Create;
    panelW_ = kCreateW;
    panelH_ = kCreateH;
    if (!LoadPanel("gires2/0x078463CB.tcp"))
    {
        Notify("帮派创建窗口素材缺失");
        mode_ = Mode::None;
        return false;
    }
    if (nameBox_) { nameBox_->Clear(); nameBox_->SetFocused(true); }
    if (purposeBox_) { purposeBox_->Clear(); purposeBox_->SetFocused(false); }
    focusField_ = 1;
    Center();
    BuildButtons();
    Layout();
    toast_.clear();
    toastUntil_ = 0;
    Open();
    return true;
}

bool GangWindow::OpenApply(RoleInfo* role, long long roleId)
{
    if (!r_ || !role) return false;
    role_ = role;
    roleId_ = roleId;
    ReloadRole();
    mode_ = Mode::Apply;
    panelW_ = kApplyW;
    panelH_ = kApplyH;
    if (!LoadPanel("gires2/0xF221A4EF.tcp"))
    {
        Notify("加入帮派窗口素材缺失");
        mode_ = Mode::None;
        return false;
    }
    briefs_.clear();
    GangStore::ListForApply(briefs_);
    selectedBrief_ = -1;
    briefScroll_ = 0;
    Center();
    BuildButtons();
    Layout();
    toast_.clear();
    Open();
    return true;
}

bool GangWindow::OpenRespond(RoleInfo* role, long long roleId)
{
    if (!r_ || !role) return false;
    role_ = role;
    roleId_ = roleId;
    ReloadRole();
    mode_ = Mode::Respond;
    panelW_ = kRespondW;
    panelH_ = kRespondH;
    if (!LoadPanel("gires3/0xD5116E60.tcp"))
    {
        Notify("帮派响应窗口素材缺失");
        mode_ = Mode::None;
        return false;
    }
    briefs_.clear();
    GangStore::ListForRespond(briefs_);
    selectedBrief_ = -1;
    briefScroll_ = 0;
    Center();
    BuildButtons();
    Layout();
    toast_.clear();
    Open();
    return true;
}

bool GangWindow::OpenInfo(RoleInfo* role, long long roleId)
{
    if (!r_ || !role) return false;
    role_ = role;
    roleId_ = roleId;
    ReloadRole();
    std::string err;
    if (!GangStore::LoadInfo(roleId, info_, &err))
    {
        Notify(err.empty() ? "你还没有加入任何帮派" : err);
        return false;
    }
    mode_ = Mode::Info;
    panelW_ = kInfoW;
    panelH_ = kInfoH;
    if (!LoadPanel("gires2/0xEA1D3980.tcp"))
    {
        Notify("帮派现状窗口素材缺失");
        mode_ = Mode::None;
        return false;
    }
    selectedMember_ = info_.memberList.empty() ? -1 : 0;
    memberScroll_ = 0;
    Center();
    BuildButtons();
    Layout();
    toast_.clear();
    Open();
    return true;
}

bool GangWindow::OpenManage(RoleInfo* role, long long roleId)
{
    if (!r_ || !role) return false;
    role_ = role;
    roleId_ = roleId;
    ReloadRole();
    std::string err;
    if (!GangStore::LoadInfo(roleId, info_, &err))
    {
        Notify(err.empty() ? "你还没有加入任何帮派" : err);
        return false;
    }
    mode_ = Mode::Manage;
    panelW_ = kManageW;
    panelH_ = kManageH;
    if (!LoadPanel("gires2/0x8B0B5D8C.tcp"))
    {
        Notify("帮派管理窗口素材缺失");
        mode_ = Mode::None;
        return false;
    }
    selectedMember_ = info_.memberList.empty() ? -1 : 0;
    memberSelected_ = false;
    selectedApp_ = -1;
    memberScroll_ = 0;
    appScroll_ = 0;
    UpdateAvatar(selectedMember_ >= 0 ? info_.memberList[selectedMember_].model : 0);
    Center();
    BuildButtons();
    Layout();
    toast_.clear();
    Open();
    return true;
}

bool GangWindow::OpenPromote(RoleInfo* role, long long roleId, const std::string& gangName,
                             const std::string& memberNid)
{
    if (!r_ || !role || gangName.empty() || memberNid.empty()) return false;
    role_ = role;
    roleId_ = roleId;
    ReloadRole();
    promoteGang_ = gangName;
    promoteNid_ = memberNid;
    mode_ = Mode::Promote;
    panelW_ = kPromoteW;
    panelH_ = kPromoteH;
    if (!LoadPanel("gires2/0x78AF50C5.tcp"))
    {
        Notify("帮派任命窗口素材缺失");
        mode_ = Mode::None;
        return false;
    }
    Center();
    BuildButtons();
    Layout();
    toast_.clear();
    Open();
    return true;
}

void GangWindow::Refresh()
{
    if (!role_) return;
    ReloadRole();
    if (mode_ == Mode::Info)
    {
        GangStore::LoadInfo(roleId_, info_, nullptr);
    }
    else if (mode_ == Mode::Manage)
    {
        const int keep = selectedMember_;
        const bool keepSel = memberSelected_;
        GangStore::LoadInfo(roleId_, info_, nullptr);
        selectedMember_ = (keep >= 0 && keep < (int)info_.memberList.size()) ? keep : 0;
        if (info_.memberList.empty()) selectedMember_ = -1;
        memberSelected_ = keepSel && selectedMember_ >= 0;
    }
    Layout();
    UpdateAvatar(selectedMember_ >= 0 ? info_.memberList[selectedMember_].model : 0);
}

int GangWindow::BriefAt(int mx, int my) const
{
    int bx = 0, by = 0, bw = 0, bh = 0;
    if (mode_ == Mode::Apply) { bx = 35; by = 55; bw = 247; bh = 142; }
    else if (mode_ == Mode::Respond) { bx = 57; by = 51; bw = 244; bh = 186; }
    else return -1;

    const int sx = windowX + bx, sy = windowY + by;
    if (mx < sx || mx >= sx + bw || my < sy || my >= sy + bh) return -1;
    const int row = (my - sy) / 20 + briefScroll_;
    if (row < 0 || row >= (int)briefs_.size()) return -1;
    return row;
}

int GangWindow::MemberAt(int mx, int my) const
{
    if (mode_ != Mode::Manage) return -1;
    const int sx = windowX + 32, sy = windowY + 60, w = 152, h = 203;
    if (mx < sx || mx >= sx + w || my < sy || my >= sy + h) return -1;
    const int row = (my - sy) / 25 + memberScroll_;
    if (row < 0 || row >= (int)info_.memberList.size()) return -1;
    return row;
}

int GangWindow::AppAt(int mx, int my) const
{
    if (mode_ != Mode::Manage) return -1;
    const int sx = windowX + 32, sy = windowY + 311, w = 154, h = 114;
    if (mx < sx || mx >= sx + w || my < sy || my >= sy + h) return -1;
    const int row = (my - sy) / 25 + appScroll_;
    if (row < 0 || row >= (int)info_.applications.size()) return -1;
    return row;
}

void GangWindow::OnAction(Action a, const std::string& arg)
{
    if (!role_) return;
    std::string err;

    switch (a)
    {
    case Action::Close:
    case Action::Cancel:
        Close();
        return;
    case Action::Create:
    {
        const std::string name = nameBox_ ? nameBox_->GetText() : "";
        const std::string purposeRaw = purposeBox_ ? purposeBox_->GetText() : "";
        if (name.empty())
        {
            Notify("请输入帮派名称");
            return;
        }

        // lua scripts/npc/长安/帮派总管.lua：创建帮派需要圣旨，并扣 1 个
        bool hasEdict = false;
        std::vector<DbItem> bag;
        ItemStore::LoadBag(roleId_, bag);
        const DbItem* edict = nullptr;
        for (const auto& it : bag)
        {
            if (it.name == "圣旨" && it.count > 0)
            {
                hasEdict = true;
                edict = &it;
                break;
            }
        }
        if (!hasEdict || !edict)
        {
            Notify("创建帮派需要圣旨,很显然你没有。");
            Close();
            return;
        }
        if (edict->count > 1)
            ItemStore::UpdateCount(edict->nid, edict->count - 1);
        else
            ItemStore::Delete(edict->nid);

        if (!GangStore::Create(*role_, name, purposeRaw, &err))
        {
            Notify(err.empty() ? "创建帮派失败" : err);
            Close();
            return;
        }
        Notify("你开始申请创立帮派，等待他人响应。");
        Close();
        return;
    }
    case Action::Join:
        if (selectedBrief_ < 0 || selectedBrief_ >= (int)briefs_.size())
        {
            Notify("请先选择一个帮派");
            return;
        }
        if (!GangStore::Apply(*role_, briefs_[selectedBrief_].name, &err))
        {
            Notify(err.empty() ? "申请加入失败" : err);
            return;
        }
        Notify("你已经申请加入,请耐心等待管理审核");
        return;
    case Action::Respond:
        if (selectedBrief_ < 0 || selectedBrief_ >= (int)briefs_.size())
        {
            Notify("请先选择一个帮派");
            return;
        }
        if (!GangStore::Respond(*role_, briefs_[selectedBrief_].name, &err))
        {
            Notify(err.empty() ? "响应失败" : err);
            return;
        }
        Notify("响应成功");
        Close();
        return;
    case Action::Manage:
        OpenManage(role_, roleId_);
        return;
    case Action::Promote:
        if (!memberSelected_ || selectedMember_ < 0 ||
            selectedMember_ >= (int)info_.memberList.size())
        {
            Notify("请先选择一位成员");
            return;
        }
        OpenPromote(role_, roleId_, info_.name, info_.memberList[selectedMember_].nid);
        return;
    case Action::Kick:
        if (!memberSelected_ || selectedMember_ < 0 ||
            selectedMember_ >= (int)info_.memberList.size())
        {
            Notify("请先选择一位成员");
            return;
        }
        if (!GangStore::Kick(*role_, info_.name, info_.memberList[selectedMember_].nid, &err))
        {
            Notify(err.empty() ? "踢出失败" : err);
            return;
        }
        Notify("已踢出玩家!");
        OpenManage(role_, roleId_);
        return;
    case Action::Friend:
        Notify("好友功能暂未接入帮派管理。");
        return;
    case Action::Approve:
        if (selectedApp_ < 0 || selectedApp_ >= (int)info_.applications.size())
        {
            Notify("请先选择一条入帮申请");
            return;
        }
        if (!GangStore::Approve(*role_, info_.name, info_.applications[selectedApp_].nid, &err))
        {
            Notify(err.empty() ? "批准入帮失败" : err);
            OpenManage(role_, roleId_);
            return;
        }
        Notify("已批准玩家的入帮申请!");
        OpenManage(role_, roleId_);
        return;
    case Action::Reject:
        if (selectedApp_ < 0 || selectedApp_ >= (int)info_.applications.size())
        {
            Notify("请先选择一条入帮申请");
            return;
        }
        if (!GangStore::Reject(*role_, info_.name, info_.applications[selectedApp_].nid, &err))
        {
            Notify(err.empty() ? "拒绝入帮失败" : err);
            return;
        }
        Notify("已拒绝入帮申请");
        OpenManage(role_, roleId_);
        return;
    case Action::Clear:
        if (!GangStore::ClearApplications(*role_, info_.name, &err))
        {
            Notify(err.empty() ? "清空申请失败" : err);
            return;
        }
        Notify("已清空入帮申请");
        OpenManage(role_, roleId_);
        return;
    case Action::Leave:
        if (!GangStore::Leave(*role_, &err))
        {
            Notify(err.empty() ? "脱离帮派失败" : err);
            return;
        }
        Notify("你已成功脱离帮派");
        Close();
        return;
    case Action::Title:
        if (!GangStore::Promote(*role_, promoteGang_, promoteNid_, arg, &err))
        {
            Notify(err.empty() ? "任命失败" : err);
            return;
        }
        Notify("成功任命官职");
        return;
    default:
        return;
    }
}

bool GangWindow::HandleEvent(const SDL_Event& e)
{
    bool consumed = UIWindow::HandleEvent(e);
    if (!IsOpen()) return consumed;

    int mx = -1, my = -1;
    if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP)
    {
        if (e.button.button == SDL_BUTTON_LEFT)
        {
            mx = e.button.x;
            my = e.button.y;
        }
    }
    else if (e.type == SDL_MOUSEMOTION)
    {
        mx = e.motion.x;
        my = e.motion.y;
    }
    else if (e.type == SDL_MOUSEWHEEL)
    {
        mx = e.wheel.mouseX;
        my = e.wheel.mouseY;
    }

    // 文本输入（帮派创建）
    if (mode_ == Mode::Create)
    {
        if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT)
        {
            const SDL_Rect nameRect{ windowX + 91, windowY + 33, 215, 20 };
            const SDL_Rect purposeRect{ windowX + 91, windowY + 72, 410, 20 };
            if (mx >= nameRect.x && mx < nameRect.x + nameRect.w &&
                my >= nameRect.y && my < nameRect.y + nameRect.h)
            {
                focusField_ = 1;
                if (nameBox_) nameBox_->SetFocused(true);
                if (purposeBox_) purposeBox_->SetFocused(false);
                consumed = true;
            }
            else if (mx >= purposeRect.x && mx < purposeRect.x + purposeRect.w &&
                     my >= purposeRect.y && my < purposeRect.y + purposeRect.h)
            {
                focusField_ = 2;
                if (nameBox_) nameBox_->SetFocused(false);
                if (purposeBox_) purposeBox_->SetFocused(true);
                consumed = true;
            }
            else if (IsInWindow(mx, my))
            {
                focusField_ = 0;
                if (nameBox_) nameBox_->SetFocused(false);
                if (purposeBox_) purposeBox_->SetFocused(false);
            }
        }
        else if (e.type == SDL_KEYDOWN || e.type == SDL_TEXTINPUT)
        {
            if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE)
            {
                Close();
                return true;
            }
            if (focusField_ == 1 && nameBox_) consumed |= nameBox_->HandleEvent(e);
            else if (focusField_ == 2 && purposeBox_) consumed |= purposeBox_->HandleEvent(e);
            else if (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_RETURN)
            {
                OnAction(Action::Create, "");
                return true;
            }
        }
    }

    if (closeBtn_) consumed |= closeBtn_->HandleEventAt(e, mx, my);

    for (auto& b : buttons_)
    {
        if (b.btn && b.btn->Visible())
            consumed |= b.btn->HandleEventAt(e, mx, my);
    }

    if (e.type == SDL_MOUSEWHEEL && IsInWindow(mx, my))
    {
        const int step = (e.wheel.y > 0) ? -1 : (e.wheel.y < 0 ? 1 : 0);
        if (step != 0)
        {
            if (mode_ == Mode::Apply || mode_ == Mode::Respond)
            {
                const int visible = (mode_ == Mode::Apply) ? 7 : 9;
                const int maxScroll = std::max(0, (int)briefs_.size() - visible);
                briefScroll_ = std::clamp(briefScroll_ + step, 0, maxScroll);
                consumed = true;
            }
            else if (mode_ == Mode::Manage)
            {
                if (mx >= windowX + 32 && mx < windowX + 184)
                {
                    if (my >= windowY + 60 && my < windowY + 263)
                    {
                        const int visible = 8;
                        const int maxScroll = std::max(0, (int)info_.memberList.size() - visible);
                        memberScroll_ = std::clamp(memberScroll_ + step, 0, maxScroll);
                        consumed = true;
                    }
                    else if (my >= windowY + 311 && my < windowY + 425)
                    {
                        const int visible = 4;
                        const int maxScroll = std::max(0, (int)info_.applications.size() - visible);
                        appScroll_ = std::clamp(appScroll_ + step, 0, maxScroll);
                        consumed = true;
                    }
                }
            }
        }
    }

    if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT && !consumed)
    {
        const int bi = BriefAt(mx, my);
        if (bi >= 0)
        {
            selectedBrief_ = bi;
            return true;
        }
        const int mi = MemberAt(mx, my);
        if (mi >= 0)
        {
            selectedMember_ = mi;
            memberSelected_ = true;
            UpdateAvatar(info_.memberList[mi].model);
            Layout();
            return true;
        }
        const int ai = AppAt(mx, my);
        if (ai >= 0)
        {
            selectedApp_ = ai;
            Layout();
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

void GangWindow::DrawWrapped(const std::string& text, const SDL_Rect& box, int size, SDL_Color color)
{
    if (text.empty()) return;
    TextStyle st;
    st.size = size;
    st.bold = false;
    st.color = color;
    st.align = TextAlign::Left;
    st.shadow = true;

    int y = box.y;
    std::string line;
    size_t i = 0;
    while (i < text.size() && y + size <= box.y + box.h)
    {
        if (text[i] == '\n')
        {
            TextRender::Get().Draw(line, box.x, y, st);
            line.clear();
            y += size + 2;
            ++i;
            continue;
        }
        size_t n = 1;
        unsigned char c = (unsigned char)text[i];
        if (c >= 0xF0) n = 4;
        else if (c >= 0xE0) n = 3;
        else if (c >= 0xC0) n = 2;
        if (i + n > text.size()) n = 1;
        std::string ch = text.substr(i, n);
        if (!line.empty() && TextRender::Get().Width(line + ch, size, false) > box.w)
        {
            TextRender::Get().Draw(line, box.x, y, st);
            line = ch;
            y += size + 2;
        }
        else
        {
            line += ch;
        }
        i += n;
    }
    if (!line.empty() && y + size <= box.y + box.h)
        TextRender::Get().Draw(line, box.x, y, st);
}

void GangWindow::DrawListScrollHint(const SDL_Rect& box, int total, int visible, int scroll)
{
    if (total <= visible) return;
    const int trackH = box.h - 8;
    UiDraw::Fill(r_, box.x + box.w - 5, box.y + 4, 3, trackH, 35, 28, 20, 220);
    const int thumbH = std::max(16, trackH * visible / total);
    const int maxScroll = std::max(1, total - visible);
    const int thumbY = box.y + 4 + (trackH - thumbH) * scroll / maxScroll;
    UiDraw::Fill(r_, box.x + box.w - 5, thumbY, 3, thumbH, 190, 165, 110, 255);
}

void GangWindow::DrawTitleBarText()
{
    // 素材本身带标题图，lua 不再额外写文字；这里保持空白，只保留拖动条
}

void GangWindow::Render()
{
    if (!IsOpen() || !r_) return;

    const WasFrame* f = panelWas_.GetFrame(0);
    if (f && f->tex)
    {
        const SDL_Rect dst{ windowX, windowY, f->width, f->height };
        UiDraw::Blit(r_, f->tex, nullptr, &dst);
    }
    else
    {
        UiDraw::Fill(r_, windowX, windowY, panelW_, panelH_, 24, 20, 18, 245);
        UiDraw::Frame(r_, windowX, windowY, panelW_, panelH_, 190, 165, 110, 255);
    }
    DrawTitleBarText();

    switch (mode_)
    {
    case Mode::Create:  RenderCreate(); break;
    case Mode::Apply:   RenderApply(); break;
    case Mode::Respond: RenderRespond(); break;
    case Mode::Info:    RenderInfo(); break;
    case Mode::Manage:  RenderManage(); break;
    case Mode::Promote: RenderPromote(); break;
    default: break;
    }

    for (auto& b : buttons_)
        if (b.btn) b.btn->Render();
    if (closeBtn_) closeBtn_->Render();
}

void GangWindow::RenderCreate()
{
    if (nameBox_) nameBox_->Draw(r_, windowX + 91, windowY + 35);
    if (purposeBox_) purposeBox_->Draw(r_, windowX + 91, windowY + 74);
}

void GangWindow::RenderApply()
{
    const SDL_Rect list{ windowX + 35, windowY + 55, 247, 142 };
    const SDL_Rect purpose{ windowX + 35, windowY + 253, 247, 140 };

    TextStyle st;
    st.size = 14;
    st.color = SDL_Color{ 240, 230, 190, 255 };
    st.shadow = true;

    const int rowH = 20;
    const int visible = 7;
    for (int i = 0; i < visible; ++i)
    {
        const int idx = briefScroll_ + i;
        if (idx >= (int)briefs_.size()) break;
        const int y = list.y + i * rowH;
        if (idx == selectedBrief_)
            UiDraw::Fill(r_, list.x, y, list.w, rowH, 80, 66, 32, 190);

        const GangStore::Brief& b = briefs_[idx];
        TextRender::Get().DrawIn(b.name, SDL_Rect{ list.x + 30, y + 2, 100, 16 }, st);
        TextRender::Get().DrawIn(std::to_string(b.members), SDL_Rect{ list.x + 123, y + 2, 35, 16 }, st);
        TextRender::Get().DrawIn(b.leader, SDL_Rect{ list.x + 195, y + 2, 74, 16 }, st);
    }
    if (briefs_.empty())
    {
        TextStyle empty = st;
        empty.color = SDL_Color{ 180, 170, 150, 255 };
        TextRender::Get().DrawIn("暂无可加入的帮派", SDL_Rect{ list.x, list.y + 50, list.w, 16 },
                                 empty);
    }
    DrawListScrollHint(list, (int)briefs_.size(), visible, briefScroll_);

    if (selectedBrief_ >= 0 && selectedBrief_ < (int)briefs_.size())
        DrawWrapped(briefs_[selectedBrief_].purpose, purpose, 14, SDL_Color{ 240, 230, 190, 255 });
}

void GangWindow::RenderRespond()
{
    const SDL_Rect list{ windowX + 57, windowY + 51, 244, 186 };
    const SDL_Rect purpose{ windowX + 57, windowY + 271, 244, 126 };

    TextStyle st;
    st.size = 14;
    st.color = SDL_Color{ 240, 230, 190, 255 };
    st.shadow = true;

    const int rowH = 20;
    const int visible = 9;
    for (int i = 0; i < visible; ++i)
    {
        const int idx = briefScroll_ + i;
        if (idx >= (int)briefs_.size()) break;
        const int y = list.y + i * rowH;
        if (idx == selectedBrief_)
            UiDraw::Fill(r_, list.x, y, list.w, rowH, 80, 66, 32, 190);

        const GangStore::Brief& b = briefs_[idx];
        TextRender::Get().DrawIn(b.name, SDL_Rect{ list.x + 1, y + 2, 95, 16 }, st);
        TextRender::Get().DrawIn(b.founder, SDL_Rect{ list.x + 77, y + 2, 100, 16 }, st);
        TextRender::Get().DrawIn(std::to_string(b.response), SDL_Rect{ list.x + 176, y + 2, 58, 16 }, st);
    }
    if (briefs_.empty())
    {
        TextStyle empty = st;
        empty.color = SDL_Color{ 180, 170, 150, 255 };
        TextRender::Get().DrawIn("暂无等待响应的帮派", SDL_Rect{ list.x, list.y + 70, list.w, 16 }, empty);
    }
    DrawListScrollHint(list, (int)briefs_.size(), visible, briefScroll_);

    if (selectedBrief_ >= 0 && selectedBrief_ < (int)briefs_.size())
        DrawWrapped(briefs_[selectedBrief_].purpose, purpose, 14, SDL_Color{ 240, 230, 190, 255 });
}

void GangWindow::RenderInfo()
{
    TextStyle st;
    st.size = 14;
    st.color = SDL_Color{ 240, 230, 190, 255 };
    st.shadow = true;

    const std::string values[10] = {
        info_.name,
        info_.founder,
        std::to_string(info_.members) + "/" + std::to_string(info_.maxMembers),
        std::to_string(info_.battleScore),
        std::to_string(info_.funds),
        std::to_string(info_.construction),
        std::to_string(info_.level),
        std::to_string(info_.fame),
        info_.leader,
        std::to_string(info_.prestige),
    };
    for (int i = 0; i < 10; ++i)
    {
        TextRender::Get().DrawIn(values[i], SDL_Rect{ windowX + 109, windowY + 43 + i * 28, 96, 15 }, st);
    }

    DrawWrapped(info_.purpose, SDL_Rect{ windowX + 229, windowY + 60, 251, 148 }, 14,
                SDL_Color{ 240, 230, 190, 255 });

    const SDL_Rect list{ windowX + 227, windowY + 247, 251, 158 };
    const int visible = 8;
    for (int i = 0; i < visible; ++i)
    {
        const int idx = memberScroll_ + i;
        if (idx >= (int)info_.memberList.size()) break;
        const GangStore::Member& m = info_.memberList[idx];
        TextStyle row = st;
        row.color = MemberColor(m);
        TextRender::Get().DrawIn(m.name, SDL_Rect{ list.x + 2, list.y + i * 20, 245, 16 }, row);
    }
    DrawListScrollHint(list, (int)info_.memberList.size(), visible, memberScroll_);
}

void GangWindow::RenderManage()
{
    TextStyle st;
    st.size = 16;
    st.color = SDL_Color{ 240, 230, 190, 255 };
    st.shadow = true;

    // 成员列表 32,60 152x203；行高 25
    const SDL_Rect mlist{ windowX + 32, windowY + 60, 152, 203 };
    const int mVisible = 8;
    for (int i = 0; i < mVisible; ++i)
    {
        const int idx = memberScroll_ + i;
        if (idx >= (int)info_.memberList.size()) break;
        const int y = mlist.y + i * 25;
        if (memberSelected_ && idx == selectedMember_)
            UiDraw::Fill(r_, mlist.x, y, mlist.w, 25, 80, 66, 32, 190);
        const GangStore::Member& m = info_.memberList[idx];
        TextStyle row = st;
        row.color = MemberColor(m);
        TextRender::Get().DrawIn(m.name, SDL_Rect{ mlist.x + 2, y + 4, 95, 16 }, row);
        TextRender::Get().DrawIn(m.title, SDL_Rect{ mlist.x + 100, y + 4, 58, 16 }, row);
    }
    DrawListScrollHint(mlist, (int)info_.memberList.size(), mVisible, memberScroll_);

    // 申请列表 32,311 154x114；行高 25
    const SDL_Rect alist{ windowX + 32, windowY + 311, 154, 114 };
    const int aVisible = 4;
    for (int i = 0; i < aVisible; ++i)
    {
        const int idx = appScroll_ + i;
        if (idx >= (int)info_.applications.size()) break;
        const int y = alist.y + i * 25;
        if (idx == selectedApp_)
            UiDraw::Fill(r_, alist.x, y, alist.w, 25, 80, 66, 32, 190);
        const GangStore::Application& a = info_.applications[idx];
        TextRender::Get().DrawIn(a.name, SDL_Rect{ alist.x, y + 4, 85, 16 }, st);
        TextRender::Get().DrawIn(std::to_string(a.rebirth) + "转" + std::to_string(a.level) + "级",
                                 SDL_Rect{ alist.x + 85, y + 4, 58, 16 }, st);
        TextRender::Get().DrawIn(SexText(a.sex) + RaceText(a.race),
                                 SDL_Rect{ alist.x + 150, y + 4, 58, 16 }, st);
    }
    DrawListScrollHint(alist, (int)info_.applications.size(), aVisible, appScroll_);

    // 个人信息 312,147 起，每行 24
    if (selectedMember_ >= 0 && selectedMember_ < (int)info_.memberList.size())
    {
        const GangStore::Member& m = info_.memberList[selectedMember_];
        const std::string vals[7] = {
            std::to_string(m.rebirth) + "转" + std::to_string(m.level) + "级",
            std::to_string(m.id),
            RaceText(m.race),
            SexText(m.sex),
            std::to_string(m.achievement),
            std::to_string(m.contribution),
            m.status,
        };
        for (int i = 0; i < 7; ++i)
        {
            TextRender::Get().DrawIn(vals[i], SDL_Rect{ windowX + 312, windowY + 147 + i * 24, 95, 15 },
                                     st);
        }
    }

    // 头像 288,42 + 头像框 285,38
    if (avatar_)
    {
        SDL_Texture* tex = avatar_->AcquireTexture(r_);
        if (tex)
        {
            SDL_Rect dst{ windowX + 288, windowY + 42, avatar_->GetWidth(), avatar_->GetHeight() };
            UiDraw::Blit(r_, tex, nullptr, &dst);
        }
    }
    const WasFrame* af = avatarFrameWas_.GetFrame(0);
    if (af && af->tex)
    {
        SDL_Rect dst{ windowX + 285, windowY + 38, af->width, af->height };
        UiDraw::Blit(r_, af->tex, nullptr, &dst);
    }
}

void GangWindow::RenderPromote()
{
    // lua 只放 8 个红木中按钮，标题在底图里
}
