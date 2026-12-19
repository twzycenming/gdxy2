// SkillWindow.cpp
//   lua 界面\窗口\人物\技能.lua 的 C++ 版；只做展示，不改技能数值。
#include "ui/SkillWindow.h"
#include "InputScale.h"

#include "ui/UiDraw.h"
#include "TextRender.h"
#include "utils.hpp"
#include "core/SkillStore.hpp"
#include "war/SkillData.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>

namespace
{

const int kListX = 26;
const int kListY = 63;
const int kListW = 155;
const int kListH = 306;
const int kRowTop = 3;                // 添加列(3,3,100,20) 的文字 y 偏移
const int kRowH = 20;
const int kRowsVisible = 15;          // 306/20 = 15，和 lua 列表可视行数一致

const int kDescX = 236;
const int kDescY = 63;
const int kDescW = 154;
const int kDescH = 306;

bool ReadLooseRes(const char* rel, std::vector<uint8_t>& out)
{
    std::ifstream in(ResDataPathGbk(rel).c_str(), std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return !out.empty();
}

int ClampInt(int v, int lo, int hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

std::string ToLL(long long v)
{
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%lld", v);
    return buf;
}

} // namespace

bool SkillWindow::Init(SDL_Renderer* r, int screenW, int screenH)
{
    renderer_ = r;
    screenW_ = screenW;
    screenH_ = screenH;

    if (!inited_)
    {
        std::vector<uint8_t> bytes;
        if (ReadLooseRes("gires2/0x44CD19AE.tcp", bytes) &&
            panel_.LoadFromMemory(r, bytes.data(), bytes.size()))
        {
            const WasFrame* f = panel_.GetFrame(0);
            Log("[SKILLWIN] 背景 0x44CD19AE 帧=%d 尺寸=%dx%d（lua 窗口 %dx%d）\n",
                panel_.GetTotalFrames(), f ? f->width : -1, f ? f->height : -1,
                kPanelW, kPanelH);
        }
        else
        {
            Log("[SKILLWIN] 背景 gires2/0x44CD19AE.tcp 读取失败，使用边框兜底\n");
        }

        if (ReadLooseRes("ui/gban.tcp", bytes) &&
            closeWas_.LoadFromMemory(r, bytes.data(), bytes.size()))
        {
            closeBtn_.InitFromSprite(r, &closeWas_);
            closeBtn_.OnClick = [this]() { Close(); };
            closeLoaded_ = true;
        }

        desc_.SetRenderer(r);
        desc_.SetFont(16, false);
        desc_.SetWidth(kDescW - 4);
        desc_.SetLineSpacing(0);
        desc_.SetDefaultColor(0xFFFFFF);
        inited_ = true;
    }

    Layout();
    return true;
}

void SkillWindow::SetRole(long long roleId)
{
    if (roleId_ == roleId) return;
    roleId_ = roleId;
    if (isOpen) Refresh();
}

void SkillWindow::Toggle(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    if (!isOpen)
    {
        Refresh();
        CenterOn(screenW, screenH);
        Open();
        Log("[SKILLWIN] 打开 技能=%d 行（角色 rid=%lld）\n", (int)rows_.size(), roleId_);
    }
    else
    {
        Close();
        Log("[SKILLWIN] 关闭\n");
    }
}

void SkillWindow::CenterOn(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    windowX = (screenW - kPanelW) / 2;
    windowY = (screenH - kPanelH) / 2;
    Layout();
}

void SkillWindow::Layout()
{
    if (closeLoaded_)
        closeBtn_.SetPosition(windowX + kPanelW - 26, windowY + 2);
}

void SkillWindow::Refresh()
{
    const std::string keepNid =
        (selected_ >= 0 && selected_ < (int)rows_.size()) ? rows_[selected_].nid : std::string();

    rows_.clear();
    listScroll_ = 0;
    descScroll_ = 0;
    selected_ = -1;

    std::vector<SkillStore::Skill> learned;
    if (!SkillStore::LoadAll(roleId_, learned))
    {
        desc_.SetText("");
        return;
    }

    for (const auto& s : learned)
    {
        const SkillCatalog::Rec* cat = SkillCatalog::Find(s.name);
        // lua 重新打开技能：只保留 技能库[v.名称] 有「门派」的条目
        if (!cat || !cat->school || !*cat->school) continue;
        Row row;
        row.nid = s.nid;
        row.name = s.name;
        row.prof = s.prof;
        row.cat = cat;
        rows_.push_back(row);
    }

    std::stable_sort(rows_.begin(), rows_.end(),
        [](const Row& a, const Row& b) {
            int ka = SkillCatalog::SortKey(a.cat);
            int kb = SkillCatalog::SortKey(b.cat);
            if (ka != kb) return ka < kb;
            return a.name < b.name;
        });

    // lua `_选中` 是窗口层全局；重开时按 nid 找回同一行
    if (!keepNid.empty())
    {
        for (int i = 0; i < (int)rows_.size(); ++i)
            if (rows_[i].nid == keepNid) { selected_ = i; break; }
    }

    UpdateDesc();
}

void SkillWindow::UpdateDesc()
{
    if (selected_ < 0 || selected_ >= (int)rows_.size())
    {
        desc_.SetText("");
        return;
    }

    const Row& r = rows_[selected_];
    const SkillDef* sd = FindSkillByName(r.name.c_str());
    long long mp = sd ? (long long)SkillMpCost(sd, (double)r.prof) : 0;

    // lua 技能说明:刷新：
    //   【门派】%s#r【师傅】%s#r【法术系】%s#r【熟练度】%s#r【消耗MP】%s#r#G%s
    std::string txt;
    txt += u8"【门派】" + std::string(r.cat->school ? r.cat->school : "");
    txt += u8"\n【师傅】" + std::string(r.cat->master ? r.cat->master : "");
    txt += u8"\n【法术系】" + std::string(r.cat->family ? r.cat->family : "");
    txt += u8"\n【熟练度】" + ToLL(r.prof);
    txt += u8"\n【消耗MP】" + ToLL(mp);
    txt += "\n#G" + SkillCatalog::Describe(r.cat, r.prof);
    desc_.SetText(txt);

    descScroll_ = ClampInt(descScroll_, 0, DescScrollMax());
}

int SkillWindow::ListScrollMax() const
{
    return std::max(0, (int)rows_.size() - kRowsVisible);
}

int SkillWindow::DescScrollMax() const
{
    return std::max(0, desc_.TotalHeight() - kDescH + 6);
}

int SkillWindow::RowAt(int mx, int my) const
{
    if (mx < windowX + kListX || mx >= windowX + kListX + kListW) return -1;
    if (my < windowY + kListY || my >= windowY + kListY + kListH) return -1;
    int rel = my - (windowY + kListY);
    if (rel < 0) return -1;
    int idx = listScroll_ + rel / kRowH;
    if (idx < 0 || idx >= (int)rows_.size()) return -1;
    return idx;
}

void SkillWindow::DrawBar(int x, int y, int h, int visible, int total, int offset)
{
    if (total <= visible || h <= 0) return;
    UiDraw::Fill(renderer_, x, y, 3, h, 40, 35, 28, 170);

    int thumbH = std::max(16, h * visible / total);
    int span = h - thumbH;
    int maxOff = std::max(1, total - visible);
    int thumbY = y + span * offset / maxOff;
    UiDraw::Fill(renderer_, x, thumbY, 3, thumbH, 188, 158, 92, 220);
}

void SkillWindow::DrawList()
{
    if (rows_.empty()) return;

    SDL_Rect clip { windowX + kListX, windowY + kListY, kListW, kListH };
    SDL_RenderSetClipRect(renderer_, &clip);

    TextStyle style;
    style.size = 16;
    style.bold = false;
    style.color = { 255, 255, 255, 255 };
    style.align = TextAlign::Left;
    style.shadow = true;

    for (int i = 0; i < kRowsVisible; ++i)
    {
        int idx = listScroll_ + i;
        if (idx < 0 || idx >= (int)rows_.size()) break;

        int ry = windowY + kListY + i * kRowH;
        if (idx == selected_)
        {
            UiDraw::Fill(renderer_, windowX + kListX + 1, ry,
                         kListW - 5, kRowH, 40, 68, 92, 170);
            UiDraw::Frame(renderer_, windowX + kListX + 1, ry,
                          kListW - 5, kRowH, 188, 158, 92, 230);
        }

        SDL_Rect nameBox { windowX + kListX + 3, ry + kRowTop, 100, kRowH };
        SDL_Rect profBox { windowX + kListX + 90, ry + kRowTop, 58, kRowH };
        TextRender::Get().DrawIn(rows_[idx].name, nameBox, style);
        style.align = TextAlign::Right;
        TextRender::Get().DrawIn(ToLL(rows_[idx].prof), profBox, style);
        style.align = TextAlign::Left;
    }

    SDL_RenderSetClipRect(renderer_, nullptr);
    DrawBar(windowX + kListX + kListW - 5, windowY + kListY + 2,
            kListH - 4, kRowsVisible, (int)rows_.size(), listScroll_);
}

void SkillWindow::DrawDesc()
{
    SDL_Rect clip { windowX + kDescX, windowY + kDescY, kDescW, kDescH };
    SDL_RenderSetClipRect(renderer_, &clip);
    desc_.Draw(renderer_, windowX + kDescX, windowY + kDescY - descScroll_);
    SDL_RenderSetClipRect(renderer_, nullptr);

    DrawBar(windowX + kDescX + kDescW - 5, windowY + kDescY + 2,
            kDescH - 4, kDescH, desc_.TotalHeight(), descScroll_);
}

void SkillWindow::Render()
{
    if (!isOpen) return;

    const WasFrame* f = panel_.GetFrame(0);
    if (f && f->tex)
    {
        SDL_Rect dst { windowX, windowY, f->width, f->height };
        UiDraw::Blit(renderer_, f->tex, nullptr, &dst);
    }
    else
    {
        UiDraw::Fill(renderer_, windowX, windowY, kPanelW, kPanelH, 22, 18, 14, 235);
        UiDraw::Frame(renderer_, windowX, windowY, kPanelW, kPanelH, 120, 104, 72, 255);
    }

    DrawList();
    DrawDesc();

    if (closeLoaded_) closeBtn_.Render();
}

void SkillWindow::Update()
{
    desc_.Update(0.016f);
}

bool SkillWindow::HandleEvent(const SDL_Event& e)
{
    if (!isOpen) return false;

    bool consumed = UIWindow::HandleEvent(e);
    if (!isOpen) return consumed;

    if (closeLoaded_) consumed |= closeBtn_.HandleEvent(e);

    if (e.type == SDL_MOUSEWHEEL)
    {
        int mx = 0, my = 0;
        inputs::Mouse(&mx, &my);
        if (mx >= windowX + kListX && mx < windowX + kListX + kListW &&
            my >= windowY + kListY && my < windowY + kListY + kListH)
        {
            listScroll_ = ClampInt(listScroll_ - e.wheel.y, 0, ListScrollMax());
            return true;
        }
        if (mx >= windowX + kDescX && mx < windowX + kDescX + kDescW &&
            my >= windowY + kDescY && my < windowY + kDescY + kDescH)
        {
            descScroll_ = ClampInt(descScroll_ - e.wheel.y * 24, 0, DescScrollMax());
            return true;
        }
    }

    if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT)
    {
        int idx = RowAt(e.button.x, e.button.y);
        if (idx >= 0)
        {
            selected_ = idx;
            UpdateDesc();
            return true;
        }
    }

    return consumed;
}

bool SkillWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kPanelW &&
           my >= windowY && my < windowY + kPanelH;
}

bool SkillWindow::IsDragArea(int mx, int my) const
{
    // 全窗空白可拖（lua 窗口口径）；法术行/按钮会认领按下
    return IsInWindow(mx, my);
}

void SkillWindow::OnMove()
{
    Layout();
}
