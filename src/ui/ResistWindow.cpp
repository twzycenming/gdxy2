#include "ui/ResistWindow.h"

#include "ui/UiDraw.h"
#include "TextRender.h"
#include "utils.hpp"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>

namespace
{

// lua 抗性窗口的固定尺寸/列宽（人物\抗性.lua）
const int kPanelW      = 289;
const int kHeaderH     = 24;     // 每个"抗性长按钮"高 24
const int kRowH        = 15;     // 行高
const int kRowPad      = 5;      // 底部留白
const int kColX[4]     = { 0, 92, 147, 239 };
const int kColW[4]     = { 92, 58, 92, 47 };

bool ReadLooseRes(const char* rel, std::vector<uint8_t>& out)
{
    std::ifstream in(ResDataPathGbk(rel).c_str(), std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return !out.empty();
}

TextStyle RowStyle()
{
    TextStyle st;
    st.size  = 12;          // lua 列表 置文字(__res.F12)
    st.bold  = false;
    st.color = SDL_Color{ 255, 255, 255, 255 };
    st.shadow = true;
    return st;
}

TextStyle HeadStyle()
{
    TextStyle st;
    st.size  = 14;          // 标题条文字（取按钮精灵 的标题字）
    st.bold  = true;
    st.color = SDL_Color{ 255, 240, 200, 255 };
    st.align = TextAlign::Center;
    st.shadow = true;
    return st;
}

} // namespace

ResistWindow::ResistWindow()
    : role_(nullptr)
    , panelTex_(nullptr)
    , headerTex_(nullptr)
    , panelW_(kPanelW)
    , panelH_(0)
    , screenW_(0)
    , screenH_(0)
{
    groups_.resize(5);
}

ResistWindow::~ResistWindow()
{
    closeBtn_.reset();
    refreshBtn_.reset();
    panelWas_.Destroy();
    headerWas_.Destroy();
    closeWas_.Destroy();
    refreshWas_.Destroy();
}

bool ResistWindow::Init(SDL_Renderer* r, const RoleInfo* role, int screenW, int screenH)
{
    renderer = r;
    role_    = role;

    screenW_ = screenW;
    screenH_ = screenH;
    if ((screenW_ <= 0 || screenH_ <= 0) && renderer)
        SDL_GetRendererOutputSize(renderer, &screenW_, &screenH_);

    // 背景：gires4/经典红木/元件按钮/透明框_2.tcp（lua 按宽高九宫拉伸）
    std::vector<uint8_t> bytes;
    if (ReadLooseRes("gires4/经典红木/元件按钮/透明框_2.tcp", bytes))
        panelWas_.LoadFromMemory(renderer, bytes.data(), bytes.size());
    const WasFrame* pf = panelWas_.GetFrame(0);
    panelTex_ = pf ? pf->tex : nullptr;
    Log("[RESIST] 背景透明框_2 %dx%d 纹理=%d\n",
        panelWas_.GetWidth(), panelWas_.GetHeight(), panelTex_ ? 1 : 0);

    // 五个标题条：抗性-标题.tcp（3 帧：常态/按下/经过，这里取帧 1 当静态标题）
    if (ReadLooseRes("gires4/经典红木/元件按钮/抗性-标题.tcp", bytes))
        headerWas_.LoadFromMemory(renderer, bytes.data(), bytes.size());
    headerWas_.SetFrame(0);
    const WasFrame* hf = headerWas_.GetFrame(0);
    headerTex_ = hf ? hf->tex : nullptr;
    Log("[RESIST] 标题条 抗性-标题 %dx%d 帧数=%d 纹理=%d\n",
        headerWas_.GetWidth(), headerWas_.GetHeight(),
        headerWas_.GetTotalFrames(), headerTex_ ? 1 : 0);

    // 关闭按钮 ui/gban.tcp（lua 创建关闭按钮1），刷新按钮 ui/sx.tcp
    if (ReadLooseRes("ui/gban.tcp", bytes) && closeWas_.LoadFromMemory(renderer, bytes.data(), bytes.size()))
    {
        closeBtn_ = std::make_unique<WasButton>();
        closeBtn_->InitFromSprite(renderer, &closeWas_);
        closeBtn_->OnClick = [this]() { Close(); };
    }
    if (ReadLooseRes("ui/sx.tcp", bytes) && refreshWas_.LoadFromMemory(renderer, bytes.data(), bytes.size()))
    {
        refreshBtn_ = std::make_unique<WasButton>();
        refreshBtn_->InitFromSprite(renderer, &refreshWas_);
        refreshBtn_->OnClick = [this]() { Refresh(); };
    }
    Log("[RESIST] 关闭按钮 gban %dx%d 装载=%d 刷新按钮 sx %dx%d 装载=%d\n",
        closeWas_.GetWidth(), closeWas_.GetHeight(), closeBtn_ ? 1 : 0,
        refreshWas_.GetWidth(), refreshWas_.GetHeight(), refreshBtn_ ? 1 : 0);

    // 初始位置：lua 是"贴属性窗左侧"，本工程属性窗在 (0,0)，
    // 所以放到属性窗右边 (337+4, (屏高-455)/2)，屏幕放不下就退到左上角。
    windowX = (screenW_ >= 341 + kPanelW + 8) ? 341 : 8;
    windowY = std::max(4, (screenH_ - 455) / 2);

    Refresh();
    Open();
    return panelTex_ != nullptr;
}

void ResistWindow::Refresh()
{
    int race = 0;
    long long level = 0;
    if (role_ && role_->HasData())
    {
        race  = (int)role_->DataNum("种族");
        if (race <= 0) race = (int)role_->DBNum("种族");
        level = role_->DataNum("等级");
        // 走 RoleInfo 版本：天生抗性 + 数据 blob 的「装备抗性」表（lua 装备抗性计算）
        RoleComputeResist(*role_, vals_);
        RoleLogResist("抗性窗", race, level, vals_);
    }
    else
    {
        vals_.clear();
        Log("[RESIST] 没有角色数据，抗性窗口为空\n");
    }

    groups_ = RoleResistGroupRows(vals_);
    Layout();
}

void ResistWindow::Layout()
{
    panelW_ = kPanelW;

    int total = kHeaderH * 5 + kRowPad;
    for (int g = 0; g < 5; ++g)
        total += (int)(groups_[g].size() / 2) * kRowH;     // 每行两组 名称/数值
    panelH_ = total;

    // lua 把 关闭/刷新 放在窗口左侧外面（因为它的抗性窗贴在属性窗左边）。
    // 本工程抗性窗在属性窗右侧，放左侧会被属性窗盖住，所以改贴窗口右上角内侧。
    if (closeBtn_)
        closeBtn_->SetPosition(windowX + panelW_ - 26, windowY + 2);
    if (refreshBtn_)
        refreshBtn_->SetPosition(windowX + panelW_ - 58, windowY + 3);
}

bool ResistWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + panelW_ &&
           my >= windowY && my < windowY + panelH_;
}

