#include "ui/TeamWindow.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>

#include "res/WdfManager.hpp"
#include "ui/UiDraw.h"
#include "TextRender.h"
#include "utils.hpp"

namespace
{

// lua 界面_队伍.lua 的坐标（相对窗口左上角）
const int kListX = 25;
const int kListY = 92;
const int kListW = 283;
const int kListH = 142;
const int kRowH = 20;
const int kRowsVisible = kListH / kRowH;   // 7

// 四列：名称(10,3,105) 等级(105,3,65) 种族(177,3,50) 性别(230,3,50)，x 是相对列表体
const int kColName = 10;
const int kColLevel = 105;
const int kColRace = 177;
const int kColSex = 230;

const int kBtnKickX = 50,     kBtnKickY = 250;
const int kBtnLeaveX = 200,   kBtnLeaveY = 250;
const int kBtnTransferX = 50, kBtnTransferY = 300;
const int kBtnRequestX = 200, kBtnRequestY = 300;
const int kBtnW = 86, kBtnH = 24;

bool ReadRes(const char* rel, std::vector<uint8_t>& out)
{
    out.clear();
    std::ifstream in(ResDataPathGbk(rel).c_str(), std::ios::binary);
    if (in)
        out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    if (!out.empty()) return true;
    out.clear();
    if (WdfManager::Instance().GetResourceByName(rel, out) && !out.empty()) return true;
    std::string base(rel);
    const size_t p = base.find_last_of('/');
    if (p != std::string::npos) base = base.substr(p + 1);
    out.clear();
    return WdfManager::Instance().GetResourceByName(base, out) && !out.empty();
}

} // namespace

TeamWindow::TeamWindow() = default;
TeamWindow::~TeamWindow() = default;

bool TeamWindow::Init(SDL_Renderer* r, int screenW, int screenH)
{
    renderer = r;
    screenW_ = screenW;
    screenH_ = screenH;

    if (!closeLoaded_)
    {
        std::vector<uint8_t> bytes;
        if (ReadRes("gires2/0xF5B8E062.tcp", bytes) &&
            panel_.LoadFromMemory(r, bytes.data(), bytes.size()))
        {
            const WasFrame* f = panel_.GetFrame(0);
            if (f && f->width > 0 && f->height > 0) { panelW_ = f->width; panelH_ = f->height; }
            Log("[TEAMUI] 背景 0xF5B8E062 帧=%d 尺寸=%dx%d（lua 窗口宽高）\n",
                panel_.GetTotalFrames(), f ? f->width : -1, f ? f->height : -1);
        }
        else
        {
            Log("[TEAMUI] 背景 gires2/0xF5B8E062.tcp 读取失败，用边框兜底 %dx%d\n", panelW_, panelH_);
        }

        if (ReadRes("ui/gban.tcp", bytes) && closeWas_.LoadFromMemory(r, bytes.data(), bytes.size()))
        {
            closeBtn_.InitFromSprite(r, &closeWas_);
            closeBtn_.OnClick = [this]() { Close(); };
            closeLoaded_ = true;
        }

        if (ReadRes("gires4/经典红木/元件按钮/按钮.tcp", bytes) &&
            redWas_.LoadFromMemory(r, bytes.data(), bytes.size()))
        {
            kickBtn_.InitFromSprite(r, &redWas_);
            leaveBtn_.InitFromSprite(r, &redWas_);
            transferBtn_.InitFromSprite(r, &redWas_);
            requestBtn_.InitFromSprite(r, &redWas_);
            // lua 界面_队伍.lua:47-52 踢出：必须是队长，且选中的不是自己
            kickBtn_.OnClick = [this]()
            {
                if (!members_.empty() && members_.size() == 1)
                {
                    if (OnToast) OnToast("#Y单机版队伍里只有你自己，没有可踢出的成员");
                    return;
                }
                if (selected_ < 0) { if (OnToast) OnToast("#Y请先选中要踢出的队员"); return; }
                if (OnToast) OnToast("#Y单机版暂不支持踢出队员");
                Log("[TEAMUI] 踢出队伍：单机版无其他队员（选中行=%d）\n", selected_ + 1);
            };
            // lua 界面_队伍.lua:54-61 离开队伍 → rpc 成功后 队伍:置可见(false)
            leaveBtn_.OnClick = [this]() { RequestLeave(); };
            // lua 界面_队伍.lua:63-71 移交队长
            transferBtn_.OnClick = [this]()
            {
                if (members_.empty() || members_.size() == 1)
                {
                    if (OnToast) OnToast("#Y单机版队伍里只有你自己，队长已经是你的");
                    return;
                }
                if (OnToast) OnToast("#Y单机版暂不支持移交队长");
            };
            // lua 界面_队伍.lua:73-79 请求列表（申请加入队伍窗）
            requestBtn_.OnClick = [this]()
            {
                if (OnToast) OnToast("#Y申请加入队伍窗口尚未实现");
                Log("[TEAMUI] 请求列表按钮：申请加入队伍窗未实现\n");
            };
            redLoaded_ = true;
        }
        else
        {
            Log("[TEAMUI] 按钮素材 gires4/经典红木/元件按钮/按钮.tcp 读取失败\n");
        }
    }

    CenterOn(screenW, screenH);
    Layout();
    return true;
}

