#include "ui/NeidanPanel.h"

#include "ui/UiDraw.h"
#include "ui/TextRender.h"
#include "core/NeidanSkill.hpp"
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

bool LoadWasFile(Was& w, SDL_Renderer* r, const char* rel, const char* tag)
{
    std::vector<uint8_t> bytes;
    if (!ReadLooseRes(rel, bytes)) { Log("[NEIDAN] 素材缺失 %s\n", rel); return false; }
    if (!w.LoadFromMemory(r, bytes.data(), bytes.size())) { Log("[NEIDAN] 素材坏 %s\n", rel); return false; }
    (void)tag;
    return true;
}

void DrawStretch(SDL_Renderer* r, Was& w, int x, int y, int dw, int dh)
{
    const WasFrame* f = w.GetFrame(0);
    if (!r || !f || !f->tex || dw <= 0 || dh <= 0) return;
    SDL_Rect dst{ x, y, dw, dh };
    SDL_RenderCopy(r, f->tex, nullptr, &dst);
}

void DrawRegion(SDL_Renderer* r, Was& w, int x, int y, int sw, int sh)
{
    const WasFrame* f = w.GetFrame(0);
    if (!r || !f || !f->tex) return;
    SDL_Rect src{ 0, 0, std::min(sw, f->width), std::min(sh, f->height) };
    SDL_Rect dst{ x, y, src.w, src.h };
    SDL_RenderCopy(r, f->tex, &src, &dst);
}

SDL_Color kLabelColor = { 187, 165, 75, 255 };

// 逐字折行（介绍文本 187 宽）
std::vector<std::string> WrapText(const std::string& utf8, int width, int size, bool bold)
{
    std::vector<std::string> lines;
    std::string cur;
    size_t i = 0;
    while (i < utf8.size())
    {
        const unsigned char c = (unsigned char)utf8[i];
        const size_t n = (c >= 0xF0) ? 4 : (c >= 0xE0) ? 3 : (c >= 0xC0) ? 2 : 1;
        const std::string ch = utf8.substr(i, n);
        if (ch == "\n")
        {
            lines.push_back(cur);
            cur.clear();
            i += n;
            continue;
        }
        const std::string t = cur + ch;
        if (!cur.empty() && TextRender::Get().Width(t, size, bold) > width)
        {
            lines.push_back(cur);
            cur = ch;
        }
        else
        {
            cur = t;
        }
        i += n;
    }
    if (!cur.empty()) lines.push_back(cur);
    return lines;
}

} // namespace

NeidanPanel::NeidanPanel() = default;

NeidanPanel::~NeidanPanel()
{
    closeBtn_.reset(); convertBtn_.reset(); spitBtn_.reset();
    base_.Destroy(); flower_.Destroy(); sep_.Destroy();
    listBox_.Destroy(); bar_.Destroy(); icon_.Destroy();
}