bool ResistWindow::IsDragArea(int mx, int my) const
{
    // 标题条（第一组 0..24）当拖动条；右侧 60px 是 刷新/关闭 按钮，别抢
    if (!IsInWindow(mx, my) || my >= windowY + kHeaderH)
        return false;
    if (mx >= windowX + panelW_ - 60)
        return false;
    return true;
}

bool ResistWindow::HandleEvent(const SDL_Event& e)
{
    bool consumed = UIWindow::HandleEvent(e);
    if (!IsOpen()) return consumed;

    if (closeBtn_)    consumed |= closeBtn_->HandleEvent(e);
    if (refreshBtn_)  consumed |= refreshBtn_->HandleEvent(e);

    // 拖动后按钮要跟着走
    if (e.type == SDL_MOUSEMOTION || e.type == SDL_MOUSEBUTTONUP)
        Layout();

    return consumed;
}

int ResistWindow::GroupRowCount(int group) const
{
    if (group < 0 || group >= 5) return 0;
    return (int)(groups_[group].size() / 2);
}

std::string ResistWindow::ValueText(const std::string& name) const
{
    std::vector<std::vector<ResistRow>> gs = RoleResistGroupRows(vals_);
    for (auto& g : gs)
        for (auto& r : g)
            if (r.name == name)
                return r.value;
    return std::string();
}

