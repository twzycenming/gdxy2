#include "ui/TransformWindow.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>

#include "core/DatabaseInit.hpp"
#include "core/ItemLibrary.hpp"
#include "core/ItemStore.hpp"
#include "core/RoleGrowth.hpp"
#include "ui/UiDraw.h"
#include "TextRender.h"
#include "utils.hpp"

namespace
{

const int kPanelW = 561;
const int kPanelH = 371;

const int kListX = 394;
const int kListY = 54;
const int kListW = 126;
const int kListH = 280;
const int kRowH = 18;
const int kRowsVisible = 15;      // 280 / 18 = 15

bool ReadLooseRes(const char* rel, std::vector<uint8_t>& out)
{
    std::ifstream in(ResDataPathGbk(rel).c_str(), std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return !out.empty();
}

LuaValue* FindField(LuaValue& v, const char* k)
{
    if (v.type != LuaValue::Type::Table || !v.tab) return nullptr;
    auto it = v.tab->find(U(k));
    return it == v.tab->end() ? nullptr : &it->second;
}

const LuaValue* FindField(const LuaValue& v, const char* k)
{
    if (v.type != LuaValue::Type::Table || !v.tab) return nullptr;
    auto it = v.tab->find(U(k));
    return it == v.tab->end() ? nullptr : &it->second;
}

long long NumOf(const LuaValue& v, const char* k)
{
    const LuaValue* f = FindField(v, k);
    return (f && f->type == LuaValue::Type::Number) ? f->num : 0;
}

std::string StrOf(const LuaValue& v, const char* k)
{
    const LuaValue* f = FindField(v, k);
    return (f && f->type == LuaValue::Type::String) ? f->str : std::string();
}

LuaValue Clone(const LuaValue& v)
{
    if (v.type == LuaValue::Type::Array)
    {
        LuaValue out = LuaValue::Arr();
        if (v.arr)
            for (const auto& item : *v.arr) out.arr->push_back(Clone(item));
        return out;
    }
    if (v.type == LuaValue::Type::Table)
    {
        LuaValue out = LuaValue::Tab();
        if (v.tab)
            for (const auto& [key, item] : *v.tab) out.tab->emplace(key, Clone(item));
        return out;
    }
    if (v.type == LuaValue::Type::String) return LuaValue::Str(v.str);
    if (v.type == LuaValue::Type::Number)
        return v.isfloat ? LuaValue::Float(v.fval) : LuaValue::Num(v.num);
    if (v.type == LuaValue::Type::Bool) return LuaValue::Bool(v.b);
    return LuaValue::Nil();
}

bool IsCardType(const std::string& type)
{
    return type == "强法" || type == "抗性" || type == "物理";
}

std::string FitText(const std::string& s, int maxW)
{
    if (TextRender::Get().Width(s, 12, false) <= maxW) return s;
    std::string out;
    for (size_t i = 0; i < s.size(); )
    {
        size_t n = 1;
        unsigned char c = (unsigned char)s[i];
        if (c >= 0xF0) n = 4;
        else if (c >= 0xE0) n = 3;
        else if (c >= 0xC0) n = 2;
        if (i + n > s.size()) n = 1;
        std::string next = out + s.substr(i, n);
        if (TextRender::Get().Width(next, 12, false) > maxW - 6) break;
        out = next;
        i += n;
    }
    if (out.size() < s.size()) out += "..";
    return out;
}

// 物品库里有重名（例如 9003/9004 都叫「蟾蜍」），lua 的 物品库[name] 取表中的那一项；
// 卡图实际只存在于 card/<id>.tcp。按名字找所有同 id，优先选有卡图的那个。
int CardAssetId(const std::string& name)
{
    for (int id = 1; id <= 121071; ++id)
    {
        const ItemDef* def = ItemById(id);
        if (!def || name != def->name) continue;
        char rel[64];
        std::snprintf(rel, sizeof rel, "card/%d.tcp", id);
        std::ifstream probe(ResDataPathGbk(rel).c_str(), std::ios::binary);
        if (probe) return id;
    }
    const ItemDef* def = ItemByName(name.c_str());
    return def ? def->id : 0;
}

} // namespace

bool TransformWindow::Init(SDL_Renderer* r, int screenW, int screenH)
{
    renderer_ = r;
    screenW_ = screenW;
    screenH_ = screenH;

    if (!inited_)
    {
        std::vector<uint8_t> bytes;
        if (ReadLooseRes("gires2/0xBD566902.tcp", bytes) &&
            panel_.LoadFromMemory(r, bytes.data(), bytes.size()))
        {
            const WasFrame* f = panel_.GetFrame(0);
            Log("[TRANSFORM] 背景 0xBD566902 帧=%d 尺寸=%dx%d（lua 窗口 %dx%d）\n",
                panel_.GetTotalFrames(), f ? f->width : -1, f ? f->height : -1, kPanelW, kPanelH);
        }
        else
        {
            Log("[TRANSFORM] 背景 gires2/0xBD566902.tcp 读取失败\n");
        }

        if (ReadLooseRes("ui/gban.tcp", bytes) &&
            closeWas_.LoadFromMemory(r, bytes.data(), bytes.size()))
        {
            closeBtn_.InitFromSprite(r, &closeWas_);
            closeBtn_.OnClick = [this]() { Close(); };
            closeLoaded_ = true;
        }

        if (ReadLooseRes("gires4/经典红木/元件按钮/按钮.tcp", bytes) &&
            redWas_.LoadFromMemory(r, bytes.data(), bytes.size()))
        {
            takeBtn_.InitFromSprite(r, &redWas_);
            takeBtn_.OnClick = [this]() { TakeSelected(); };
            redLoaded_ = true;
        }

        desc_.SetRenderer(r);
        desc_.SetFont(12, false);
        desc_.SetWidth(127);
        desc_.SetLineSpacing(0);
        desc_.SetDefaultColor(0xFFFFFF);
        inited_ = true;
    }

    CenterOn(screenW, screenH);
    Layout();
    return true;
}

void TransformWindow::SetRole(RoleInfo* role)
{
    role_ = role;
    if (IsOpen()) Reload();
}

void TransformWindow::CenterOn(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    windowX = (screenW - kPanelW) / 2;
    windowY = (screenH - kPanelH) / 2;
    if (windowX < 0) windowX = 0;
    if (windowY < 0) windowY = 0;
    Layout();
}

void TransformWindow::Toggle(int screenW, int screenH)
{
    if (IsOpen())
    {
        Close();
        return;
    }
    CenterOn(screenW, screenH);
    Reload();
    Open();
    Activate();
}

void TransformWindow::Reload()
{
    cards_.clear();
    selected_ = -1;
    scroll_ = 0;
    cardLoaded_ = false;
    cardId_ = -1;
    desc_.SetText("");

    if (role_)
    {
        LuaValue* book = FindField(role_->data, "变身卡册");
        if (book && book->type == LuaValue::Type::Table && book->tab)
        {
            static const char* kTypes[] = { "强法", "抗性", "物理" };
            for (const char* type : kTypes)
            {
                LuaValue* arr = FindField(*book, type);
                if (!arr || arr->type != LuaValue::Type::Array || !arr->arr) continue;
                for (const LuaValue& raw : *arr->arr)
                {
                    if (raw.type != LuaValue::Type::Table) continue;
                    Card c;
                    c.type = type;
                    c.name = StrOf(raw, "名称");
                    c.count = NumOf(raw, "数量");
                    c.level = NumOf(raw, "等级");
                    c.affinity = NumOf(raw, "亲和");
                    c.kind = StrOf(raw, "种类");
                    c.raw = Clone(raw);
                    if (!c.name.empty() && c.count > 0) cards_.push_back(std::move(c));
                }
            }
        }
    }

    // lua 服务端会按 等级 排序；客户端收到的是已排序数组，这里同口径按等级升序。
    std::stable_sort(cards_.begin(), cards_.end(),
                     [](const Card& a, const Card& b) { return a.level < b.level; });
    if (!cards_.empty()) SelectCard(0);
    Layout();
    Log("[TRANSFORM] 刷新 卡片=%d\n", (int)cards_.size());
}

void TransformWindow::Layout()
{
    closeBtn_.SetBounds(windowX + kPanelW - 26, windowY + 1, 23, 23);
    takeBtn_.SetBounds(windowX + 234, windowY + 320, 86, 24);
}

void TransformWindow::SelectCard(int index)
{
    if (index < 0 || index >= (int)cards_.size()) return;
    selected_ = index;
    if (selected_ < scroll_) scroll_ = selected_;
    if (selected_ >= scroll_ + kRowsVisible) scroll_ = selected_ - kRowsVisible + 1;
    if (scroll_ < 0) scroll_ = 0;
    if (scroll_ > MaxScroll()) scroll_ = MaxScroll();

    const Card& c = cards_[index];
    desc_.SetText(BuildDesc(c));

    const int id = CardAssetId(c.name);
    if (id > 0 && id != cardId_)
    {
        char rel[64];
        std::snprintf(rel, sizeof rel, "card/%d.tcp", id);
        std::vector<uint8_t> bytes;
        cardLoaded_ = ReadLooseRes(rel, bytes) &&
                      cardWas_.LoadFromMemory(renderer_, bytes.data(), bytes.size());
        cardId_ = id;
        Log("[TRANSFORM] 卡片图 %s 载入=%d\n", rel, cardLoaded_ ? 1 : 0);
    }
    else if (id <= 0)
    {
        cardLoaded_ = false;
        cardId_ = -1;
    }
}

std::string TransformWindow::BuildDesc(const Card& c) const
{
    std::string out;
    out += "【功效】提升能力#r";
    out += "【等级】" + std::to_string(c.level) + "#r";
    out += "【亲和力】" + std::to_string(c.affinity) + "#r";
    out += "【种类】" + c.kind + "#r";

    static const char* kStatCn[] = { "气血", "法力", "攻击", "速度" };
    static const char* kStatKey[] = { "HP", "MP", "AP", "SP" };
    for (int i = 0; i < 4; ++i)
    {
        const LuaValue* v = FindField(c.raw, kStatKey[i]);
        if (!v || v->type != LuaValue::Type::Number) continue;
        out += "#Y" + std::string(kStatCn[i]) + "：" +
               (v->num > 0 ? "+" : "") + std::to_string(v->num) + "%#r";
    }

    static const char* kStrong[] = {
        "加强混乱", "加强封印", "加强昏睡", "加强毒伤害", "加强火", "加强风",
        "加强雷", "加强水", "加强鬼火", "加强遗忘", "加强三尸虫回血程度"
    };
    static const char* kResist[] = {
        "物理吸收", "抗火", "抗水", "抗雷", "抗风", "抗混乱", "抗昏睡", "抗封印",
        "抗中毒", "抗震慑", "抗鬼火", "抗遗忘", "抗三尸虫"
    };
    static const char* kPhys[] = {
        "连击次数", "连击率", "反震程度", "反震率", "反击率", "反击", "躲闪率",
        "狂暴几率", "致命几率", "忽视防御程度", "忽视防御几率"
    };
    const char* const* list = kStrong;
    int n = (int)(sizeof kStrong / sizeof kStrong[0]);
    if (c.type == "抗性") { list = kResist; n = (int)(sizeof kResist / sizeof kResist[0]); }
    else if (c.type == "物理") { list = kPhys; n = (int)(sizeof kPhys / sizeof kPhys[0]); }

    for (int i = 0; i < n; ++i)
    {
        const LuaValue* v = FindField(c.raw, list[i]);
        if (!v || v->type != LuaValue::Type::Number || v->num == 0) continue;
        out += "#G" + std::string(list[i]) + "：" +
               (v->num > 0 ? "+" : "") + std::to_string(v->num) + "%#r";
    }

    out += "#c30ecf8持续时间：360分钟#r";

    static const char* kWuxing[] = { "金", "木", "水", "火", "土" };
    for (const char* k : kWuxing)
    {
        const LuaValue* v = FindField(c.raw, k);
        if (!v || v->type != LuaValue::Type::Number || v->num == 0) continue;
        out += "#Y" + std::string(k) + "： " + std::to_string(v->num) + "%  ";
    }
    return out;
}

void TransformWindow::TakeSelected()
{
    if (!role_ || selected_ < 0 || selected_ >= (int)cards_.size())
        return;

    const long long rid = role_->DBNum("id");
    const int slot = ItemStore::FindFreeBagSlot(rid);
    if (slot <= 0)
    {
        if (OnToast) OnToast("#Y你身上的空位不足,清理空间后再来吧");
        Log("[TRANSFORM] 取出失败：背包无空位\n");
        return;
    }

    const Card& c = cards_[selected_];
    LuaValue data = Clone(c.raw);
    if (data.type != LuaValue::Type::Table) data = LuaValue::Tab();
    data.Set(U("名称"), LuaValue::Str(c.name));
    data.tab->erase(U("数量"));

    std::string err = ItemStore::AddItemAt(rid, c.name, 1, slot, data);
    if (!err.empty())
    {
        if (OnToast) OnToast("#R" + err);
        Log("[TRANSFORM] 取出失败 名称=%s 位置=%d 错误=%s\n",
            c.name.c_str(), slot, err.c_str());
        return;
    }

    // 卡册数量 -1；为 0 时从对应类型数组删除（lua 角色_取出卡片）
    LuaValue* book = FindField(role_->data, "变身卡册");
    bool changed = false;
    if (book)
    {
        LuaValue* arr = FindField(*book, c.type.c_str());
        if (arr && arr->type == LuaValue::Type::Array && arr->arr)
        {
            auto& a = *arr->arr;
            for (auto it = a.begin(); it != a.end(); ++it)
            {
                if (it->type != LuaValue::Type::Table) continue;
                if (StrOf(*it, "名称") != c.name) continue;
                long long count = NumOf(*it, "数量") - 1;
                LuaValue* cv = FindField(*it, "数量");
                if (cv && cv->type == LuaValue::Type::Number) cv->num = count;
                if (count <= 0) a.erase(it);
                changed = true;
                break;
            }
        }
    }

    std::string saveErr;
    if (changed && !RoleSaveData(*role_, &saveErr))
    {
        if (OnToast) OnToast("#R" + saveErr);
        Log("[TRANSFORM] 卡册落库失败：%s\n", saveErr.c_str());
    }

    Log("[TRANSFORM] 取出卡片 名称=%s 类型=%s 位置=%d 剩余=%lld\n",
        c.name.c_str(), c.type.c_str(), slot,
        (long long)cards_[selected_].count - 1);

    Reload();
    if (OnBagChanged) OnBagChanged();
    if (OnChanged) OnChanged();
    if (OnToast) OnToast("#Y已取出" + c.name + "变身卡");
}

void TransformWindow::Update()
{
    if (!IsOpen()) return;
    if (closeLoaded_) closeBtn_.Update();
    if (redLoaded_) takeBtn_.Update();
    desc_.Update(0.016f);
}

void TransformWindow::Render()
{
    if (!IsOpen() || !renderer_) return;

    if (panel_.GetWidth() > 0)
        panel_.Render(renderer_, windowX, windowY);
    else
    {
        UiDraw::Fill(renderer_, windowX, windowY, kPanelW, kPanelH, 35, 25, 18, 245);
        UiDraw::Frame(renderer_, windowX, windowY, kPanelW, kPanelH, 200, 170, 120);
    }

    // 卡片图 (197,60)
    if (cardLoaded_ && cardWas_.GetFrame(0))
        cardWas_.Render(renderer_, windowX + 197, windowY + 60);

    // 说明文本
    desc_.Draw(renderer_, windowX + 37, windowY + 54);

    DrawList();
    DrawBar();

    if (closeLoaded_) closeBtn_.Render();
    if (redLoaded_)
    {
        takeBtn_.Render();
        TextStyle st;
        st.size = 15;
        st.bold = true;
        st.align = TextAlign::Center;
        st.color = SDL_Color{ 187, 165, 75, 255 };
        const SDL_Rect& r = takeBtn_.GetRect();
        TextRender::Get().DrawIn("取出卡片", r, st);
    }
}

void TransformWindow::DrawList()
{
    for (int i = 0; i < kRowsVisible; ++i)
    {
        const int idx = scroll_ + i;
        if (idx < 0 || idx >= (int)cards_.size()) break;
        const int y = windowY + kListY + i * kRowH;
        const Card& c = cards_[idx];

        if (idx == selected_)
        {
            UiDraw::Fill(renderer_, windowX + kListX, y, kListW, kRowH, 45, 85, 140, 170);
            UiDraw::Frame(renderer_, windowX + kListX, y, kListW, kRowH, 120, 180, 240);
        }

        TextStyle st;
        st.size = 12;
        st.bold = false;
        st.align = TextAlign::Left;
        st.color = SDL_Color{ 255, 255, 255, 255 };
        TextRender::Get().Draw(c.type, windowX + kListX + 2, y + 2, st);
        TextRender::Get().Draw(FitText(c.name, 64),
                               windowX + kListX + 40, y + 2, st);
        TextRender::Get().Draw(std::to_string(c.count),
                               windowX + kListX + 105, y + 2, st);
    }
}

void TransformWindow::DrawBar()
{
    const int total = (int)cards_.size();
    const int barX = windowX + kListX + kListW + 4;
    if (total <= kRowsVisible)
    {
        UiDraw::Fill(renderer_, barX, windowY + kListY, 5, kListH, 40, 30, 22, 160);
        return;
    }
    const int barY = windowY + kListY;
    const int trackH = kListH;
    UiDraw::Fill(renderer_, barX, barY, 5, trackH, 40, 30, 22, 180);
    int thumbH = trackH * kRowsVisible / total;
    if (thumbH < 18) thumbH = 18;
    int thumbY = barY;
    const int maxScroll = total - kRowsVisible;
    if (maxScroll > 0) thumbY = barY + (trackH - thumbH) * scroll_ / maxScroll;
    UiDraw::Fill(renderer_, barX, thumbY, 5, thumbH, 200, 170, 120, 230);
    UiDraw::Frame(renderer_, barX, thumbY, 5, thumbH, 240, 220, 170);
}

int TransformWindow::MaxScroll() const
{
    return std::max(0, (int)cards_.size() - kRowsVisible);
}

int TransformWindow::RowAt(int mx, int my) const
{
    const int lx = mx - (windowX + kListX);
    const int ly = my - (windowY + kListY);
    if (lx < 0 || lx >= kListW || ly < 0 || ly >= kListH) return -1;
    const int idx = scroll_ + ly / kRowH;
    return (idx >= 0 && idx < (int)cards_.size()) ? idx : -1;
}

bool TransformWindow::HandleEvent(const SDL_Event& e)
{
    bool consumed = UIWindow::HandleEvent(e);
    if (!IsOpen() || !IsActive()) return consumed;

    int mx = 0, my = 0;
    if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP)
    {
        mx = e.button.x;
        my = e.button.y;
    }
    else if (e.type == SDL_MOUSEMOTION)
    {
        mx = e.motion.x;
        my = e.motion.y;
    }

    consumed |= closeLoaded_ && closeBtn_.HandleEventAt(e, mx, my);
    consumed |= redLoaded_ && takeBtn_.HandleEventAt(e, mx, my);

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
        if (row >= 0)
        {
            SelectCard(row);
            return true;
        }
    }
    return consumed;
}

bool TransformWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kPanelW &&
           my >= windowY && my < windowY + kPanelH;
}

bool TransformWindow::IsDragArea(int mx, int my) const
{
    if (!IsInWindow(mx, my)) return false;
    if (closeLoaded_ && closeBtn_.IsHovered()) return false;
    if (redLoaded_ && takeBtn_.IsHovered()) return false;
    if (RowAt(mx, my) >= 0) return false;
    return true;
}

void TransformWindow::OnMove()
{
    Layout();
}
