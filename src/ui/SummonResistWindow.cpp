#include "ui/SummonResistWindow.h"

#include "ui/UiDraw.h"
#include "ui/TextRender.h"
#include "utils.hpp"
#include "war/SummonData.h"
#include "core/MountControl.hpp"   // 坐骑管制加成（lua 召唤:刷新属性 末尾）

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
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

const int kHeaderH = 24;
const int kRowH = 15;
const int kRowPad = 5;
const int kColX[4] = { 0, 92, 147, 239 };
const int kColW[4] = { 92, 58, 92, 47 };

const char* const kGroupTitles[5] = { "法术抗性", "物理属性", "五行属性", "法术增强", "其他" };

TextStyle RowStyle()
{
    TextStyle st;
    st.size = 12;
    st.bold = false;
    st.color = SDL_Color{ 255, 255, 255, 255 };
    st.shadow = true;
    return st;
}

TextStyle HeadStyle()
{
    TextStyle st;
    st.size = 14;
    st.bold = true;
    st.color = SDL_Color{ 255, 240, 200, 255 };
    st.align = TextAlign::Center;
    st.shadow = true;
    return st;
}

bool IsIntegerField(const std::string& n)
{
    static const char* const kInts[] = {
        "根骨", "灵性", "敏捷", "力量", "速度", "防御",
        "物理吸收", "抗封印", "抗混乱", "抗昏睡", "抗中毒",
        "抗风", "抗火", "抗水", "抗雷", "抗遗忘", "抗鬼火",
        "抗三尸虫", "抗反震", "抗灵宝伤害", "抗中毒上限",
        "金", "木", "水", "火", "土",
        "连击次数", "反击次数", "亲密", "初血", "初法", "初攻", "初敏",
        "亲密度", "血初值", "法初值", "攻初值", "敏初值",
    };
    for (const char* s : kInts)
        if (n == s) return true;
    return false;
}

std::string FormatValue(const std::string& name, double v)
{
    char buf[64];
    if (name == "成长率")
    {
        std::snprintf(buf, sizeof(buf), "%.3f", v);
        return buf;
    }
    if (name == "亲密度")
    {
        std::snprintf(buf, sizeof(buf), "%lld", (long long)std::floor(v));
        return buf;
    }
    if (IsIntegerField(name))
    {
        std::snprintf(buf, sizeof(buf), "%lld", (long long)std::floor(v));
        return buf;
    }
    std::snprintf(buf, sizeof(buf), "%.2f", v);
    return buf;
}

} // namespace

SummonResistWindow::SummonResistWindow()
{
    groups_.resize(5);
}

SummonResistWindow::~SummonResistWindow()
{
    closeBtn_.reset();
    refreshBtn_.reset();
    panelWas_.Destroy();
    headerWas_.Destroy();
    closeWas_.Destroy();
    refreshWas_.Destroy();
}

bool SummonResistWindow::Init(SDL_Renderer* r, int screenW, int screenH)
{
    r_ = r;
    screenW_ = screenW;
    screenH_ = screenH;
    if ((screenW_ <= 0 || screenH_ <= 0) && r)
        SDL_GetRendererOutputSize(r, &screenW_, &screenH_);

    if (!inited_)
    {
        std::vector<uint8_t> buf;
        // lua 抗性窗背景是 ui/bg2.png 动态拉伸；本工程沿用抗性窗的九宫透明框
        if (ReadLooseRes("gires4/经典红木/元件按钮/透明框_2.tcp", buf))
            panelWas_.LoadFromMemory(r, buf.data(), buf.size());
        const WasFrame* pf = panelWas_.GetFrame(0);
        panelTex_ = pf ? pf->tex : nullptr;

        if (ReadLooseRes("gires4/经典红木/元件按钮/抗性-标题.tcp", buf))
            headerWas_.LoadFromMemory(r, buf.data(), buf.size());
        headerWas_.SetFrame(0);
        const WasFrame* hf = headerWas_.GetFrame(0);
        headerTex_ = hf ? hf->tex : nullptr;

        if (ReadLooseRes("ui/gban.tcp", buf) &&
            closeWas_.LoadFromMemory(r, buf.data(), buf.size()))
        {
            closeBtn_.reset(new WasButton());
            closeBtn_->InitFromSprite(r, &closeWas_);
            closeBtn_->OnClick = [this]() { Close(); };
        }
        if (ReadLooseRes("ui/sx.tcp", buf) &&
            refreshWas_.LoadFromMemory(r, buf.data(), buf.size()))
        {
            refreshBtn_.reset(new WasButton());
            refreshBtn_->InitFromSprite(r, &refreshWas_);
            refreshBtn_->OnClick = [this]() { Refresh(); };
        }

        inited_ = true;
    }

    windowX = 410;
    windowY = (screenH_ - 495) / 2;
    if (windowY < 0) windowY = 4;
    Refresh();
    return true;
}