bool NeidanPanel::Init(SDL_Renderer* r, int screenW, int screenH)
{
    r_ = r;
    screenW_ = screenW;
    screenH_ = screenH;

    if (inited_) { CenterOn(screenW, screenH); return true; }

    // lua 取经典红木窗口(256,357,'内丹栏')：普通界面花 + 普通界面底（九宫）
    LoadWasFile(base_,    r, "gires4/经典红木/窗口底图/普通界面底.tcp", "底");
    LoadWasFile(flower_,  r, "gires4/经典红木/窗口底图/普通界面花.tcp", "花");
    LoadWasFile(sep_,     r, "gires4/经典红木/元件按钮/界面分割横2.tcp", "分割");
    LoadWasFile(listBox_, r, "gires4/经典红木/元件按钮/列表框底图.tcp", "列表框");
    LoadWasFile(bar_,     r, "gires4/经典红木/元件按钮/水平进度条-1.tcp", "进度条");
    LoadWasFile(icon_,    r, "gires4/经典红木/元件按钮/内丹按钮.tcp", "内丹按钮");

    closeBtn_.reset(new MultiSelectButton());
    closeBtn_->Init(r, MultiSelectButton::Style::Button,
                    "gires4/经典红木/窗口底图/关闭按钮.tcp", "", "", 23, 23);
    closeBtn_->OnClick = [this]() { Close(); };

    convertBtn_.reset(new MultiSelectButton());
    convertBtn_->Init(r, MultiSelectButton::Style::Button,
                      "gires4/经典红木/元件按钮/按钮.tcp", "转换经验", "", 85, 24);
    convertBtn_->OnClick = [this]()
    {
        if (const SummonStore::Neidan* nd = Selected())
            if (OnConvertExp) OnConvertExp(nd->name);
    };

    spitBtn_.reset(new MultiSelectButton());
    spitBtn_->Init(r, MultiSelectButton::Style::Button,
                   "gires4/经典红木/元件按钮/按钮.tcp", "吐出内丹", "", 85, 24);
    spitBtn_->OnClick = [this]()
    {
        if (const SummonStore::Neidan* nd = Selected())
            if (OnSpit) OnSpit(nd->name);
    };

    CenterOn(screenW, screenH);
    inited_ = true;
    return true;
}

void NeidanPanel::CenterOn(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    windowX = (screenW - kPanelW) / 2;
    windowY = (screenH - kPanelH) / 2;
    Layout();
}

void NeidanPanel::OpenNeidan(long long roleId, const std::string& nid, int index)
{
    roleId_ = roleId;
    nid_ = nid;
    select_ = (index > 0) ? index - 1 : 0;   // lua 的 i 是 1 基
    Refresh();
    Open();
    Activate();
}

void NeidanPanel::Refresh()
{
    loaded_ = false;
    if (roleId_ <= 0 || nid_.empty()) return;

    std::vector<SummonStore::Summon> list;
    if (!SummonStore::LoadAll(roleId_, list)) return;
    for (const auto& s : list)
    {
        if (s.nid == nid_)
        {
            summon_ = s;
            loaded_ = true;
            break;
        }
    }
    if (select_ >= (int)summon_.neidan.size()) select_ = (int)summon_.neidan.size() - 1;
    if (select_ < 0) select_ = 0;
}

const SummonStore::Neidan* NeidanPanel::Selected() const
{
    if (!loaded_) return nullptr;
    if (select_ < 0 || select_ >= (int)summon_.neidan.size()) return nullptr;
    return &summon_.neidan[select_];
}

void NeidanPanel::Layout()
{
    if (!closeBtn_) return;
    closeBtn_->SetBounds(windowX + kPanelW - 26, windowY + 1, 23, 23);
    convertBtn_->SetBounds(windowX + 18, windowY + 296, 86, 24);
    spitBtn_->SetBounds(windowX + 130, windowY + 296, 86, 24);
}

bool NeidanPanel::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kPanelW &&
           my >= windowY && my < windowY + kPanelH;
}

bool NeidanPanel::IsDragArea(int mx, int my) const
{
    // 全窗空白可拖（lua 窗口口径）
    return IsInWindow(mx, my);
}

void NeidanPanel::OnMove()
{
    Layout();
}

// 内丹图标：lua 内丹列表 格子 17x17 @ (68 + (i-1)*21, 50)，按钮 1,1
bool NeidanPanel::IconHit(int mx, int my, int* index) const
{
    if (!loaded_) return false;
    const int n = (int)summon_.neidan.size();
    for (int i = 0; i < n; ++i)
    {
        const int x = windowX + 68 + i * 21;
        const int y = windowY + 50;
        if (mx >= x && mx < x + 17 && my >= y && my < y + 17)
        {
            if (index) *index = i;
            return true;
        }
    }
    return false;
}

bool NeidanPanel::InListArea(int mx, int my) const
{
    return mx >= windowX + 68 && mx < windowX + 68 + 99 &&
           my >= windowY + 44 && my < windowY + 70;
}