void TeamWindow::CenterOn(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    // lua 初始化/打开队伍：置坐标((引擎.宽度 - self.宽度)//2, (引擎.高度 - self.高度)//2)
    windowX = (screenW - panelW_) / 2;
    windowY = (screenH - panelH_) / 2;
    if (windowX < 0) windowX = 0;
    if (windowY < 0) windowY = 0;
    Layout();
}

void TeamWindow::Toggle(int screenW, int screenH)
{
    if (IsOpen()) { Close(); return; }
    if (!closeLoaded_ && !Init(renderer, screenW, screenH)) return;
    CenterOn(screenW, screenH);
    Open();
    Activate();
    Log("[TEAMUI] 打开队伍窗口（成员 %d 个）\n", (int)members_.size());
}

void TeamWindow::SetMembers(const std::vector<Member>& members)
{
    members_ = members;
    selected_ = -1;
    scroll_ = 0;
    if (!members_.empty()) selected_ = 0;
    Log("[TEAMUI] 队伍成员 %d 个\n", (int)members_.size());
}

void TeamWindow::Layout()
{
    closeBtn_.SetBounds(windowX + panelW_ - 26, windowY + 1, 23, 23);
    kickBtn_.SetBounds(windowX + kBtnKickX, windowY + kBtnKickY, kBtnW, kBtnH);
    leaveBtn_.SetBounds(windowX + kBtnLeaveX, windowY + kBtnLeaveY, kBtnW, kBtnH);
    transferBtn_.SetBounds(windowX + kBtnTransferX, windowY + kBtnTransferY, kBtnW, kBtnH);
    requestBtn_.SetBounds(windowX + kBtnRequestX, windowY + kBtnRequestY, kBtnW, kBtnH);
}

void TeamWindow::Update()
{
    if (!IsOpen()) return;
    if (closeLoaded_) closeBtn_.Update();
    if (redLoaded_)
    {
        kickBtn_.Update();
        leaveBtn_.Update();
        transferBtn_.Update();
        requestBtn_.Update();
    }
}

void TeamWindow::Render()
{
    if (!IsOpen() || !renderer) return;

    if (panel_.GetWidth() > 0)
        panel_.Render(renderer, windowX, windowY);
    else
    {
        UiDraw::Fill(renderer, windowX, windowY, panelW_, panelH_, 35, 25, 18, 245);
        UiDraw::Frame(renderer, windowX, windowY, panelW_, panelH_, 200, 170, 120);
    }

    // ---- 队伍列表：lua 行高 20，四列 ----
    const int lx = windowX + kListX;
    const int ly = windowY + kListY;
    TextStyle st;
    st.size = 16;
    st.bold = false;
    st.align = TextAlign::Left;
    st.color = SDL_Color{ 200, 200, 190, 255 };

    for (int i = 0; i < kRowsVisible; ++i)
    {
        const int idx = scroll_ + i;
        if (idx < 0 || idx >= (int)members_.size()) break;
        const int y = ly + i * kRowH;
        if (idx == selected_)
        {
            UiDraw::Fill(renderer, lx, y, kListW - 8, kRowH, 45, 85, 140, 170);
            UiDraw::Frame(renderer, lx, y, kListW - 8, kRowH, 120, 180, 240);
        }
        const Member& m = members_[idx];
        st.color = m.isLeader ? SDL_Color{ 255, 220, 120, 255 } : SDL_Color{ 200, 200, 190, 255 };
        TextRender::Get().Draw(m.name, lx + kColName, y + 2, st);
        st.color = SDL_Color{ 200, 200, 190, 255 };
        TextRender::Get().Draw(m.levelText, lx + kColLevel, y + 2, st);
        TextRender::Get().Draw(m.race, lx + kColRace, y + 2, st);
        TextRender::Get().Draw(m.sex, lx + kColSex, y + 2, st);
    }

    // 滚动条（列表 7 行，lua 列表固定有滑块轨道）
    {
        const int total = (int)members_.size();
        const int barX = lx + kListW - 7;
        UiDraw::Fill(renderer, barX, ly, 5, kListH, 40, 30, 22, 180);
        if (total > kRowsVisible)
        {
            int thumbH = kListH * kRowsVisible / total;
            if (thumbH < 18) thumbH = 18;
            const int maxScroll = total - kRowsVisible;
            int thumbY = ly;
            if (maxScroll > 0) thumbY = ly + (kListH - thumbH) * scroll_ / maxScroll;
            UiDraw::Fill(renderer, barX, thumbY, 5, thumbH, 200, 170, 120, 230);
            UiDraw::Frame(renderer, barX, thumbY, 5, thumbH, 240, 220, 170);
        }
    }

    if (closeLoaded_) closeBtn_.Render();

    const char* kLabels[4] = { "踢出队伍", "离开队伍", "移交队长", "请求列表" };
    WasButton* kButtons[4] = { &kickBtn_, &leaveBtn_, &transferBtn_, &requestBtn_ };
    TextStyle bs;
    bs.size = 15;
    bs.bold = true;
    bs.align = TextAlign::Center;
    bs.color = SDL_Color{ 187, 165, 75, 255 };
    for (int i = 0; i < 4; ++i)
    {
        if (redLoaded_) kButtons[i]->Render();
        TextRender::Get().DrawIn(kLabels[i], kButtons[i]->GetRect(), bs);
    }
}