void SummonResistWindow::SetSummon(const SummonStore::Summon& s)
{
    summon_ = s;
    valid_ = true;
    Refresh();
}

void SummonResistWindow::Refresh()
{
    BuildRows();
    Layout();
}

void SummonResistWindow::Layout()
{
    panelH_ = kHeaderH * 5 + kRowPad;
    for (int g = 0; g < 5; ++g)
        panelH_ += ((int)groups_[g].size() + 1) / 2 * kRowH;

    // 只做越界保护，不重设 windowY：UIWindow 拖动后不能把窗口弹回原位
    if (windowY + panelH_ > screenH_ - 4)
        windowY = std::max(4, screenH_ - panelH_ - 4);

    if (closeBtn_) closeBtn_->SetPosition(windowX + kPanelW - 28, windowY + 1);
    if (refreshBtn_) refreshBtn_->SetPosition(windowX + kPanelW - 60, windowY + 2);
}

bool SummonResistWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kPanelW &&
           my >= windowY && my < windowY + panelH_;
}

bool SummonResistWindow::IsDragArea(int mx, int my) const
{
    if (!IsInWindow(mx, my) || my >= windowY + kHeaderH) return false;
    if (mx >= windowX + kPanelW - 62) return false;
    return true;
}

void SummonResistWindow::OnMove()
{
    Layout();
}