void NeidanPanel::DrawIcons()
{
    if (!loaded_) return;
    const WasFrame* f = icon_.GetFrame(0);
    for (int i = 0; i < (int)summon_.neidan.size(); ++i)
    {
        const int x = windowX + 68 + i * 21;
        const int y = windowY + 50;

        if (i == select_)
            UiDraw::Frame(r_, x, y, 17, 17, 200, 170, 90);   // lua 内丹列表.rect 选中框

        if (f && f->tex)
        {
            SDL_Rect dst{ x + 1, y + 1, f->width, f->height };
            UiDraw::Blit(r_, f->tex, nullptr, &dst);
        }
    }
}

void NeidanPanel::DrawProgress()
{
    const SummonStore::Neidan* nd = Selected();
    if (!nd) return;

    const long long maxExp = SummonStore::NeidanExpOf(nd->level);
    const double ratio = (maxExp > 0) ? std::min(1.0, std::max(0.0, (double)nd->exp / (double)maxExp)) : 0.0;

    const int x = windowX + 69, y = windowY + 268, w = 152, h = 13;
    if (const WasFrame* f = bar_.GetFrame(0))
    {
        const int srcW = std::max(1, (int)(f->width * ratio));
        SDL_Rect src{ 0, 0, srcW, f->height };
        SDL_Rect dst{ x, y, std::max(1, (int)(w * ratio)), h };
        SDL_RenderCopy(r_, f->tex, &src, &dst);
    }
}

void NeidanPanel::DrawTexts()
{
    const SummonStore::Neidan* nd = Selected();
    if (!nd) return;

    TextStyle st;
    st.size = 14;
    st.bold = false;
    st.shadow = true;
    st.color = SDL_Color{ 240, 230, 190, 255 };

    auto line = [&](const std::string& s, int x, int y, int w)
    {
        TextRender::Get().DrawIn(s, SDL_Rect{ windowX + x, windowY + y, w, 15 }, st);
    };

    line(nd->name, 112, 88, 111);

    char buf[96];
    if (nd->dianhua != 0)      std::snprintf(buf, sizeof buf, "点化%d级", nd->level);
    else if (nd->reincarn > 0) std::snprintf(buf, sizeof buf, "%d转%d级", nd->reincarn, nd->level);
    else                       std::snprintf(buf, sizeof buf, "%d级", nd->level);
    line(buf, 112, 111, 111);

    const int maxYuanqi = SummonStore::NeidanMaxYuanqi(*nd);
    std::snprintf(buf, sizeof buf, "%d/%d", nd->yuanqi, maxYuanqi);
    line(buf, 112, 134, 111);

    // 介绍文本（lua 内丹:取描述 → 静态说明；动态百分比版本后续接 17 个脚本公式）
    {
        const std::string desc = NeidanSkill::Desc(nd->name);
        auto lines = WrapText(desc, 187, 14, false);
        TextStyle ds = st;
        ds.color = SDL_Color{ 200, 200, 200, 255 };
        int y = windowY + 163;
        for (size_t i = 0; i < lines.size() && i < 6; ++i)
        {
            TextRender::Get().DrawIn(lines[i], SDL_Rect{ windowX + 40, y, 187, 16 }, ds);
            y += 16;
        }
    }

    const long long maxExp = SummonStore::NeidanExpOf(nd->level);
    std::snprintf(buf, sizeof buf, "%lld/%lld", (long long)nd->exp, maxExp);
    line(buf, 70, 267, 151);
}