void ResistWindow::DrawHeaders()
{
    int y = windowY;
    for (int g = 0; g < 5; ++g)
    {
        if (headerTex_)
            UiDraw::NineSlice(renderer, headerTex_, headerWas_.GetWidth(), headerWas_.GetHeight(),
                              windowX, y, kPanelW, kHeaderH, 8);
        else
        {
            UiDraw::Fill(renderer, windowX, y, kPanelW, kHeaderH, 60, 40, 30, 220);
            UiDraw::Frame(renderer, windowX, y, kPanelW, kHeaderH, 200, 170, 120);
        }

        const char* title = "";
        switch (g)
        {
        case 0: title = "法术抗性"; break;
        case 1: title = "物理属性"; break;
        case 2: title = "五行属性"; break;
        case 3: title = "法术增强"; break;
        default: title = "其他";     break;
        }
        SDL_Rect box{ windowX, y, kPanelW, kHeaderH };
        TextRender::Get().DrawIn(title, box, HeadStyle());

        y += kHeaderH + (int)(groups_[g].size() / 2) * kRowH;   // 下一组的标题条
    }
}

void ResistWindow::DrawRows()
{
    TextStyle st = RowStyle();

    int y = windowY + kHeaderH;      // 第一组列表顶（lua 列表 y = 24）
    for (int g = 0; g < 5; ++g)
    {
        const int listX = (g == 0) ? 5 : 7;    // lua: 第一组 x=5，其余 置坐标(7,…)
        int rowY = y;
        int rows = (int)(groups_[g].size() / 2);

        for (int r = 0; r < rows; ++r)
        {
            const ResistRow& a = groups_[g][r * 2];
            const ResistRow& b = groups_[g][r * 2 + 1];

            if (!a.name.empty())
            {
                SDL_Rect n1{ windowX + listX + kColX[0], rowY, kColW[0], 14 };
                SDL_Rect v1{ windowX + listX + kColX[1], rowY, kColW[1], 14 };
                TextRender::Get().DrawIn(a.name, n1, st);
                TextRender::Get().DrawIn(a.value, v1, st);
            }
            if (!b.name.empty())
            {
                SDL_Rect n2{ windowX + listX + kColX[2], rowY, kColW[2], 14 };
                SDL_Rect v2{ windowX + listX + kColX[3], rowY, kColW[3], 14 };
                TextRender::Get().DrawIn(b.name, n2, st);
                TextRender::Get().DrawIn(b.value, v2, st);
            }
            rowY += kRowH;
        }

        y += kHeaderH + rows * kRowH;
    }
}

void ResistWindow::Render()
{
    if (!isOpen || !renderer) return;

    // ① 背景九宫拉伸（lua 透明框_2 按宽高拉伸）。该图中心是透明的，
    //    先垫一层深色底，行文字才不会跟地图糊在一起。
    UiDraw::Fill(renderer, windowX, windowY, panelW_, panelH_, 30, 22, 18, 225);
    if (panelTex_)
        UiDraw::NineSlice(renderer, panelTex_, panelWas_.GetWidth(), panelWas_.GetHeight(),
                          windowX, windowY, panelW_, panelH_, 12);
    UiDraw::Frame(renderer, windowX, windowY, panelW_, panelH_, 200, 170, 120);

    // ② 组标题条 + 行
    DrawHeaders();
    DrawRows();

    // ③ 按钮
    if (refreshBtn_) refreshBtn_->Render();
    if (closeBtn_)   closeBtn_->Render();
}
void ResistWindow::OnMove()
{
    // 拖动窗口：关闭/刷新按钮跟着走（Layout 只用 windowX/Y 摆控件，不重新居中）
    Layout();
}