void SummonResistWindow::BuildRows()
{
    values_.clear();
    for (int g = 0; g < 5; ++g) groups_[g].clear();
    if (!valid_) return;

    const SummonTpl* tpl = nullptr;
    if (!summon_.originName.empty()) tpl = SummonByName(summon_.originName.c_str());
    if (!tpl && summon_.shape > 0) tpl = SummonByShape(summon_.shape);

    // 坐骑管制加成（lua 召唤:刷新属性 末尾叠坐骑技能）：只影响显示，不写存档
    std::map<std::string, double> extra;
    if (roleId_ > 0)
    {
        MountControl::Bonus mb;
        if (MountControl::BonusFor(roleId_, 0, summon_.nid, &mb))
        {
            std::vector<MountControl::ResistRow> rows;
            MountControl::CollectResistRows(mb, &rows);
            for (const auto& r : rows) extra[r.name] += r.value;
        }
    }

    auto add = [&](int g, const std::string& key, const std::string& display, double v)
    {
        auto it = extra.find(display);
        if (it != extra.end()) { v += it->second; extra.erase(it); }
        if (std::fabs(v) < 0.0001) return;
        Row r;
        r.name = display;
        r.value = FormatValue(display, v);
        groups_[g].push_back(r);
        values_[display] = r.value;
    };

    // 法术抗性：召唤库目前提供 抗封印/抗混乱；炼妖（数据.炼妖）按项累加
    std::map<std::string, double> refine;
    for (const auto& one : summon_.refine)
        for (const auto& kv : one)
            refine[kv.first] += kv.second;

    // 技能计算（算法.lua:160-242）：天生 + 领悟技能里的抗性/五行项，
    // 顺序与 lua 一致：天生 + 炼妖 → 技能 → 抗性 75 封顶 → 坐骑（坐骑在 add 里叠）。
    std::vector<std::string> skNames;
    SummonStore::CollectSkillNames(summon_, &skNames);
    SummonSkillBonus skb;
    const bool hasSk = !skNames.empty() &&
                       ComputeSummonSkillBonus(skNames, summon_.intimacy, &skb);
    auto cap75 = [](double v) { return (v > 75.0) ? 75.0 : v; };

    if (tpl)
    {
        add(0, "抗封印", "抗封印",
            cap75((double)tpl->kangFengYin + refine["抗封印"] + (hasSk ? skb.kangFengYin : 0)));
        add(0, "抗混乱", "抗混乱",
            cap75((double)tpl->kangHunLuan + refine["抗混乱"] + (hasSk ? skb.kangHunLuan : 0)));
    }
    else
    {
        add(0, "抗封印", "抗封印",
            cap75(refine["抗封印"] + (hasSk ? skb.kangFengYin : 0)));
        add(0, "抗混乱", "抗混乱",
            cap75(refine["抗混乱"] + (hasSk ? skb.kangHunLuan : 0)));
    }

    // 炼妖可增加的其余法抗（灵犀角/云罗帐/五溪散/雪蟾蜍/沧海珠/蓝田玉/烈焰砂/霄汉鼎/忆梦符/辟邪珠）
    static const char* const kRefineResists[] = {
        "抗昏睡", "抗中毒", "抗水", "抗雷", "抗火", "抗风", "抗遗忘", "抗鬼火"
    };
    for (const char* key : kRefineResists)
    {
        auto it = refine.find(key);
        double v = (it != refine.end()) ? it->second : 0.0;
        if (std::strcmp(key, "抗遗忘") == 0 && hasSk) v += skb.kangYiWang;
        if (v != 0.0) add(0, key, key, std::strcmp(key, "抗遗忘") == 0 ? cap75(v) : v);
    }

    // 物理属性
    if (tpl) add(1, "物理吸收", "物理吸收", (double)tpl->kangWuli + refine["物理吸收"]);
    else add(1, "物理吸收", "物理吸收", refine["物理吸收"]);
    const double 亲密 = summon_.intimacy;
    add(1, "连击次数", "连击次数", std::min(9.0, 3.0 + std::floor(0.18 * (亲密 / 10000.0))));
    add(1, "连击率", "连击率", std::min(12.0, 3.0 + 0.18 * (亲密 / 10000.0)));
    add(1, "致命几率", "致命几率", std::min(8.0, 3.0 + 0.1 * (亲密 / 10000.0)));

    // 五行属性
    if (tpl)
    {
        // 技能计算：每个 *诀 把五行各 floor(×0.5)，再给对应一行 +50（算法.lua:208-227）
        double jin = (double)tpl->jin, mu = (double)tpl->mu, shui = (double)tpl->shui;
        double huo = (double)tpl->huo, tu = (double)tpl->tu;
        if (hasSk)
        {
            for (int i = 0; i < skb.halfCount; ++i)
            {
                jin  = std::floor(jin  * 0.5); mu   = std::floor(mu   * 0.5);
                shui = std::floor(shui * 0.5); huo  = std::floor(huo  * 0.5);
                tu   = std::floor(tu   * 0.5);
            }
            jin  += skb.elemAdd[0]; mu  += skb.elemAdd[1]; tu += skb.elemAdd[2];
            shui += skb.elemAdd[3]; huo += skb.elemAdd[4];
        }
        add(2, "金", "金", jin);
        add(2, "木", "木", mu);
        add(2, "水", "水", shui);
        add(2, "火", "火", huo);
        add(2, "土", "土", tu);
    }

    // 怒仙 / 恨仙：五系狂暴几率、五系忽视抗性（只显示非 0 项）
    if (hasSk)
    {
        static const char* const kKbNames[] = {
            "", "水系狂暴几率", "火系狂暴几率", "雷系狂暴几率", "风系狂暴几率", "鬼火狂暴几率"
        };
        static const char* const kPierceNames[] = {
            "", "忽视抗水", "忽视抗火", "忽视抗雷", "忽视抗风", "忽视抗鬼火"
        };
        for (int e = 1; e <= 5; ++e)
        {
            if (skb.kbRate[e])     add(0, kKbNames[e],     kKbNames[e],     (double)skb.kbRate[e]);
            if (skb.pierce[e])     add(0, kPierceNames[e], kPierceNames[e], (double)skb.pierce[e]);
        }
    }

    // 法术增强：召唤库/存档当前没有该组字段；保留标题条与空列表
    // 其他属性：lua 别名映射
    const float grow = (summon_.hasInitial && summon_.grow > 0.0f)
        ? summon_.grow : (tpl ? tpl->grow : 0.0f);
    add(4, "成长", "成长率", (double)grow);
    add(4, "亲密", "亲密度", 亲密);
    add(4, "初血", "血初值", (double)(summon_.hasInitial ? summon_.hp0 : (tpl ? tpl->hp0 : 0)));
    add(4, "初法", "法初值", (double)(summon_.hasInitial ? summon_.mp0 : (tpl ? tpl->mp0 : 0)));
    add(4, "初攻", "攻初值", (double)(summon_.hasInitial ? summon_.atk0 : (tpl ? tpl->atk0 : 0)));
    add(4, "初敏", "敏初值", (double)(summon_.hasInitial ? summon_.spd0 : (tpl ? tpl->spd0 : 0)));

    // 坐骑加成里「基础行里没有」的项（命中率/狂暴/忽视防御/加强仙法…）单独补行
    for (const auto& kv : extra)
    {
        int g = 1;   // 默认物理属性
        static const char* const kLaw[] = {
            "抗雷", "抗水", "抗风", "抗火", "抗鬼火", "抗封印", "抗混乱",
            "抗昏睡", "抗遗忘", "抗中毒", "抗三尸虫", "抗震慑"
        };
        for (const char* n : kLaw) if (kv.first == n) g = 0;
        static const char* const kAmp[] = { "加强雷", "加强风", "加强火", "加强水", "加强鬼火" };
        for (const char* n : kAmp) if (kv.first == n) g = 3;
        Row r;
        r.name = kv.first;
        r.value = FormatValue(kv.first, kv.second);
        groups_[g].push_back(r);
        values_[kv.first] = r.value;
    }

    Log("[SUMMONRESIST] 行数 %d/%d/%d/%d/%d\n",
        (int)groups_[0].size(), (int)groups_[1].size(), (int)groups_[2].size(),
        (int)groups_[3].size(), (int)groups_[4].size());
}

