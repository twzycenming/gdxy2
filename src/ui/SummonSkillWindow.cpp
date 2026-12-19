#include "ui/SummonSkillWindow.h"
#include "InputScale.h"

#include "ui/UiDraw.h"
#include "ui/TextRender.h"
#include "ui/NoticeWindow.h"
#include "utils.hpp"
#include "core/SkillCatalog.hpp"
#include "war/SummonData.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <sstream>

namespace
{

bool ReadLooseRes(const char* rel, std::vector<uint8_t>& out)
{
    std::ifstream in(ResDataPathGbk(rel).c_str(), std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return !out.empty();
}

const int kSlotCoordsX[9] = { 134, 69, 52, 69, 136, 204, 221, 204, 134 };
const int kSlotCoordsY[9] = { 180, 205, 272, 339, 356, 339, 272, 205, 272 };

TextStyle TipStyle()
{
    TextStyle st;
    st.size = 14;
    st.bold = false;
    st.color = SDL_Color{ 255, 240, 180, 255 };
    st.shadow = true;
    return st;
}

} // namespace

SummonSkillWindow::SummonSkillWindow() = default;

SummonSkillWindow::~SummonSkillWindow()
{
    closeBtn_.reset();
    supportBtn_.reset();
    deleteBtn_.reset();
    panelWas_.Destroy();
    for (auto& kv : icons_)
        if (kv.second) kv.second->Release();
    icons_.clear();
}

bool SummonSkillWindow::Init(SDL_Renderer* r, int screenW, int screenH)
{
    r_ = r;
    screenW_ = screenW;
    screenH_ = screenH;
    if ((screenW_ <= 0 || screenH_ <= 0) && r)
        SDL_GetRendererOutputSize(r, &screenW_, &screenH_);

    if (!inited_)
    {
        std::vector<uint8_t> buf;
        if (ReadLooseRes("gires4/经典红木/窗口底图/召唤兽技能.tcp", buf))
            panelWas_.LoadFromMemory(r, buf.data(), buf.size());
        if (!panelWas_.GetFrame(0))
            Log("[SUMMONSKILL] 背景 召唤兽技能.tcp 缺失\n");

        closeBtn_.reset(new MultiSelectButton());
        closeBtn_->Init(r, MultiSelectButton::Style::Button,
                        "gires4/经典红木/窗口底图/关闭按钮.tcp", "", "", 23, 23);
        closeBtn_->OnClick = [this]() { Close(); };

        supportBtn_.reset(new MultiSelectButton());
        supportBtn_->Init(r, MultiSelectButton::Style::Button,
                          "gires4/经典红木/元件按钮/按钮.tcp", "支援列表", "", 60, 24);
        supportBtn_->OnClick = [this]()
        {
            if (OnSupportList) OnSupportList();
            else ShowToast("#Y支援列表尚未开放");
        };

        deleteBtn_.reset(new MultiSelectButton());
        deleteBtn_->Init(r, MultiSelectButton::Style::Button,
                         "gires4/经典红木/元件按钮/按钮.tcp", "删除技能", "", 60, 24);
        deleteBtn_->OnClick = [this]()
        {
            if (OnDeleteSkill) OnDeleteSkill();
            else ShowToast("#Y删除技能尚未开放");
        };

        inited_ = true;
    }

    CenterOn(screenW_, screenH_);
    return true;
}

void SummonSkillWindow::SetSummon(const SummonStore::Summon& s)
{
    summon_ = s;
    valid_ = true;
    Log("[SUMMONSKILL] 设置召唤兽 nid=%s 外形=%d 已开=%d 封印=%d 未开启=%d 领悟=%d\n",
        summon_.nid.c_str(), summon_.shape,
        summon_.skillSlots.opened, summon_.skillSlots.sealed,
        summon_.skillSlots.closed, (int)summon_.learnedSkills.size());
}

void SummonSkillWindow::Clear()
{
    valid_ = false;
    summon_ = SummonStore::Summon{};
}

void SummonSkillWindow::Toggle(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    if (IsOpen())
    {
        Close();
        return;
    }
    CenterOn(screenW_, screenH_);
    Open();
}

void SummonSkillWindow::CenterOn(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    windowX = (screenW_ - kPanelW) / 2;
    windowY = (screenH_ - kPanelH) / 2;
    Layout();
}

void SummonSkillWindow::Layout()
{
    if (!inited_) return;
    if (closeBtn_) closeBtn_->SetBounds(windowX + kPanelW - 26, windowY + 1, 23, 23);
    if (supportBtn_) supportBtn_->SetBounds(windowX + 47, windowY + 410, 60, 24);
    if (deleteBtn_) deleteBtn_->SetBounds(windowX + 215, windowY + 410, 60, 24);
}

bool SummonSkillWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kPanelW &&
           my >= windowY && my < windowY + kPanelH;
}