bool TeamWindow::HandleEvent(const SDL_Event& e)
{
    bool consumed = UIWindow::HandleEvent(e);
    if (!IsOpen() || !IsActive()) return consumed;

    int mx = 0, my = 0;
    if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP)
    { mx = e.button.x; my = e.button.y; }
    else if (e.type == SDL_MOUSEMOTION)
    { mx = e.motion.x; my = e.motion.y; }

    consumed |= closeLoaded_ && closeBtn_.HandleEventAt(e, mx, my);
    consumed |= redLoaded_ && kickBtn_.HandleEventAt(e, mx, my);
    consumed |= redLoaded_ && leaveBtn_.HandleEventAt(e, mx, my);
    consumed |= redLoaded_ && transferBtn_.HandleEventAt(e, mx, my);
    consumed |= redLoaded_ && requestBtn_.HandleEventAt(e, mx, my);

    if (e.type == SDL_MOUSEWHEEL && IsInWindow(mx, my))
    {
        scroll_ -= e.wheel.y;
        if (scroll_ < 0) scroll_ = 0;
        if (scroll_ > MaxScroll()) scroll_ = MaxScroll();
        return true;
    }

    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT)
    {
        const int row = RowAt(mx, my);
        if (row >= 0) { SelectAt(row); return true; }
    }

    return consumed;
}

void TeamWindow::RequestLeave()
{
    // lua 离开队伍按钮：__rpc:角色_离开队伍() 成功后 置可见(false)
    //   单机版：本地清队伍状态（是否组队 / 是否队长）+ 摘掉头顶队长特效，由 OnLeaveTeam 做
    Log("[TEAMUI] 点击离开队伍\n");
    if (OnLeaveTeam) OnLeaveTeam();
    Close();
}

int TeamWindow::RowAt(int mx, int my) const
{
    const int lx = mx - (windowX + kListX);
    const int ly = my - (windowY + kListY);
    if (lx < 0 || lx >= kListW || ly < 0 || ly >= kListH) return -1;
    const int row = ly / kRowH;
    const int idx = scroll_ + row;
    return (idx >= 0 && idx < (int)members_.size()) ? idx : -1;
}

int TeamWindow::MaxScroll() const
{
    return std::max(0, (int)members_.size() - kRowsVisible);
}

bool TeamWindow::SelectAt(int index)
{
    if (index < 0 || index >= (int)members_.size()) return false;
    selected_ = index;
    if (selected_ < scroll_) scroll_ = selected_;
    if (selected_ >= scroll_ + kRowsVisible) scroll_ = selected_ - kRowsVisible + 1;
    if (scroll_ < 0) scroll_ = 0;
    if (scroll_ > MaxScroll()) scroll_ = MaxScroll();
    return true;
}

bool TeamWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + panelW_ &&
           my >= windowY && my < windowY + panelH_;
}

bool TeamWindow::IsDragArea(int mx, int my) const
{
    if (!IsInWindow(mx, my)) return false;
    if (closeBtn_.IsHovered() || kickBtn_.IsHovered() || leaveBtn_.IsHovered() ||
        transferBtn_.IsHovered() || requestBtn_.IsHovered()) return false;
    if (RowAt(mx, my) >= 0) return false;
    return true;
}

void TeamWindow::OnMove()
{
    Layout();
}