int SummonResistWindow::GroupRowCount(int group) const
{
    if (group < 0 || group >= 5) return 0;
    return ((int)groups_[group].size() + 1) / 2;
}

std::string SummonResistWindow::ValueText(const std::string& name) const
{
    auto it = values_.find(name);
    return it == values_.end() ? std::string() : it->second;
}

void SummonResistWindow::DrawHeaders()
{
    int y = windowY;
    for (int g = 0; g < 5; ++g)
    {
        if (headerTex_)
            UiDraw::NineSlice(r_, headerTex_, headerWas_.GetWidth(), headerWas_.GetHeight(),
                              windowX, y, kPanelW, kHeaderH, 8);
        else
        {
            UiDraw::Fill(r_, windowX, y, kPanelW, kHeaderH, 60, 40, 30, 220);
            UiDraw::Frame(r_, windowX, y, kPanelW, kHeaderH, 200, 170, 120);
        }
        SDL_Rect box{ windowX, y, kPanelW, kHeaderH };
        TextRender::Get().DrawIn(kGroupTitles[g], box, HeadStyle());
        y += kHeaderH + GroupRowCount(g) * kRowH;
    }
}

void SummonResistWindow::DrawRows()
{
    TextStyle st = RowStyle();
    int y = windowY + kHeaderH;
    for (int g = 0; g < 5; ++g)
    {
        const int listX = (g == 0) ? 5 : 7;
        const int rows = GroupRowCount(g);
        for (int r = 0; r < rows; ++r)
        {
            const int a = r * 2;
            const int b = a + 1;
            if (a < (int)groups_[g].size())
            {
                SDL_Rect n1{ windowX + listX + kColX[0], y, kColW[0], 14 };
                SDL_Rect v1{ windowX + listX + kColX[1], y, kColW[1], 14 };
                TextRender::Get().DrawIn(groups_[g][a].name, n1, st);
                TextRender::Get().DrawIn(groups_[g][a].value, v1, st);
            }
            if (b < (int)groups_[g].size())
            {
                SDL_Rect n2{ windowX + listX + kColX[2], y, kColW[2], 14 };
                SDL_Rect v2{ windowX + listX + kColX[3], y, kColW[3], 14 };
                TextRender::Get().DrawIn(groups_[g][b].name, n2, st);
                TextRender::Get().DrawIn(groups_[g][b].value, v2, st);
            }
            y += kRowH;
        }
        y += kHeaderH;
    }
}

void SummonResistWindow::Render()
{
    if (!IsOpen() || !r_) return;

    UiDraw::Fill(r_, windowX, windowY, kPanelW, panelH_, 30, 22, 18, 225);
    if (panelTex_)
        UiDraw::NineSlice(r_, panelTex_, panelWas_.GetWidth(), panelWas_.GetHeight(),
                          windowX, windowY, kPanelW, panelH_, 12);
    UiDraw::Frame(r_, windowX, windowY, kPanelW, panelH_, 200, 170, 120);

    DrawHeaders();
    DrawRows();

    if (refreshBtn_) refreshBtn_->Render();
    if (closeBtn_) closeBtn_->Render();
}

bool SummonResistWindow::HandleEvent(const SDL_Event& e)
{
    bool consumed = UIWindow::HandleEvent(e);
    if (!IsOpen()) return consumed;

    if (closeBtn_) consumed |= closeBtn_->HandleEvent(e);
    if (refreshBtn_) consumed |= refreshBtn_->HandleEvent(e);

    if (e.type == SDL_MOUSEMOTION || e.type == SDL_MOUSEBUTTONUP)
        Layout();
    return consumed;
}

void SummonResistWindow::Toggle(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    if (IsOpen())
    {
        Close();
        return;
    }
    windowY = (screenH_ - 495) / 2;
    if (windowY < 0) windowY = 4;
    Refresh();
    Open();
}

void SummonResistWindow::CenterOn(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    windowX = 410;
    windowY = (screenH_ - 495) / 2;
    if (windowY < 0) windowY = 4;
    Layout();
}