bool SummonSkillWindow::IsDragArea(int mx, int my) const
{
    // 全窗空白可拖（lua 窗口口径）；技能行/按钮会认领按下
    return IsInWindow(mx, my);
}

void SummonSkillWindow::OnMove()
{
    Layout();
}

std::vector<std::string> SummonSkillWindow::NaturalSkills() const
{
    std::vector<std::string> out;
    if (!valid_) return out;
    const SummonTpl* tpl = nullptr;
    // lua 取天生技能(外形)：飞升/换造型后按新外形查，不能再用原名模板
    if (summon_.shape > 0) tpl = SummonByShapeType(summon_.shape, summon_.type);
    if (!tpl && summon_.shape > 0) tpl = SummonByShape(summon_.shape);
    if (!tpl && !summon_.originName.empty()) tpl = SummonByName(summon_.originName.c_str());
    if (!tpl || !tpl->skills) return out;

    std::string all(tpl->skills);
    std::stringstream ss(all);
    std::string item;
    while (std::getline(ss, item, '|'))
    {
        if (!item.empty()) out.push_back(item);
    }
    return out;
}

SDL_Texture* SummonSkillWindow::IconTex(int icon, int* w, int* h)
{
    std::map<int, Image*>::iterator it = icons_.find(icon);
    if (it != icons_.end())
    {
        if (!it->second) return nullptr;
        if (w) *w = it->second->GetWidth();
        if (h) *h = it->second->GetHeight();
        return it->second->AcquireTexture(r_);
    }

    Image* img = nullptr;
    if (icon > 0)
    {
        char rel[64];
        std::snprintf(rel, sizeof(rel), "magic/icon/%04d.tga", icon);
        img = Image::CreateFromFile(ResDataPathGbk(rel).c_str());
    }
    icons_[icon] = img;
    if (!img) return nullptr;
    if (w) *w = img->GetWidth();
    if (h) *h = img->GetHeight();
    return img->AcquireTexture(r_);
}

void SummonSkillWindow::DrawGrid()
{
    // 天生技能网格 (150,65,500,80)，格子 54x54，5 列
    const std::vector<std::string> names = NaturalSkills();
    for (int i = 0; i < 5; ++i)
    {
        const int x = windowX + 150 + i * 54;
        const int y = windowY + 65 + 2;
        UiDraw::Fill(r_, x + 2, y, 50, 50, 20, 16, 12, 150);
        if (i >= (int)names.size()) continue;

        const SkillCatalog::Rec* cat = SkillCatalog::Find(names[i]);
        int iw = 0, ih = 0;
        SDL_Texture* tex = cat ? IconTex(cat->icon, &iw, &ih) : nullptr;
        if (tex)
        {
            SDL_Rect dst{ x + 2, y, 50, 50 };
            UiDraw::Blit(r_, tex, nullptr, &dst);
        }
        else
        {
            UiDraw::Fill(r_, x + 5, y + 3, 44, 44, 70, 54, 30, 220);
            TextStyle st = TipStyle();
            st.align = TextAlign::Center;
            SDL_Rect box{ x + 2, y, 50, 50 };
            TextRender::Get().DrawIn(names[i], box, st);
        }
    }
}

void SummonSkillWindow::DrawEquipped()
{
    if (!valid_) return;

    const SummonStore::SkillSlots& sl = summon_.skillSlots;
    const int opened = std::max(0, sl.opened);
    const int sealed = std::max(0, sl.sealed);
    const int closed = std::max(0, sl.closed);

    for (int i = 0; i < 8; ++i)
    {
        const int x = windowX + kSlotCoordsX[i];
        const int y = windowY + kSlotCoordsY[i];
        UiDraw::Fill(r_, x, y, 50, 50, 20, 16, 12, 150);

        int icon = 0;
        std::string tip;
        if (i < opened && i < (int)summon_.learnedSkills.size())
        {
            const SkillCatalog::Rec* cat = SkillCatalog::Find(summon_.learnedSkills[i]);
            icon = cat ? cat->icon : 0;
            tip = summon_.learnedSkills[i] + "(普通技能)";
        }
        else if (i >= opened && i < opened + sealed)
        {
            icon = 7777;
            tip = "技能格(封印)";
        }
        else if (i >= opened + sealed && i < opened + sealed + closed)
        {
            icon = 8888;
            tip = "技能格(未获得)";
        }
        else
        {
            continue;
        }

        int iw = 0, ih = 0;
        SDL_Texture* tex = IconTex(icon, &iw, &ih);
        if (tex)
        {
            SDL_Rect dst{ x, y, 50, 50 };
            UiDraw::Blit(r_, tex, nullptr, &dst);
        }
        else
        {
            UiDraw::Fill(r_, x + 3, y + 3, 44, 44, 70, 54, 30, 220);
        }
    }

    // lua: if r.类型 > 5 then 第9格 9999 else 清空
    if (summon_.type > 5)
    {
        const int x = windowX + kSlotCoordsX[8];
        const int y = windowY + kSlotCoordsY[8];
        int iw = 0, ih = 0;
        SDL_Texture* tex = IconTex(9999, &iw, &ih);
        if (tex)
        {
            SDL_Rect dst{ x, y, 50, 50 };
            UiDraw::Blit(r_, tex, nullptr, &dst);
        }
    }
}