void NeidanPanel::DrawContent()
{
    // 分割横线 + 三块列表框底图 + 经验框
    DrawStretch(r_, sep_, windowX + 22, windowY + 68, 210,
                sep_.GetFrame(0) ? sep_.GetFrame(0)->height : 20);
    DrawStretch(r_, listBox_, windowX + 108, windowY + 85, 118, 22);
    DrawStretch(r_, listBox_, windowX + 108, windowY + 108, 118, 22);
    DrawStretch(r_, listBox_, windowX + 108, windowY + 131, 118, 22);
    DrawStretch(r_, listBox_, windowX + 31, windowY + 159, 195, 100);
    DrawStretch(r_, listBox_, windowX + 66, windowY + 264, 160, 23);

    TextStyle ls;
    ls.size = 14;
    ls.bold = true;
    ls.shadow = false;
    ls.color = kLabelColor;
    auto label = [&](const char* s, int x, int y)
    {
        TextRender::Get().Draw(s, windowX + x, windowY + y, ls);
    };
    label("技能名称", 30, 87);
    label("等    级", 30, 110);
    label("元    气", 30, 133);
    label("经验", 30, 267);

    DrawIcons();
    DrawTexts();
    DrawProgress();

    // 悬停提示：lua 内丹按钮 置提示('#Y'+名称)
    if (hover_ >= 0 && loaded_ && hover_ < (int)summon_.neidan.size())
    {
        const std::string& nm = summon_.neidan[hover_].name;
        const int tw = TextRender::Get().Width(nm, 14, false);
        const int x = windowX + 68 + hover_ * 21;
        const int y = windowY + 72;
        UiDraw::Fill(r_, x - 2, y - 2, tw + 8, 20, 0, 0, 0, 220);
        TextStyle ts;
        ts.size = 14;
        ts.color = SDL_Color{ 255, 255, 115, 255 };
        TextRender::Get().Draw(nm, x + 2, y, ts);
    }
}

void NeidanPanel::Render()
{
    if (!IsOpen() || !r_) return;

    // lua 取经典红木窗口：先画 普通界面花(w-6,h-3)@ (3,0)，再画 普通界面底（九宫）压上去
    DrawRegion(r_, flower_, windowX + 3, windowY, kPanelW - 6, kPanelH - 3);
    if (const WasFrame* f = base_.GetFrame(0))
        UiDraw::NineSliceTiled(r_, f->tex, f->width, f->height, windowX, windowY,
                               kPanelW, kPanelH, 110, 110, 50, 50, 45);
    else
        UiDraw::Fill(r_, windowX, windowY, kPanelW, kPanelH, 40, 30, 22, 240);

    // 标题「内丹栏」
    {
        TextStyle st;
        st.size = 16;
        st.bold = true;
        st.shadow = false;
        st.color = kLabelColor;
        const int tw = TextRender::Get().Width("内丹栏", st.size, st.bold);
        TextRender::Get().Draw("内丹栏", windowX + kPanelW / 2 - tw / 2, windowY + 6, st);
    }

    DrawContent();

    if (closeBtn_) closeBtn_->Render();
    if (convertBtn_) convertBtn_->Render();
    if (spitBtn_) spitBtn_->Render();
}

bool NeidanPanel::HandleEvent(const SDL_Event& e)
{
    bool consumed = UIWindow::HandleEvent(e);
    if (!IsOpen()) return consumed;

    int mx = 0, my = 0;
    if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP)
    {
        mx = e.button.x; my = e.button.y;
    }
    else if (e.type == SDL_MOUSEMOTION)
    {
        mx = e.motion.x; my = e.motion.y;
    }

    int hit = -1;
    if (e.type == SDL_MOUSEMOTION)
        hover_ = IconHit(mx, my, &hit) ? hit : -1;

    if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT &&
        IconHit(mx, my, &hit))
    {
        select_ = hit;
        consumed = true;
    }

    consumed |= closeBtn_->HandleEventAt(e, mx, my);
    consumed |= convertBtn_->HandleEventAt(e, mx, my);
    consumed |= spitBtn_->HandleEventAt(e, mx, my);

    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT &&
        IsInWindow(mx, my))
    {
        if (!consumed) KeepPendingDrag();     // 空白处：这一下照样能拖窗
        consumed = true;
    }

    if (e.type == SDL_MOUSEMOTION || e.type == SDL_MOUSEBUTTONUP)
        Layout();
    return consumed;
}