void SummonSkillWindow::DrawTooltip()
{
    if (!valid_) return;

    int mx = 0, my = 0;
    inputs::Mouse(&mx, &my);
    if (!IsInWindow(mx, my)) return;

    std::vector<std::string> natural = NaturalSkills();
    std::string text;

    // 天生技能
    for (int i = 0; i < 5 && i < (int)natural.size(); ++i)
    {
        const int x = windowX + 150 + i * 54 + 2;
        const int y = windowY + 65 + 2;
        if (mx >= x && mx < x + 50 && my >= y && my < y + 50)
        {
            text = natural[i] + "（天生技能）";
            break;
        }
    }

    if (text.empty())
    {
        const SummonStore::SkillSlots& sl = summon_.skillSlots;
        for (int i = 0; i < 8; ++i)
        {
            const int x = windowX + kSlotCoordsX[i];
            const int y = windowY + kSlotCoordsY[i];
            if (mx < x || mx >= x + 50 || my < y || my >= y + 50) continue;
            if (i < sl.opened && i < (int)summon_.learnedSkills.size())
                text = summon_.learnedSkills[i] + "（普通技能）";
            else if (i >= sl.opened && i < sl.opened + sl.sealed)
                text = "技能格（封印）：明雷战斗随机开启 / 地宫积分 / 渡玄丹";
            else if (i >= sl.opened + sl.sealed && i < sl.opened + sl.sealed + sl.closed)
                text = "技能格（未获得）：点化升级 / 聚魄丹 / 启灵 / 木息积分兑换";
            break;
        }
    }

    if (text.empty() && summon_.type > 5)
    {
        const int x = windowX + kSlotCoordsX[8];
        const int y = windowY + kSlotCoordsY[8];
        if (mx >= x && mx < x + 50 && my >= y && my < y + 50)
            text = "神兽技能格";
    }
    if (text.empty()) return;

    TextStyle st = TipStyle();
    int tw = 0, th = 0;
    TextRender::Get().Measure(text, st.size, st.bold, &tw, &th);
    int tx = mx + 12;
    int ty = my + 18;
    if (tx + tw + 8 > screenW_) tx = screenW_ - tw - 12;
    if (ty + th + 8 > screenH_) ty = my - th - 12;
    UiDraw::Fill(r_, tx - 4, ty - 3, tw + 8, th + 6, 25, 18, 12, 235);
    UiDraw::Frame(r_, tx - 4, ty - 3, tw + 8, th + 6, 200, 165, 90);
    TextRender::Get().Draw(text, tx, ty, st);
}

void SummonSkillWindow::ShowToast(const std::string& text, int ms)
{
    // lua 口径：窗口层:提示窗口(str) → 屏幕中央公共提示弹窗（+ sound/addon/sysmsg.wav）
    (void)ms;
    toast_.clear();
    toastUntil_ = 0;
    if (text.empty()) return;
    NoticeWindow::Get().Add(text);
}

void SummonSkillWindow::Render()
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
        UiDraw::Fill(r_, windowX, windowY, kPanelW, kPanelH, 40, 30, 22, 240);
        UiDraw::Frame(r_, windowX, windowY, kPanelW, kPanelH, 200, 170, 120);
    }

    DrawGrid();
    DrawEquipped();

    if (closeBtn_) closeBtn_->Render();
    if (supportBtn_) supportBtn_->Render();
    if (deleteBtn_) deleteBtn_->Render();

    DrawTooltip();
}

bool SummonSkillWindow::HandleEvent(const SDL_Event& e)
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

    consumed |= closeBtn_->HandleEventAt(e, mx, my);
    consumed |= supportBtn_->HandleEventAt(e, mx, my);
    consumed |= deleteBtn_->HandleEventAt(e, mx, my);

    if (e.type == SDL_MOUSEMOTION || e.type == SDL_MOUSEBUTTONUP)
        Layout();
    return consumed;
}
