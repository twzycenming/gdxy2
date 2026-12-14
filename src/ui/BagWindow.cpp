#include "ui/BagWindow.h"

#include "ui/UiDraw.h"
#include "TextRender.h"
#include "utils.hpp"
#include "core/ItemLibrary.hpp"
#include "core/EquipCatalog.hpp"
#include "core/NeidanSkill.hpp"    // 召唤兽内丹 提示（lua 取描述：技能说明 + 技能等级）
#include "core/ShopLibrary.hpp"   // 银两颜色 / 千分位（与 lua 银两颜色 同口径）
#include "ui/ItemTip.h"           // 统一提示控件（印章 / 类别）
#include "war/BattleItems.h"
#include "ui/NoticeWindow.h"       // 公共提示弹窗（lua 窗口层:提示窗口）
#include "ui/MobileSafeArea.hpp"   // ui::IsMobileUI()：移动端点道具只选中、不"拿起"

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

// lua 装备网格 12 个格子的 (x, y, w, h)（1x1 的是隐藏格，仅占索引）
struct EqSlot { int x, y, w, h; bool hidden; };
const EqSlot kEqSlots[12] = {
    { 1,   1,   1,   1, true  },   // 1 披风
    { 4,   4,   40,  40, false },  // 2 帽子
    { 1,   1,   1,   1, true  },   // 3 面具
    { 64,  4,   40,  40, false },  // 4 项链
    { 125, 4,   65,  65, false },  // 5 武器
    { 4,   62,  100, 100, false }, // 6 衣服
    { 1,   1,   1,   1, true  },   // 7 戒指
    { 1,   1,   1,   1, true  },   // 8 戒指
    { 1,   1,   1,   1, true  },   // 9 挂件
    { 125, 97,  65,  65, false },  // 10 鞋子
    { 1,   1,   1,   1, true  },   // 11 腰带
    { 1,   1,   1,   1, true  },   // 12 护身符
};

const int kBagX = 15, kBagY = 238;     // 物品网格
const int kCellW = 50, kCellH = 50;
const int kBagCols = 6, kBagRows = 4;  // lua 创建格子(50,50,1,1,4,6) → 6 列 4 行

// ---- lua 富文本（#r 换行，#Y/#R/#G/#W/#B/#cRRGGBB 颜色）----
struct TextSeg
{
    std::string text;
    SDL_Color   color;
};

SDL_Color MarkupColor(char code)
{
    switch (code)
    {
    case 'G': return SDL_Color{  90, 240,  90, 255 };
    case 'Y': return SDL_Color{ 255, 230,  90, 255 };
    case 'R': return SDL_Color{ 255,  90,  90, 255 };
    case 'W': return SDL_Color{ 240, 230, 190, 255 };
    case 'B': return SDL_Color{ 120, 200, 255, 255 };
    case 'C': return SDL_Color{ 110, 235, 235, 255 };   // lua #C（青，物品说明里「【提示】」后那段）
    case 'K': return SDL_Color{  40,  30,  20, 255 };   // lua #K（黑，深底上基本不用）
    default:  return SDL_Color{ 240, 230, 190, 255 };
    }
}

// 把一行 lua 富文本拆成带颜色的片段；"##" 是转义出来的 #
void ParseSegments(const std::string& line, std::vector<TextSeg>& out)
{
    SDL_Color cur{ 240, 230, 190, 255 };
    std::string buf;
    for (size_t i = 0; i < line.size(); )
    {
        if (line[i] == '#' && i + 1 < line.size())
        {
            const char n = line[i + 1];
            if (n == '#')
            {
                buf += '#';
                i += 2;
                continue;
            }
            if (n == 'c' && i + 7 < line.size() + 0 && i + 7 <= line.size())
            {
                // #cRRGGBB
                bool hex = true;
                int r = 0, g = 0, b = 0;
                const char* p = line.c_str() + i + 2;
                if ((size_t)(p - line.c_str()) + 6 <= line.size())
                {
                    for (int k = 0; k < 6; ++k)
                    {
                        int v = -1;
                        char ch = p[k];
                        if (ch >= '0' && ch <= '9') v = ch - '0';
                        else if (ch >= 'a' && ch <= 'f') v = ch - 'a' + 10;
                        else if (ch >= 'A' && ch <= 'F') v = ch - 'A' + 10;
                        else { hex = false; break; }
                        if (k < 2)      r = r * 16 + v;
                        else if (k < 4) g = g * 16 + v;
                        else            b = b * 16 + v;
                    }
                }
                else
                {
                    hex = false;
                }
                if (hex)
                {
                    if (!buf.empty()) { out.push_back(TextSeg{ buf, cur }); buf.clear(); }
                    cur = SDL_Color{ (Uint8)r, (Uint8)g, (Uint8)b, 255 };
                    i += 8;
                    continue;
                }
            }
            if (strchr("GRYWBCK", n))
            {
                if (!buf.empty()) { out.push_back(TextSeg{ buf, cur }); buf.clear(); }
                cur = MarkupColor(n);
                i += 2;
                continue;
            }
        }
        buf += line[i];
        ++i;
    }
    if (!buf.empty()) out.push_back(TextSeg{ buf, cur });
}

// lua 数据库\装备属性_共用.lua 的 _整数范围：这些键按 %.0f 显示，其余按 %.1f%%
bool IsIntEquipAttr(const std::string& k)
{
    static const char* kIntAttrs[] = {
        "根骨","灵性","敏捷","力量","附加攻击","附加速度","附加气血","附加魔法",
        "基础攻击","每回合HP","每回合MP","速度","防御值","连击次数","反击次数",
        "抗毒伤害","尘埃落定","化血成碧","上善若水","灵犀一点","明珠有泪","美人迟暮","防御",
        "抗三尸虫","加强三尸虫"
    };
    for (const char* s : kIntAttrs)
        if (k == s) return true;
    return false;
}

double NumOf(const LuaValue& v)
{
    return v.isfloat ? v.fval : (double)v.num;
}

std::string NumStr(const LuaValue& v)
{
    char b[32];
    if (v.isfloat && v.fval != (double)(long long)v.fval)
        snprintf(b, sizeof b, "%.1f", v.fval);
    else
        snprintf(b, sizeof b, "%lld", (long long)NumOf(v));
    return b;
}

// 单条属性：整数键 %+.0f，其余 %+.1f%%（lua 物品:取描述）
std::string AttrLine(const std::string& key, const LuaValue& v, const std::string& color)
{
    char b[128];
    if (IsIntEquipAttr(key))
        snprintf(b, sizeof b, "%s%s %+.0f", color.c_str(), key.c_str(), NumOf(v));
    else
        snprintf(b, sizeof b, "%s%s %+.1f%%", color.c_str(), key.c_str(), NumOf(v));
    return b;
}

// lua 2-服务端\lua\对象\物品\物品.lua:418 物品:取描述() 的「装备」分支（普通装备，非仙器/神兵/配饰）
std::string BuildEquipDescText(const LuaValue& d)
{
    std::vector<std::string> t;

    if (d.Has("等级需求"))
    {
        const LuaValue& l = d["等级需求"];
        if (l.type == LuaValue::Type::Array && l.arr && !l.arr->empty())
        {
            if (l.arr->size() >= 2)
                t.push_back("#cFEFF72等级需求 " + NumStr((*l.arr)[1]) + "转" + NumStr((*l.arr)[0]));
            else
                t.push_back("#cFEFF72等级需求 " + NumStr((*l.arr)[0]));
        }
    }
    if (d.Has("属性要求"))
    {
        const LuaValue& l = d["属性要求"];
        if (l.type == LuaValue::Type::Array && l.arr && l.arr->size() >= 2)
            t.push_back("#cFEFF72" + (*l.arr)[0].AsStr() + "需求 " + NumStr((*l.arr)[1]));
    }
    if (d.Has("基本属性"))
    {
        const LuaValue& a = d["基本属性"];
        if (a.type == LuaValue::Type::Array && a.arr)
        {
            for (const LuaValue& pair : *a.arr)
            {
                if (pair.type != LuaValue::Type::Array || !pair.arr || pair.arr->size() < 2) continue;
                t.push_back(AttrLine((*pair.arr)[0].AsStr(), (*pair.arr)[1], "#cFEFF72"));
            }
        }
    }
    // 装备耐久 耐久/最大耐久（老存档没写 最大耐久 时用装备库耐久兜底）
    {
        long long dur = d.Has("耐久") ? (long long)NumOf(d["耐久"]) : 0LL;
        long long maxDur = d.Has("最大耐久") ? (long long)NumOf(d["最大耐久"]) : 0LL;
        if (maxDur <= 0 && d.Has("名称"))
        {
            if (const EquipInfo* ei = EquipCatalog::ByName(d["名称"].AsStr()))
                maxDur = ei->durability;
        }
        if (maxDur <= 0) maxDur = dur;
        char b[96];
        snprintf(b, sizeof b, "#cFEFF72装备耐久 %lld/%lld", dur, maxDur);
        t.push_back(b);
    }
    if (d.Has("禁止交易") && d["禁止交易"].AsBool())
        t.push_back("#R禁止交易");

    // 精炼属性 / 炼化属性 / 开光 / 炼器属性（存档里目前基本没有，按 lua 原样兜住）
    if (d.Has("精炼属性") && d["精炼属性"].type == LuaValue::Type::Array && d["精炼属性"].arr)
        for (const LuaValue& pair : *d["精炼属性"].arr)
            if (pair.type == LuaValue::Type::Array && pair.arr && pair.arr->size() >= 2)
                t.push_back(AttrLine((*pair.arr)[0].AsStr(), (*pair.arr)[1], "#C"));
    if (d.Has("炼化属性") && d["炼化属性"].type == LuaValue::Type::Array && d["炼化属性"].arr)
        for (const LuaValue& pair : *d["炼化属性"].arr)
            if (pair.type == LuaValue::Type::Array && pair.arr && pair.arr->size() >= 2)
                t.push_back(AttrLine((*pair.arr)[0].AsStr(), (*pair.arr)[1], "#G"));
    if (d.Has("开光"))
    {
        char b[96];
        snprintf(b, sizeof b, "#r#cFEFF72【炼器】#C开光次数%lld", (long long)NumOf(d["开光"]));
        t.push_back(b);
    }
    if (d.Has("炼器属性") && d["炼器属性"].type == LuaValue::Type::Array && d["炼器属性"].arr)
    {
        t.push_back("#cA39BB2【炼器属性】");
        for (const LuaValue& pair : *d["炼器属性"].arr)
            if (pair.type == LuaValue::Type::Array && pair.arr && pair.arr->size() >= 2)
                t.push_back(AttrLine((*pair.arr)[0].AsStr(), (*pair.arr)[1], "#G"));
    }
    // lua 没写 制作人 时补「系统制造」再显示
    t.push_back("#R制作人 " + (d.Has("制作人") ? d["制作人"].AsStr() : std::string("系统制造")));

    std::string out;
    for (size_t i = 0; i < t.size(); ++i)
    {
        if (i) out += "\n";
        out += t[i];
    }
    return out;
}

// 按像素宽度折行（UTF-8 逐字），返回每行的片段列表
//   一行里会夹多个颜色段（例「【提示】#C直接使用此内丹…」），
//   宽度必须按整行累计（已落盘的段 + 当前段）；只看当前段会把整行撑出提示框。
void WrapLine(const std::vector<TextSeg>& segs, int size, int maxW,
              std::vector<std::vector<TextSeg>>& out)
{
    std::vector<TextSeg> curLine;
    std::string curStr;
    SDL_Color curColor = segs.empty() ? SDL_Color{ 240, 230, 190, 255 } : segs[0].color;
    int lineW = 0;                       // 当前行已占宽度（含 curStr）

    for (auto& s : segs)
    {
        for (size_t i = 0; i < s.text.size(); )
        {
            size_t n = 1;
            unsigned char c = (unsigned char)s.text[i];
            if (c >= 0xF0) n = 4;
            else if (c >= 0xE0) n = 3;
            else if (c >= 0xC0) n = 2;
            if (i + n > s.text.size()) n = 1;
            const std::string word = s.text.substr(i, n);
            i += n;

            const int wWord = TextRender::Get().Width(word, size, false);
            if (lineW + wWord > maxW && lineW > 0)
            {
                if (!curStr.empty()) curLine.push_back(TextSeg{ curStr, curColor });
                curStr.clear();
                out.push_back(curLine);
                curLine.clear();
                lineW = 0;
            }
            if (curStr.empty()) curColor = s.color;
            curStr += word;
            lineW += wWord;
        }
        // 片段结束：颜色变了就先落盘（同一行继续，宽度不清零）
        if (!curStr.empty())
        {
            curLine.push_back(TextSeg{ curStr, curColor });
            curStr.clear();
            curColor = s.color;
        }
    }
    if (!curStr.empty()) curLine.push_back(TextSeg{ curStr, curColor });
    if (!curLine.empty()) out.push_back(curLine);
}

} // namespace

BagWindow::BagWindow()
{
    cellSlot_.fill(-1);
}

BagWindow::~BagWindow()
{
    ClearIcons();
    closeBtn_.reset();
    cashBtn_.reset();
    panelWas_.Destroy();
    closeWas_.Destroy();
    cashWas_.Destroy();
    selWas_.Destroy();
    tipWas_.Destroy();
    selTex_ = nullptr;
}

void BagWindow::ClearIcons()
{
    for (auto& kv : icons_)
    {
        if (kv.second) kv.second->Release();
    }
    icons_.clear();
    iconMissing_.clear();
}

SDL_Texture* BagWindow::IconTexture(int itemId)
{
    if (itemId <= 0 || !renderer) return nullptr;

    auto it = icons_.find(itemId);
    if (it != icons_.end())
        return it->second ? it->second->AcquireTexture(renderer) : nullptr;
    if (iconMissing_.count(itemId))
        return nullptr;

    const std::string rel = ItemIconRelPath(itemId);
    Image* img = Image::CreateFromFile(ResDataPathGbk(rel.c_str()).c_str());
    if (!img)
    {
        iconMissing_[itemId] = true;
        Log("[BAG] 图标缺失: %s\n", rel.c_str());
        return nullptr;
    }
    icons_[itemId] = img;      // 缓存里持有一份引用
    return img->AcquireTexture(renderer);
}

bool BagWindow::Init(SDL_Renderer* r, const RoleInfo* role, int screenW, int screenH)
{
    renderer = r;
    role_    = role;
    screenW_ = screenW;
    screenH_ = screenH;
    if ((screenW_ <= 0 || screenH_ <= 0) && renderer)
        SDL_GetRendererOutputSize(renderer, &screenW_, &screenH_);

    // 背景 gires2/0x83084DEB.tcp（lua 道具:置精灵）
    std::vector<uint8_t> bytes;
    if (ReadLooseRes("gires2/0x83084DEB.tcp", bytes))
        panelWas_.LoadFromMemory(renderer, bytes.data(), bytes.size());
    const WasFrame* pf = panelWas_.GetFrame(0);
    panelTex_  = pf ? pf->tex : nullptr;
    panelTexW_ = panelWas_.GetWidth();
    panelTexH_ = panelWas_.GetHeight();
    Log("[BAG] 背景 0x83084DEB 帧数=%d 每组帧=%d 帧0=%dx%d\n",
        panelWas_.GetTotalFrames(), panelWas_.GetFrameCount(),
        pf ? pf->width : -1, pf ? pf->height : -1);
    if (panelTex_ && (panelTexW_ != kPanelW || panelTexH_ != kPanelH))
        Log("[BAG] 背景实际尺寸 %dx%d（lua 窗口逻辑尺寸 %dx%d）\n",
            panelTexW_, panelTexH_, kPanelW, kPanelH);

    // 关闭按钮：lua 道具窗用 创建关闭按钮() → gires4/经典红木/窗口底图/关闭按钮.tcp（23x23，3 帧）
    if (ReadLooseRes("gires4/经典红木/窗口底图/关闭按钮.tcp", bytes) &&
        closeWas_.LoadFromMemory(renderer, bytes.data(), bytes.size()))
    {
        closeBtn_ = std::make_unique<WasButton>();
        closeBtn_->InitFromSprite(renderer, &closeWas_);
        closeBtn_->OnClick = [this]() { Close(); };
    }

    // 现金/师贡：lua 创建我的多选按钮5('现金按钮',16,205,'现金','师贡',44)
    //   素材 gires4/经典红木/元件按钮/小按钮.tcp（3 帧，拉伸宽 44、高度取素材 23）
    cashBtn_.reset(new MultiSelectButton());
    if (cashBtn_->Init(renderer, MultiSelectButton::Style::SmallToggle,
                       "gires4/经典红木/元件按钮/小按钮.tcp", "现金", "师贡", 44, 0))
    {
        cashBtn_->OnToggle = [this](bool on) {
            showShiGong_ = on;
            Log("[BAG] 现金/师贡 切换 → %s\n", showShiGong_ ? "师贡" : "银子");
        };
    }
    else
    {
        cashBtn_.reset();
        Log("[BAG] 现金按钮素材缺失：小按钮.tcp\n");
    }

    // 解锁按钮：lua 创建按钮('解锁按钮',170,207) + 设置按钮精灵('解锁按钮.tcp')
    //   素材原生 19x20，C++ 不缩放
    unlockBtn_.reset(new MultiSelectButton());
    if (unlockBtn_->Init(renderer, MultiSelectButton::Style::Button,
                         "gires4/经典红木/元件按钮/解锁按钮.tcp"))
    {
        unlockBtn_->OnClick = [this]() {
            ShowToast("账号解锁功能尚未移植");
            Log("[BAG] 点击 解锁 按钮（lua: 角色_申请解锁，本工程未接入账号系统）\n");
        };
    }
    else
    {
        unlockBtn_.reset();
        Log("[BAG] 解锁按钮素材缺失：解锁按钮.tcp\n");
    }

    // 四个红木小按钮：lua 创建红木小按钮(name,x,y,txt,50)
    //   素材 小按钮.tcp 3 帧，拉伸 50x17，文字 F13 色(187,165,75)
    auto makeSmall = [&](std::unique_ptr<MultiSelectButton>& b,
                         const char* label, int x, int y) {
        b.reset(new MultiSelectButton());
        if (!b->Init(renderer, MultiSelectButton::Style::SmallButton,
                     "gires4/经典红木/元件按钮/小按钮.tcp", label, "", 50, 17))
        {
            b.reset();
            Log("[BAG] 红木小按钮素材缺失：小按钮.tcp\n");
            return;
        }
        b->SetBounds(windowX + x, windowY + y, 50, 17);
    };
    makeSmall(useBtn_,  "使用", 227, 168);
    makeSmall(sortBtn_, "整理", 292, 168);
    makeSmall(dropBtn_, "丢弃", 227, 187);
    makeSmall(stallBtn_, "摆摊", 292, 187);

    if (useBtn_)
    {
        useBtn_->OnClick = [this]() {
            if (selected_ < 0 || selected_ >= (int)slots_.size()) return;
            const InvSlot& s = slots_[selected_];
            Log("[BAG] 使用按钮 选中格%d id=%d %s x%d\n",
                selected_ + 1, s.itemId, s.name.c_str(), s.count);
            if (EquipCatalog::ByName(s.name) != nullptr)
            {
                if (OnEquipItem) OnEquipItem(s.pos);
            }
            else if (OnUseSlot)
            {
                OnUseSlot(selected_);
            }
        };
    }
    if (sortBtn_)
    {
        sortBtn_->OnClick = [this]() {
            SortBag();
        };
    }
    if (dropBtn_)
    {
        dropBtn_->OnClick = [this]() {
            if (selected_ < 0 || selected_ >= (int)slots_.size()) return;
            const InvSlot& s = slots_[selected_];
            const std::string name = s.name.empty() ? "物品" : s.name;
            Log("[BAG] 丢弃按钮 选中格%d id=%d %s x%d nid=%s\n",
                selected_ + 1, s.itemId, name.c_str(), s.count, s.nid.c_str());
            if (OnRequestDrop) OnRequestDrop(selected_, name, s.nid);
            // lua 道具.lua:285-293：m:丢弃() 之后立刻 道具网格.当前选中=nil、选中道具=nil
            // 确认框异步等待时选中态已清空；取消后不会保留上一次的选择。
            selected_ = -1;
            dragNid_.clear();
            dragSlot_ = -1;
            dragCell_ = -1;
            dragPos_  = 0;
        };
    }
    if (stallBtn_)
    {
        stallBtn_->OnClick = [this]() {
            ShowToast("摆摊功能尚未移植");
            Log("[BAG] 点击 摆摊 按钮（lua: 角色_摆摊出摊，本工程未接入）\n");
        };
    }

    // 右侧 4 个竖排物品栏标签：lua 创建单选按钮('物品栏'..i,323,238+i*52-52)
    //   素材 gires2/0x56F796BC.tcp，4 帧 15x49；帧1常态 帧2选中/按下 帧3经过
    tabBtn_.clear();
    for (int i = 0; i < 4; ++i)
    {
        std::unique_ptr<MultiSelectButton> tab(new MultiSelectButton());
        if (!tab->Init(renderer, MultiSelectButton::Style::Tab, "gires2/0x56F796BC.tcp"))
        {
            Log("[BAG] 物品栏标签素材缺失：gires2/0x56F796BC.tcp\n");
            continue;
        }
        tab->SetBounds(windowX + 323, windowY + 238 + i * 52, 0, 0);
        tab->OnToggle = [this, i](bool on) {
            // lua 是单选按钮：再点当前页也不允许取消选中
            if (!on) {
                if (i >= 0 && i < (int)tabBtn_.size() && tabBtn_[i])
                    tabBtn_[i]->SetSelected(true, false);
                return;
            }
            tabPage_ = i + 1;
            for (int k = 0; k < (int)tabBtn_.size(); ++k)
                if (k != i && tabBtn_[k]) tabBtn_[k]->SetSelected(false, false);
            // lua 自定义.lua:置页面 只改 当前页/数据/当前选中，**不清 鼠标层.附加**：
            // 拿着物品切页后物品仍在手上（m.I 是绝对位置），可以直接放到新页的格子里。
            selected_ = -1;
            Log("[BAG] 切换物品栏 %d（每页 24 格，共 %d 页） 手上物品=%s\n",
                tabPage_, PageCount(), dragNid_.empty() ? "(无)" : dragNid_.c_str());
            Refresh();
        };
        tabBtn_.push_back(std::move(tab));
    }
    if (!tabBtn_.empty()) tabBtn_[0]->SetSelected(true, false);

    // lua 拿起物品时的选中框
    if (ReadLooseRes("gires2/dialog/selectframe.tcp", bytes) &&
        selWas_.LoadFromMemory(renderer, bytes.data(), bytes.size()))
    {
        const WasFrame* sf = selWas_.GetFrame(0);
        selTex_ = sf ? sf->tex : nullptr;
        selW_   = selWas_.GetWidth();
        selH_   = selWas_.GetHeight();
        Log("[BAG] 选中框 selectframe=%dx%d 纹理=%d\n", selW_, selH_, selTex_ ? 1 : 0);
    }

    // lua 物品提示底框：gires4/经典红木/元件按钮/透明框_2.tcp（提示控件 310 宽拉伸）
    if (ReadLooseRes("gires4/经典红木/元件按钮/透明框_2.tcp", bytes) &&
        tipWas_.LoadFromMemory(renderer, bytes.data(), bytes.size()))
        Log("[BAG] 物品提示底框 透明框_2 帧0=%dx%d\n",
            tipWas_.GetFrame(0) ? tipWas_.GetFrame(0)->width : -1,
            tipWas_.GetFrame(0) ? tipWas_.GetFrame(0)->height : -1);

    // lua: 道具:置坐标(10, (引擎.高度 - 500) // 2)
    windowX = 10;
    windowY = std::max(4, (screenH_ - 500) / 2);
    Layout();

    Log("[BAG] 背景=%dx%d 纹理=%d 关闭=%d 现金按钮=%d\n",
        panelTexW_, panelTexH_, panelTex_ ? 1 : 0,
        closeBtn_ ? 1 : 0, cashBtn_ ? 1 : 0);
    Log("[BAG] 数据表: 物品库 %d 条 / 神兵库 %d 件（lua 物品库.lua、神兵库.lua 直出）\n",
        ItemCount(), EquipCount());

    Refresh();
    Open();
    return panelTex_ != nullptr;
}

void BagWindow::Layout()
{
    if (closeBtn_) closeBtn_->SetPosition(windowX + kPanelW - 26, windowY + 2);
    if (cashBtn_)  cashBtn_->SetBounds(windowX + 16, windowY + 205, 44, 23);
    if (unlockBtn_) unlockBtn_->SetBounds(windowX + 170, windowY + 207, 0, 0);
    if (useBtn_)    useBtn_->SetBounds(windowX + 227, windowY + 168, 50, 17);
    if (sortBtn_)   sortBtn_->SetBounds(windowX + 292, windowY + 168, 50, 17);
    if (dropBtn_)   dropBtn_->SetBounds(windowX + 227, windowY + 187, 50, 17);
    if (stallBtn_)  stallBtn_->SetBounds(windowX + 292, windowY + 187, 50, 17);
    for (int i = 0; i < (int)tabBtn_.size(); ++i)
        if (tabBtn_[i])
        {
            tabBtn_[i]->SetBounds(windowX + 323, windowY + 238 + i * 52, 0, 0);
            tabBtn_[i]->SetVisible(i < PageCount());
        }
}

void BagWindow::Refresh()
{
    moneyLogged_ = false;
    const int pages = PageCount();
    if (tabPage_ < 1) tabPage_ = 1;
    if (tabPage_ > pages) tabPage_ = pages;

    // 背包以 sqlite「物品」表为准（lua 服务端 物品_初始化 同一口径）；
    // 读不到库时退回内存里的 Inventory
    if (role_)
    {
        const long long rid = (long long)role_->DBNum("id");
        if (rid > 0)
        {
            Inventory::Get().SetRole(rid);
            Inventory::Get().SetMaxSlots(24 * pages);
            Inventory::Get().ReloadFromDb();
        }
    }

    slots_ = Inventory::Get().Slots();
    RebuildCellMap();          // 固定 24 格：按「位置」落格，不按数组顺序压缩
    attrCache_.clear();      // 装备数据可能刚被穿脱/强化过，提示文本重新取
    RefreshEquips();

    const Inventory& inv = Inventory::Get();
    Log("[BAG] 刷新背包 格子=%d/%d(转生页=%d) 空位=%d\n",
        (int)slots_.size(), inv.MaxBagSlots(), pages, inv.EmptySlotCount());
    for (size_t i = 0; i < slots_.size(); ++i)
    {
        const ItemDef* id = ItemById(slots_[i].itemId);
        const BattleItemDef* d = BattleItemById(slots_[i].itemId);
        Log("[BAG]   格%d(pos=%d) id=%d %s x%d (叠加上限=%d) nid=%s\n",
            CellOfSlot((int)i) + 1, slots_[i].pos, slots_[i].itemId,
            id ? id->name : (d ? d->name : "(未知物品)"), slots_[i].count,
            id ? id->stack : 1, slots_[i].nid.c_str());
    }
    Log("[BAG] 装备 %d 件（物品表 位置&256）\n", (int)equips_.size());
    for (const DbItem& e : equips_)
        Log("[BAG]   装备 部位=%d %s x%d\n", e.pos & ~ItemStore::kEquipFlag, e.name.c_str(), e.count);
}

void BagWindow::RefreshEquips()
{
    equips_.clear();
    if (!role_) return;
    const long long rid = (long long)role_->DBNum("id");
    if (rid <= 0) return;
    if (!ItemStore::LoadEquips(rid, equips_))
        Log("[BAG] 读装备失败: %s\n", ItemStore::LastError().c_str());
}

bool BagWindow::DropSlotByNid(const std::string& nid)
{
    if (nid.empty()) return false;
    for (int i = 0; i < (int)slots_.size(); ++i)
    {
        if (slots_[i].nid != nid) continue;
        const int count = slots_[i].count;
        const std::string name = slots_[i].name;
        const int cell = CellOfSlot(i);
        // lua 物品:丢弃() 不传数量 → 整堆删除（服务端 物品:丢弃 → 物品:删除）
        const bool ok = Inventory::Get().TakeAt(i, count);
        if (!ok)
        {
            Log("[BAG] 丢弃失败 格%d %s nid=%s: %s\n",
                cell + 1, name.c_str(), nid.c_str(), ItemStore::LastError().c_str());
            ShowToast("丢弃失败");
            return false;
        }
        selected_ = -1;
        Refresh();
        Log("[BAG] 丢弃成功 格%d %s x%d nid=%s（整堆删除）\n",
            cell + 1, name.c_str(), count, nid.c_str());
        return true;
    }
    ShowToast("物品已不存在");
    Log("[BAG] 丢弃失败：背包里找不到 nid=%s\n", nid.c_str());
    return false;
}

int BagWindow::CellAt(int mx, int my) const
{
    int lx = mx - (windowX + kBagX);
    int ly = my - (windowY + kBagY);
    if (lx < 0 || ly < 0) return -1;
    int col = lx / kCellW, row = ly / kCellH;
    if (col >= kBagCols || row >= kBagRows) return -1;
    return row * kBagCols + col;
}

int BagWindow::SlotAt(int mx, int my) const
{
    const int cell = CellAt(mx, my);
    if (cell < 0) return -1;
    return cellSlot_[cell];
}

int BagWindow::PageCount() const
{
    if (!role_) return 1;
    long long reborn = role_->DBNum("转生");
    const long long dataReborn = role_->DataNumDefault("转生", 0);
    if (dataReborn > reborn) reborn = dataReborn;
    if (reborn < 0) reborn = 0;
    if (reborn > 3) reborn = 3;
    return (int)reborn + 1;
}

int BagWindow::CellOfSlot(int slot) const
{
    if (slot < 0) return -1;
    for (int cell = 0; cell < kBagCols * kBagRows; ++cell)
        if (cellSlot_[cell] == slot) return cell;
    return -1;
}

// lua 道具网格是固定 24 格：物品在「位置」对应的格子里，不在数组顺序里。
// C++ Inventory 仍是紧凑数组，所以这里把 位置 映射回固定 UI 格；空格保留，
// 换格后不重排其它物品。tabPage_ 决定当前页的 24 个位置。
void BagWindow::RebuildCellMap()
{
    cellSlot_.fill(-1);

    bool used[24] = {};
    const int pageBase = (tabPage_ - 1) * 24;
    for (int i = 0; i < (int)slots_.size(); ++i)
    {
        int pos = slots_[i].pos;
        int cell = -1;
        if (pos >= pageBase + 1 && pos <= pageBase + 24)
            cell = pos - pageBase - 1;
        if (cell < 0)
            continue;   // 其它页/装备/仓库行不在当前页显示

        if (used[cell])
        {
            // 同一位置出现两行（坏档）时退回第一个空格
            cell = -1;
            for (int c = 0; c < 24; ++c)
                if (!used[c]) { cell = c; break; }
        }
        if (cell >= 0)
        {
            used[cell] = true;
            cellSlot_[cell] = i;
        }
    }

    if (selected_ >= (int)slots_.size()) selected_ = -1;
    // 拿起的物品按 nid 重新定位（切页 / 刷新后 slots_ 下标会变，但物品本身还在）
    SyncDragSlot();

    // 换格/刷新后旧的 hover 下标可能指向另一件物品，等下一次鼠标移动重算
    hoverSlot_ = -1;
    hoverEquip_ = -1;
}

int BagWindow::FindSlotByNid(const std::string& nid) const
{
    if (nid.empty()) return -1;
    for (int i = 0; i < (int)slots_.size(); ++i)
        if (slots_[i].nid == nid) return i;
    return -1;
}

// lua 鼠标层.附加 的对象带着 m.I（绝对位置）和 m.B/m.i（所属数据表与格号），
// 切页只换数据表，物品对象本身不销毁。C++ 用 nid 当这个稳定标识。
void BagWindow::SyncDragSlot()
{
    if (dragNid_.empty())
    {
        dragSlot_ = -1;
        dragCell_ = -1;
        dragPos_  = 0;
        return;
    }
    const int s = FindSlotByNid(dragNid_);
    if (s < 0)
    {
        // 物品已不在背包（被别人拿走/丢弃成功），拿起状态自然失效
        dragNid_.clear();
        dragSlot_ = -1;
        dragCell_ = -1;
        dragPos_  = 0;
        return;
    }
    dragSlot_ = s;
    dragPos_  = slots_[s].pos;
    dragCell_ = CellOfSlot(s);   // 物品不在当前页时为 -1，这是正常的
}

// lua 服务端 对象\角色\物品.lua:744 角色_物品整理：
//   取当前页全部物品 → 按 id 升序 → 依次放回 1..N，空格压掉。
// C++ 的 slots_ 仍是按位置排序的紧凑数组，所以直接按 itemId 排序后
// 把 nid 顺序交给 ItemStore 事务更新「位置」。
bool BagWindow::SortBag()
{
    selected_ = -1;
    dragNid_.clear();
    dragSlot_ = -1;
    dragCell_ = -1;
    dragPos_  = 0;
    suppressPick_ = false;

    const int startPos = (tabPage_ - 1) * 24 + 1;
    const int endPos   = startPos + 23;
    std::vector<InvSlot> pageItems;
    for (const InvSlot& s : slots_)
        if (s.pos >= startPos && s.pos <= endPos)
            pageItems.push_back(s);

    if (pageItems.empty()) return true;

    std::stable_sort(pageItems.begin(), pageItems.end(),
        [](const InvSlot& a, const InvSlot& b) { return a.itemId < b.itemId; });

    std::vector<std::string> nids;
    nids.reserve(pageItems.size());
    for (const InvSlot& s : pageItems)
        nids.push_back(s.nid);

    if (!ItemStore::SortBag(nids, startPos))
    {
        ShowToast("整理失败");
        Log("[BAG] 整理失败: %s\n", ItemStore::LastError().c_str());
        return false;
    }

    Refresh();
    Log("[BAG] 整理第%d页完成：按物品 id 升序，位置=%d..%d\n",
        tabPage_, startPos, startPos + (int)nids.size() - 1);
    return true;
}

int BagWindow::EquipSlotAt(int mx, int my) const
{
    // lua 装备网格 @ (11,33)，格坐标见 kEqSlots（hidden 的 1x1 格不接鼠标）
    const int lx = mx - (windowX + 11);
    const int ly = my - (windowY + 33);
    for (int i = 0; i < 12; ++i)
    {
        const EqSlot& s = kEqSlots[i];
        if (s.hidden) continue;
        if (lx >= s.x && lx < s.x + s.w && ly >= s.y && ly < s.y + s.h)
            return i + 1;
    }
    return -1;
}

// 自检：把提示框挂到装备位（part 1..12），坐标取该部位格子中心
void BagWindow::DebugHoverEquip(int part)
{
    if (part < 1 || part > 12) return;
    const EqSlot& s = kEqSlots[part - 1];
    if (s.hidden) return;
    hoverEquip_ = part;
    hoverSlot_  = -1;
    hoverX_ = windowX + 11 + s.x + s.w / 2;
    hoverY_ = windowY + 33 + s.y + s.h / 2;
    debugHoverHold_ = true;
    Log("[BAG] 自检悬停 装备位%d %s @ %d,%d\n", part, s.hidden ? "(隐藏)" : "", hoverX_, hoverY_);
}

bool BagWindow::IsInWindow(int mx, int my) const
{
    return mx >= windowX && mx < windowX + kPanelW &&
           my >= windowY && my < windowY + kPanelH;
}

bool BagWindow::IsDragArea(int mx, int my) const
{
    // 顶部 24px 空白带可拖动
    return IsInWindow(mx, my) && my < windowY + 24;
}

// 指针层：悬停在可点的物品格 / 装备格上 → 调用方切手指形状 c.tca
bool BagWindow::HoverItemAt(int mx, int my) const
{
    if (!IsOpen()) return false;
    if (!IsInWindow(mx, my)) return false;
    if (SlotAt(mx, my) >= 0) return true;
    if (EquipSlotAt(mx, my) > 0) return true;
    return false;
}

// 战斗模式开关（lua 窗口层:打开战斗道具 / 道具.lua:480）
void BagWindow::SetBattleMode(bool on)
{
    if (battleMode_ == on) return;
    battleMode_ = on;
    selected_ = -1;
    Log("[BAG] 战斗道具模式 = %s\n", on ? "ON（只能选战斗可用道具）" : "OFF（普通背包）");
}

// 战斗选药：lua 道具.lua:218-230 ——
//   右键弹起：__rol.是否战斗 → not m.战斗是否可用 就 return（不关窗、不选）；
//   可用则 道具:置可见(false) + 鼠标层:道具形状() + coroutine.resume(co, m.I)
//   resume 出来的 m.I 就是道具 id，再交给战斗流程去点目标。
void BagWindow::BattlePick(int slotIndex)
{
    if (slotIndex < 0 || slotIndex >= (int)slots_.size()) return;
    const InvSlot& s = slots_[slotIndex];
    const BattleItemDef* d = BattleItemById(s.itemId);
    if (!d || !d->battle)
    {
        ShowToast("该物品战斗时不能使用。");
        Log("[BAG] 战斗选药 格%d id=%d：战斗是否可用=false，忽略\n", slotIndex + 1, s.itemId);
        return;
    }
    if (d->kind == 0 || d->custom)
    {
        // 战斗可用但没有可直接执行的效果（复活/解状态等专属脚本还没移植）
        ShowToast(std::string(d->name ? d->name : "该道具") + " 的战斗效果尚未移植。");
        Log("[BAG] 战斗选药 格%d id=%d %s：kind=%d custom=%d，效果未移植\n",
            slotIndex + 1, s.itemId, d->name ? d->name : "?", d->kind, (int)d->custom);
        return;
    }
    Log("[BAG] 战斗选药 格%d id=%d %s x%d 对象=%s%s%s → 交给战斗选目标\n",
        slotIndex + 1, s.itemId, d->name ? d->name : "?", s.count,
        d->hero ? "人物" : "", d->summon ? "召唤" : "",
        (!d->hero && !d->summon) ? "任意" : "");
    if (OnBattlePick) OnBattlePick(s.itemId);
}

bool BagWindow::HandleEvent(const SDL_Event& e)
{
    // ---- 战斗中的"战斗道具"面板（lua 道具.lua 是否可见=false 的那一套）----
    //   只认"点在 6x4 物品格上"= 选药；装备格（穿上/脱下）、Shift 拆分、拿取拖动全部不响应。
    if (IsOpen() && battleMode_)
    {
        if (e.type == SDL_MOUSEBUTTONDOWN &&
            (e.button.button == SDL_BUTTON_LEFT || e.button.button == SDL_BUTTON_RIGHT))
        {
            const int idx = SlotAt(e.button.x, e.button.y);
            if (idx >= 0 && idx < (int)slots_.size() && slots_[idx].count > 0)
            {
                selected_ = idx;
                BattlePick(idx);
                return true;
            }
            if (e.button.button == SDL_BUTTON_LEFT && IsInWindow(e.button.x, e.button.y))
                return true;                      // 窗口内空白：吃掉，别落到战斗菜单/地图
            // 右键空白：交回基类 → 右键关窗（和 lua 道具窗同一口径）
        }

        bool base = UIWindow::HandleEvent(e);
        if (e.type == SDL_MOUSEMOTION)
        {
            hoverX_ = e.motion.x;
            hoverY_ = e.motion.y;
            if (!debugHoverHold_)
            {
                int idx = SlotAt(hoverX_, hoverY_);
                if (idx >= (int)slots_.size()) idx = -1;
                hoverSlot_ = idx;
                hoverEquip_ = (idx < 0) ? EquipSlotAt(hoverX_, hoverY_) : -1;
            }
            Layout();                             // 悬停高亮 + 提示框定位
            return true;
        }
        if (e.type == SDL_MOUSEBUTTONUP) Layout();
        return base;
    }

    // lua 鼠标层:消息事件（鼠标层.lua:58-67）：手上拿着道具时按右键 =
    //   附加:返回() + 附加 = nil，并把这次右键吃掉（不关窗、不触发使用/穿上）。
    //   以前这里没有这条分支，拿起道具后右键会直接变成"使用物品"，也取消不掉拿取。
    if (IsOpen() && !dragNid_.empty() &&
        (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) &&
        e.button.button == SDL_BUTTON_RIGHT)
    {
        if (e.type == SDL_MOUSEBUTTONUP)
        {
            Log("[BAG] 右键取消拿起 位%d %s（lua 鼠标层.附加:返回 + 附加=nil）\n",
                dragPos_,
                (dragSlot_ >= 0 && dragSlot_ < (int)slots_.size()) ? slots_[dragSlot_].name.c_str() : "?");
            dragNid_.clear();
            dragSlot_ = -1;
            dragCell_ = -1;
            dragPos_  = 0;
            suppressPick_ = false;
            Layout();
        }
        return true;      // 按下也要吃掉：拿着东西时右键不该去"使用/穿装备/关窗"
    }

    // lua 口径（道具网格:右键弹起）：鼠标在道具图标上右键 = 使用物品，
    // 不能走窗口基类的"右键关窗"。所以右键必须先在这里判，命中图标就吃掉。
    if (IsOpen() && e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_RIGHT)
    {
        // ① 装备位右键 = 脱下（lua 装备网格:右键弹起 → 角色_脱下装备）
        const int eqPart = EquipSlotAt(e.button.x, e.button.y);
        if (eqPart > 0)
        {
            for (const DbItem& eq : equips_)
            {
                if ((eq.pos & ~ItemStore::kEquipFlag) == eqPart)
                {
                    Log("[BAG] 右键 装备位%d %s → 脱下\n", eqPart, eq.name.c_str());
                    if (OnUnequipSlot) OnUnequipSlot(eqPart);
                    return true;
                }
            }
            return true;   // 空装备位：吃掉，不关窗
        }

        // ② 背包格子右键：装备=穿上，其它=使用
        int idx = SlotAt(e.button.x, e.button.y);
        if (idx >= 0 && idx < (int)slots_.size() && slots_[idx].count > 0)
        {
            selected_ = idx;
            const bool isEquip = EquipCatalog::ByName(slots_[idx].name) != nullptr;
            Log("[BAG] 右键 格%d id=%d %s x%d → %s\n", idx + 1, slots_[idx].itemId,
                slots_[idx].name.empty() ? (ItemById(slots_[idx].itemId) ? ItemById(slots_[idx].itemId)->name : "?")
                                         : slots_[idx].name.c_str(),
                slots_[idx].count, isEquip ? "穿上装备" : "使用物品");
            if (isEquip)
            {
                if (OnEquipItem) OnEquipItem(slots_[idx].pos);
            }
            else if (OnUseSlot)
            {
                OnUseSlot(idx);
            }
            return true;
        }
        // 不在图标上：交回基类 → 右键关窗（和 lua 窗口一致）
        return UIWindow::HandleEvent(e);
    }

    bool consumed = UIWindow::HandleEvent(e);
    if (!IsOpen()) return consumed;

    if (closeBtn_) consumed |= closeBtn_->HandleEvent(e);
    if (cashBtn_ || unlockBtn_ || useBtn_ || sortBtn_ || dropBtn_ || stallBtn_ || !tabBtn_.empty())
    {
        int mx = -1, my = -1;
        if (e.type == SDL_MOUSEMOTION)       { mx = e.motion.x; my = e.motion.y; }
        else if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP)
                                              { mx = e.button.x; my = e.button.y; }
        bool buttonConsumed = false;
        if (mx >= 0)
        {
            if (cashBtn_)   buttonConsumed |= cashBtn_->HandleEventAt(e, mx, my);
            if (unlockBtn_) buttonConsumed |= unlockBtn_->HandleEventAt(e, mx, my);
            if (useBtn_)    buttonConsumed |= useBtn_->HandleEventAt(e, mx, my);
            if (sortBtn_)   buttonConsumed |= sortBtn_->HandleEventAt(e, mx, my);
            if (dropBtn_)   buttonConsumed |= dropBtn_->HandleEventAt(e, mx, my);
            if (stallBtn_)  buttonConsumed |= stallBtn_->HandleEventAt(e, mx, my);
            for (auto& tab : tabBtn_)
                if (tab) buttonConsumed |= tab->HandleEventAt(e, mx, my);
        }
        if (buttonConsumed)
        {
            Layout();
            return true;        // 只吃按钮自己的事件，不能连带吞掉物品格左键
        }
    }

    if (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT)
    {
        int mx = e.button.x, my = e.button.y;
        int cell = CellAt(mx, my);
        int idx = SlotAt(mx, my);

        // lua 道具网格.lua:161-215：拿起物品后，左键点另一格 → 角色_物品交换
        //   目标格空 → 移动；目标格有物品 → 交换两行「位置」。
        //   格子是固定的 0..23，不因移动而压缩/重排；目标「位置」= (当前页-1)*24 + i。
        if (!dragNid_.empty())
        {
            SyncDragSlot();
            if (cell >= 0)
            {
                const int targetPos = (tabPage_ - 1) * 24 + cell + 1;  // lua (_P-1)*24 + i
                if (targetPos == dragPos_)
                {
                    // lua 道具网格:左键弹起 的 m.i == i 原地分支：
                    // 物品归位，但当前的选中框保留，不能把 selected_ 清掉。
                    dragNid_.clear();
                    dragSlot_ = -1;
                    dragCell_ = -1;
                    dragPos_  = 0;
                    suppressPick_ = true;   // 这次抬起不要再重新拿起
                    Layout();
                    return true;
                }

                const int from = dragSlot_;
                const int fromPos = dragPos_;
                const int targetSlot = cellSlot_[cell];
                const std::string nm = slots_[from].name;
                bool ok = false;
                int r = 2;   // lua 角色_物品交换 返回：1=合并 3=合并2 2=交换
                if (targetSlot < 0)
                    ok = ItemStore::MoveToBag(dragNid_, targetPos);
                else
                {
                    // lua 道具网格:左键弹起 → __rpc:角色_物品交换：
                    //   同名可叠先合并（整堆 r=1 / 补满 r=3），不能合才交换（r=2）
                    r = ItemStore::ExchangeBagSlots(
                        dragNid_, fromPos,
                        slots_[targetSlot].nid, slots_[targetSlot].pos);
                    ok = (r != 0);
                }

                if (ok)
                    Log("[BAG] 物品换格 r=%d 位%d→位%d（第%d页格%d→第%d页格%d） %s\n",
                        r, fromPos, targetPos,
                        (fromPos - 1) / 24 + 1, (fromPos - 1) % 24 + 1,
                        tabPage_, cell + 1, nm.c_str());
                else
                {
                    ShowToast("换格失败");
                    Log("[BAG] 物品换格失败 位%d→位%d: %s\n",
                        fromPos, targetPos, ItemStore::LastError().c_str());
                }

                dragNid_.clear();
                dragSlot_ = -1;
                dragCell_ = -1;
                dragPos_  = 0;
                selected_ = -1;
                suppressPick_ = true;      // 这一下是"放下"，抬起时不要再拿起目标格
                Refresh();
                Layout();
                return true;
            }
            if (IsInWindow(mx, my))
            {
                consumed = true;       // 点到窗口空白：保持拿起状态，别落到地图
                return true;
            }

            // 拖到道具窗外面：按下必须由道具窗吃掉，否则地图层会收到这次
            // 左键并让角色移动；抬起在下面交给 窗口外丢弃 分支。
            consumed = true;
            return true;
        }

        if (idx >= 0 && idx < (int)slots_.size())
        {
            // lua 左键 = 拿起/选中（使用在右键）；Shift+左键 仍是拆分
            selected_ = idx;
            const bool shift = (SDL_GetModState() & KMOD_SHIFT) != 0;
            if (shift && slots_[idx].count > 1)
            {
                Log("[BAG] Shift+左键 格%d id=%d x%d → 请求拆分\n",
                    cell + 1, slots_[idx].itemId, slots_[idx].count);
                if (OnRequestSplit) OnRequestSplit(idx, slots_[idx].count);
            }
            consumed = true;
        }
        else if (IsInWindow(mx, my))
        {
            consumed = true;   // 窗口内的空白点击也不往下传
        }
    }

    // lua 地图层.lua:199-203：鼠标层.附加 是物品时，左键在窗口外抬起 =
    // 把物品拖出道具窗 → 物品:丢弃()（弹 lua 原文确认框，确认后才删）。
    if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT &&
        !dragNid_.empty() && !IsInWindow(e.button.x, e.button.y))
    {
        const int slot = FindSlotByNid(dragNid_);
        if (slot >= 0)
        {
            const std::string name = slots_[slot].name;
            const std::string nid  = slots_[slot].nid;
            dragNid_.clear();
            dragSlot_ = -1;
            dragCell_ = -1;
            dragPos_  = 0;
            selected_ = -1;      // lua 丢弃后 道具网格.当前选中 / 选中道具 一起清掉
            suppressPick_ = false;
            Log("[BAG] 窗口外释放 丢弃 位%d %s nid=%s\n",
                slots_[slot].pos, name.c_str(), nid.c_str());
            if (OnRequestDrop) OnRequestDrop(slot, name, nid);
            consumed = true;
            return true;
        }
        dragNid_.clear();
        dragSlot_ = -1;
        dragCell_ = -1;
        dragPos_  = 0;
    }

    // lua 道具网格:左键弹起 → 鼠标层.附加 = self.数据[i]:拿起()
    //   点一下物品即进入"跟随鼠标"状态，再点目标格完成换格（不是按住拖拽）。
    //   移动端（触屏）没有鼠标指针，"拿起"后物品会一直挂在一个看不见的位置上，
    //   所以触屏上左键只做「选中」：选中态照样亮起，使用/丢弃按钮照样生效，
    //   但不进入拿起状态（PC 端保持原来的拿起/换格行为）。
    if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT &&
        dragNid_.empty())
    {
        if (suppressPick_)
        {
            suppressPick_ = false;
            consumed = true;           // 刚完成换格，不要立刻再次拿起
        }
        else
        {
            int cell = CellAt(e.button.x, e.button.y);
            int idx = SlotAt(e.button.x, e.button.y);
            if (idx >= 0 && idx < (int)slots_.size())
            {
                selected_ = idx;
                if (ui::IsMobileUI())
                {
                    Log("[BAG] 触屏点选 格%d id=%d %s x%d（只选中，不拿起）\n",
                        cell + 1, slots_[idx].itemId, slots_[idx].name.c_str(), slots_[idx].count);
                    consumed = true;
                    Layout();
                    return consumed;
                }
                dragNid_  = slots_[idx].nid;
                dragPos_  = slots_[idx].pos;
                dragSlot_ = idx;
                dragCell_ = cell;
                Log("[BAG] 拿起 位%d（第%d页格%d） %s x%d（切页后可直接放到新页格子里）\n",
                    dragPos_, tabPage_, cell + 1,
                    slots_[idx].name.c_str(), slots_[idx].count);
                consumed = true;
                Layout();
            }
        }
    }

    if (e.type == SDL_MOUSEMOTION)
    {
        hoverX_ = e.motion.x;
        hoverY_ = e.motion.y;
        if (!dragNid_.empty())
        {
            // lua 鼠标层.附加 存在时不显示物品提示，只让拿起图标跟随鼠标
            hoverSlot_ = -1;
            hoverEquip_ = -1;
        }
        else if (!debugHoverHold_)
        {
            int idx = SlotAt(hoverX_, hoverY_);
            if (idx >= (int)slots_.size()) idx = -1;
            hoverSlot_ = idx;
            hoverEquip_ = (idx < 0) ? EquipSlotAt(hoverX_, hoverY_) : -1;
        }
    }

    if (e.type == SDL_MOUSEMOTION || e.type == SDL_MOUSEBUTTONUP)
        Layout();

    return consumed;
}

void BagWindow::Render()
{
    if (!isOpen || !renderer) return;

    // ① 背景
    if (panelTex_)
        UiDraw::NineSlice(renderer, panelTex_, panelTexW_, panelTexH_,
                          windowX, windowY, kPanelW, kPanelH, 14);
    else
    {
        UiDraw::Fill(renderer, windowX, windowY, kPanelW, kPanelH, 30, 22, 18, 235);
        UiDraw::Frame(renderer, windowX, windowY, kPanelW, kPanelH, 200, 170, 120);
    }

    TextStyle money;
    money.size  = 14;
    money.bold  = false;
    money.color = SDL_Color{ 255, 255, 255, 255 };

    // ② 现金 / 师贡 / 存款
    //    lua 口径（服务端 角色_打开物品窗口 返回 现金, 师贡, 栏数, 原形, 存款）：
    //      现金 = 角色.银子（「角色」表 银子 列）
    //      存款 = 角色.存银（「角色」表 存银 列）
    //      师贡 = 角色.师贡（在 数据 blob 里，缺省 0）
    //    以前的实现三个都读 数据 blob → 银子/存银 永远 0，所以窗口上"不显示数值"。
    long long silver = 0, deposit = 0, shigong = 0;
    if (role_ && role_->HasData())
    {
        silver  = role_->DBNum("银子");
        deposit = role_->DBNum("存银");
        // 师贡 是老存档里可能缺失的 blob 字段（lua 默认 0）→ 用默认值取，避免打“不存在字段”警告
        shigong = role_->DataNumDefault("师贡", 0);
        if (!moneyLogged_)
        {
            moneyLogged_ = true;
            Log("[BAG] 金额 银子=%lld 存银=%lld 师贡=%lld（来源：角色表列 + 数据 blob）\n",
                silver, deposit, shigong);
            lastSilver_ = silver;
            lastDeposit_ = deposit;
        }
        // 银子/存银发生变化（结算/剧情奖励/商城银票/交易写库后重读）→ 打一条，证明控件已换新值
        if (silver != lastSilver_ || deposit != lastDeposit_)
        {
            Log("[BAG] 金额刷新 银子 %lld→%lld 存银 %lld→%lld\n",
                lastSilver_, silver, lastDeposit_, deposit);
            lastSilver_ = silver;
            lastDeposit_ = deposit;
        }
    }

    const long long shown = showShiGong_ ? shigong : silver;
    TextStyle moneyC = money;
    moneyC.color = ShopMoneyColor(shown);        // lua 银两颜色(现金/师贡)
    // lua 现金按钮 44 宽，金额文本坐标 (68,208)，刚好在按钮右侧
    SDL_Rect box1{ windowX + 68, windowY + 208, 120, 15 };
    TextRender::Get().DrawIn(ShopFormatMoney(shown), box1, moneyC);

    TextStyle moneyD = money;
    moneyD.color = ShopMoneyColor(deposit);
    SDL_Rect box2{ windowX + 243, windowY + 208, 120, 15 };
    TextRender::Get().DrawIn(ShopFormatMoney(deposit), box2, moneyD);

    // ②.5 装备栏：lua 界面\数据\物品.lua:172 到装备(B,i) —— 图标按部位拉伸
    //      （部位 2/4 → 40x40，5/10 → 65x65，6 → 100x100；其余部位在道具窗里是 1x1 隐藏格）
    //      坐标基准：lua 装备网格 @ (11,33)
    for (const DbItem& eq : equips_)
    {
        const int part = eq.pos & ~ItemStore::kEquipFlag;
        if (part < 1 || part > 12) continue;
        const EqSlot& s = kEqSlots[part - 1];
        if (s.hidden) continue;

        const ItemDef* ed = ItemByName(eq.name.c_str());
        SDL_Texture* ic = ed ? IconTexture(ed->id) : nullptr;
        if (ic)
        {
            SDL_Rect dst{ windowX + 11 + s.x, windowY + 33 + s.y, s.w, s.h };
            UiDraw::Blit(renderer, ic, nullptr, &dst);
        }
        else
        {
            Log("[BAG] 装备图标缺失: 部位%d %s（物品库无此名称或无图）\n", part, eq.name.c_str());
        }
    }

    // ③ 物品网格：24 格、格 50x50。lua 界面\数据\物品.lua 的 物品:显示():
    //     图标 :置拉伸(50,50) 铺满整格；数量 F14 白字黑描边画在格子左上角；
    //     格子里不画名字（名字只在物品提示里）。
    TextStyle itemCnt;
    itemCnt.size   = 14;
    itemCnt.bold   = false;
    itemCnt.color  = SDL_Color{ 255, 255, 255, 255 };
    itemCnt.align  = TextAlign::Left;
    itemCnt.shadow = true;

    // lua 道具网格固定 24 格：先按 位置 映射到格，再画这一格的物品。
    // 这样把格1移到格7时，格2..6保持原样，不会因数组压缩而整排重排。
    const int selectedCell = CellOfSlot(selected_);
    for (int cell = 0; cell < kBagCols * kBagRows; ++cell)
    {
        const int i = cellSlot_[cell];
        if (i < 0 || i >= (int)slots_.size()) continue;

        int col = cell % kBagCols, row = cell / kBagCols;
        int x = windowX + kBagX + col * kCellW;
        int y = windowY + kBagY + row * kCellH;

        SDL_Rect clip{ x, y, kCellW, kCellH };
        SDL_RenderSetClipRect(renderer, &clip);

        // lua 拿起后原格只显示选中框（物品:显示 里 self.up=true 直接 return），
        // 图标改由鼠标层在指针处绘制。
        if (i != dragSlot_)
        {
            SDL_Texture* icon = IconTexture(slots_[i].itemId);
            if (icon)
            {
                SDL_Rect ib{ x, y, kCellW, kCellH };   // lua: 置拉伸(50,50,true)
                UiDraw::Blit(renderer, icon, nullptr, &ib);
            }
            else
            {
                UiDraw::Frame(renderer, x, y, kCellW, kCellH, 120, 110, 90, 200);
            }

            // lua: 数量 > 1 才画（物品.num 只在 数量 and 数量>1 时生成）
            if (slots_[i].count > 1)
            {
                char cntBuf[16];
                snprintf(cntBuf, sizeof(cntBuf), "%d", slots_[i].count);
                SDL_Rect cb{ x + 1, y, kCellW - 2, 16 };
                TextRender::Get().DrawIn(cntBuf, cb, itemCnt);
            }
        }
        SDL_RenderSetClipRect(renderer, nullptr);

        // lua 拿起物品时的选中框，画在 (x-1, y-1)
        if (cell == selectedCell && selTex_)
        {
            SDL_Rect sb{ x - 1, y - 1, selW_ > 0 ? selW_ : kCellW, selH_ > 0 ? selH_ : kCellH };
            UiDraw::Blit(renderer, selTex_, nullptr, &sb);
        }
    }

    // ④ 按钮（素材/坐标照 lua 道具.lua）
    //   现金/师贡 44x23 小按钮多选；解锁 19x20；使用/整理/丢弃/摆摊 50x17 小按钮
    if (cashBtn_)   cashBtn_->Render();
    if (unlockBtn_) unlockBtn_->Render();
    if (useBtn_)    useBtn_->Render();
    if (sortBtn_)   sortBtn_->Render();
    if (dropBtn_)   dropBtn_->Render();
    if (stallBtn_)  stallBtn_->Render();
    for (auto& tab : tabBtn_)
        if (tab) tab->Render();
    if (closeBtn_) closeBtn_->Render();

    // ⑤ 使用失败/系统提示：lua 背包里不画底部文字，统一走 窗口层:提示窗口()
    //   （公共提示弹窗 + sound/addon/sysmsg.wav），见 ShowToast。

    // ⑥ 鼠标拿起物品：图标跟随指针（lua 鼠标层.附加 → 显示鼠标(x-25,y-25)）
    //    切页后仍要跟着画：dragSlot_ 由 SyncDragSlot 按 nid 重定位，与当前页无关。
    if (!dragNid_.empty() && dragSlot_ >= 0 && dragSlot_ < (int)slots_.size())
    {
        SDL_Texture* icon = IconTexture(slots_[dragSlot_].itemId);
        if (icon)
        {
            SDL_Rect ib{ hoverX_ - 25, hoverY_ - 25, kCellW, kCellH };
            UiDraw::Blit(renderer, icon, nullptr, &ib);
        }
    }

    // ⑦ 物品提示最后画：lua 提示是鼠标层的最上层，不能被
    //   新增的「使用/整理/丢弃/摆摊」小按钮或右侧物品栏标签盖住。
    if (dragNid_.empty())
    {
        if (hoverSlot_ >= 0 && hoverSlot_ < (int)slots_.size())
            DrawTooltip(hoverSlot_, hoverX_, hoverY_);
        else if (hoverEquip_ > 0)
            DrawEquipTooltip(hoverEquip_, hoverX_, hoverY_);
    }
}

void BagWindow::ShowToast(const std::string& utf8Text, int ms)
{
    // lua 口径：背包使用失败/系统消息 = 窗口层:提示窗口(str)
    //   → 屏幕中央公共提示弹窗（RichText 支持 #Y/#R 等颜色）+ sound/addon/sysmsg.wav
    //   Lua 不在背包面板上画底部文字，这里同步取消 toast 文字，只留公共提示框。
    (void)ms;
    toast_.clear();
    toastUntil_ = 0;
    if (utf8Text.empty()) return;
    NoticeWindow::Get().Add(utf8Text);
}

// ============================================================================
//  物品提示（严格照 lua 界面\鼠标\物品.lua 的 提示控件）
//    提示框 310 宽（透明框_2.tcp 九宫格拉伸），高 = 文本高+10，最小 160；
//    图标 120x120 画在 (5,5)；文本区 (125,5) 宽 185；
//    名称 simsun 19 粗体 (255,255,115)，描述/属性 13 号；
//    文本 = '#Y名称#r#W描述#r' + 物品:取描述()（装备的属性/要求/耐久都在这段里）
// ============================================================================
void BagWindow::DrawTooltip(int slotIndex, int mx, int my)
{
    if (slotIndex < 0 || slotIndex >= (int)slots_.size() || !renderer) return;

    const InvSlot& s = slots_[slotIndex];
    const ItemDef* idef = ItemById(s.itemId);
    const BattleItemDef* bdef = BattleItemById(s.itemId);

    std::string name = !s.name.empty() ? s.name
                     : (idef ? idef->name : (bdef ? bdef->name : "未知物品"));
    std::string desc = (idef && idef->desc) ? idef->desc : "";

    // ---- 装备：按 lua 物品:取描述() 读「物品」表 数据 blob，拼「等级需求/属性要求/基本属性/耐久/制作人」----
    std::string attr;
    const bool isFlagItem = (name == "飞行旗" || name == "高级飞行旗");
    if (isFlagItem && !s.nid.empty())
    {
        // lua 飞行旗/高级飞行旗的 物品:取描述() 直接在提示里显示记录点
        LuaValue d;
        if (ItemStore::LoadItemData(s.nid, &d))
        {
            const bool adv = (name == "高级飞行旗");
            long long times = 10;
            if (adv && d.Has(U("次数")) && d[U("次数")].type == LuaValue::Type::Number)
                times = d[U("次数")].num;
            if (d.Has(U("坐标")) && d[U("坐标")].Has(U("名称")))
            {
                const LuaValue& c = d[U("坐标")];
                char buf[256];
                snprintf(buf, sizeof(buf), "#Y记录的坐标是%s(%lld,%lld)", c[U("名称")].str.c_str(),
                         (long long)c[U("X")].num, (long long)c[U("Y")].num);
                attr = buf;
                if (adv)
                {
                    snprintf(buf, sizeof(buf), "#r#Y还可以使用#R%lld#Y次", times);
                    attr += buf;
                }
            }
            else if (adv)
            {
                char buf[128];
                snprintf(buf, sizeof(buf), "#G还可以使用%lld次", times);
                attr = buf;
            }
        }
    }
    else if (!s.nid.empty() && name == "召唤兽内丹")
    {
        // ---- 召唤兽内丹：lua scripts\item\召唤兽\召唤兽内丹.lua:取描述() ----
        //   lua 提示 = 物品说明 + 属性两行「技能名：技能说明」「技能等级：N转M级」；
        //   技能字段缺失时按 lua 物品:初始化 的口径随机一个并补写回存档
        //   （新手剧情当年发放的内丹当时没写 技能，不补就只有那句通用说明，
        //     正是「内丹部分属性不显示」的来源）
        auto it = attrCache_.find(s.nid);
        if (it != attrCache_.end())
        {
            attr = it->second;
        }
        else
        {
            LuaValue d;
            if (ItemStore::LoadItemData(s.nid, &d))
            {
                const bool hasSkill =
                    d.Has(U("技能")) && d[U("技能")].type == LuaValue::Type::String &&
                    !d[U("技能")].str.empty();
                if (!hasSkill)
                {
                    const std::string sk = NeidanSkill::Random();
                    d.Set(U("技能"), LuaValue::Str(sk));
                    if (ItemStore::UpdateData(s.nid, d))
                        Log("[BAG] 内丹 nid=%s 无技能 → 按 lua 初始化补写 %s\n",
                            s.nid.c_str(), sk.c_str());
                    else
                        Log("[BAG] 内丹 nid=%s 补写技能失败: %s\n",
                            s.nid.c_str(), ItemStore::LastError().c_str());
                }
                attr = NeidanSkill::ItemDescText(d);
                attrCache_[s.nid] = attr;
                Log("[BAG] 内丹提示 nid=%s 技能=%s 属性字=%d\n",
                    s.nid.c_str(),
                    (d.Has(U("技能")) ? d[U("技能")].str.c_str() : ""),
                    (int)attr.size());
            }
            else
            {
                Log("[BAG] 内丹提示 格%d nid=%s 读数据 blob 失败: %s\n",
                    slotIndex, s.nid.c_str(), ItemStore::LastError().c_str());
            }
        }
    }
    else if (!s.nid.empty())
    {
        auto it = attrCache_.find(s.nid);
        if (it != attrCache_.end())
        {
            attr = it->second;
        }
        else
        {
            LuaValue d;
            if (ItemStore::LoadItemData(s.nid, &d))
            {
                // 老存档的装备 blob 可能没写 是否装备/类别（早期 BuildData 前的数据），
                // 用装备库名表兜一层，否则背包里的装备永远不进属性分支
                const bool isEquip =
                    (d.Has(U("是否装备")) && d[U("是否装备")].AsBool()) ||
                    EquipCatalog::ByName(name) != nullptr ||
                    d.Has(U("等级需求")) || d.Has(U("基本属性")) || d.Has(U("装备类别"));
                if (isEquip)
                {
                    attr = BuildEquipDescText(d);
                    attrCache_[s.nid] = attr;
                    Log("[BAG] 装备提示 nid=%s 名称=%s 属性行=%d\n",
                        s.nid.c_str(), name.c_str(), (int)attr.size());
                }
                else
                {
                    attrCache_[s.nid] = "";   // 非装备不进属性分支
                }
            }
            else
                Log("[BAG] 提示 格%d nid=%s 读数据 blob 失败: %s\n",
                    slotIndex, s.nid.c_str(), ItemStore::LastError().c_str());
        }
    }

    DrawTipPanel(name, desc, attr, s.itemId, mx, my, ItemTip::CategoryLabel(name));
}

// 装备位提示：lua 装备网格:获得鼠标 也是同一个 物品提示()，物品对象来自 角色.装备[部位]
//   equips_ 是「物品」表 位置=部位|256 的行，数据 blob 已随行读出（DbItem.data），
//   所以直接拼 取描述()，不用再查库；名称对应的物品说明取自物品库（同 lua t.说明）
void BagWindow::DrawEquipTooltip(int part, int mx, int my)
{
    if (part < 1 || part > 12 || !renderer) return;

    for (const DbItem& eq : equips_)
    {
        if ((eq.pos & ~ItemStore::kEquipFlag) != part) continue;

        const ItemDef* ed = ItemByName(eq.name.c_str());
        const std::string name = !eq.name.empty() ? eq.name : (ed ? ed->name : "未知装备");
        const std::string desc = ed ? ed->desc : "";

        std::string attr = BuildEquipDescText(eq.data);
        int iconId = ed ? ed->id : 0;
        DrawTipPanel(name, desc, attr, iconId, mx, my, ItemTip::CategoryLabel(name));
        return;
    }
}

// 提示控件本体（lua 界面\鼠标\物品.lua:46 GUI控件:物品提示(x,y,t)）
void BagWindow::DrawTipPanel(const std::string& name, const std::string& desc,
                             const std::string& attr, int iconItemId, int mx, int my,
                             const std::string& category)
{
    const int kSize      = 13;
    const int kNameSize  = 19;
    const int kLineH     = 16;
    const int kBoxW      = 310;
    const int kIconSize  = 120;
    const int kTextX     = 125;     // lua 提示文本 x
    const int kTextW     = 185;     // lua 提示文本宽
    const int kPadY      = 5;

    // ---- 富文本分行：描述先按 #r，属性按 \n，再统一按 185 宽折行 ----
    std::vector<std::vector<TextSeg>> lines;
    auto pushRaw = [&](const std::string& rawIn)
    {
        std::vector<TextSeg> segs;
        ParseSegments(rawIn, segs);
        if (segs.empty()) return;
        std::vector<std::vector<TextSeg>> wrapped;
        WrapLine(segs, kSize, kTextW, wrapped);
        for (auto& w : wrapped) lines.push_back(w);
    };

    if (!desc.empty())
    {
        std::string buf;
        for (size_t i = 0; i < desc.size(); ++i)
        {
            if (desc[i] == '#' && i + 1 < desc.size() && desc[i + 1] == 'r')
            {
                pushRaw(buf);
                buf.clear();
                ++i;
            }
            else buf += desc[i];
        }
        pushRaw(buf);
    }
    if (!attr.empty())
    {
        std::string buf;
        for (size_t i = 0; i < attr.size(); ++i)
        {
            if (attr[i] == '\n' || (attr[i] == '#' && i + 1 < attr.size() && attr[i + 1] == 'r'))
            {
                pushRaw(buf);
                buf.clear();
                if (attr[i] == '#') ++i;
            }
            else buf += attr[i];
        }
        pushRaw(buf);
    }

    // ---- 尺寸：高 = 名称行 + 正文各行 + 10，最小 160（lua if h<160 then h=160）----
    int boxH = kPadY + 24 + (int)lines.size() * kLineH + kPadY;
    if (boxH < 160) boxH = 160;

    // lua 提示控件:置中心(-x,-y)；网格传给它的坐标是 (格x+50, 格y+50)
    int sw = screenW_, sh = screenH_;
    if (renderer) SDL_GetRendererOutputSize(renderer, &sw, &sh);   // 窗口刚被拖大时用实时尺寸
    int bx = mx + 50;
    int by = my + 50;
    if (bx + kBoxW > sw) bx = sw - kBoxW;
    if (by + boxH > sh) by = sh - boxH;
    if (bx < 0) bx = 0;
    if (by < 0) by = 0;

    // ---- 底框：透明框_2.tcp 九宫格 p=5（lua 取拉伸精灵_宽高）----
    const WasFrame* f = tipWas_.GetFrame(0);
    if (f && f->tex && f->width > 10 && f->height > 10)
    {
        const int p = 5;
        const int sw = f->width, sh = f->height;
        SDL_Rect parts[9] = {
            { 0, 0, p, p }, { p, 0, sw - 2 * p, p }, { sw - p, 0, p, p },
            { 0, p, p, sh - 2 * p }, { p, p, sw - 2 * p, sh - 2 * p }, { sw - p, p, p, sh - 2 * p },
            { 0, sh - p, p, p }, { p, sh - p, sw - 2 * p, p }, { sw - p, sh - p, p, p },
        };
        SDL_Rect dst[9] = {
            { bx, by, p, p }, { bx + p, by, kBoxW - 2 * p, p }, { bx + kBoxW - p, by, p, p },
            { bx, by + p, p, boxH - 2 * p }, { bx + p, by + p, kBoxW - 2 * p, boxH - 2 * p },
            { bx + kBoxW - p, by + p, p, boxH - 2 * p },
            { bx, by + boxH - p, p, p }, { bx + p, by + boxH - p, kBoxW - 2 * p, p },
            { bx + kBoxW - p, by + boxH - p, p, p },
        };
        for (int i = 0; i < 9; ++i)
            if (parts[i].w > 0 && parts[i].h > 0 && dst[i].w > 0 && dst[i].h > 0)
                UiDraw::Blit(renderer, f->tex, &parts[i], &dst[i]);
    }
    else
        UiDraw::Fill(renderer, bx, by, kBoxW, boxH, 0, 0, 0, 190);

    // ---- 图标 120x120 @ (5,5)（lua 提示控件.图标 = t.图标120）----
    if (SDL_Texture* icon = IconTexture(iconItemId))
    {
        SDL_Rect dst = { bx + 5, by + 5, kIconSize, kIconSize };
        UiDraw::Blit(renderer, icon, nullptr, &dst);
    }

    // ---- 印章：左上角压在图标上（lua 提示控件:显示 先图标后印章，(x+5,y+5)）----
    ItemTip::DrawCategoryStamp(renderer, bx + 5, by + 5, category);

    // ---- 名称：19 粗体 (255,255,115)，lua #Y#F名称19 ----
    TextRender::Get().Draw(name, bx + kTextX, by + kPadY, TextStyle{
        kNameSize, true, SDL_Color{ 255, 255, 115, 255 }, TextAlign::Left, true, 255 });

    // ---- 描述 / 装备属性行 ----
    int y = by + kPadY + 24;
    int x0 = bx + kTextX;
    for (auto& line : lines)
    {
        int x = x0;
        for (auto& seg : line)
        {
            if (!seg.text.empty())
            {
                TextRender::Get().Draw(seg.text, x, y, TextStyle{
                    kSize, false, seg.color, TextAlign::Left, true, 255 });
                x += TextRender::Get().Width(seg.text, kSize, false);
            }
        }
        y += kLineH;
    }
}
void BagWindow::OnMove()
{
    // 拖动窗口：7 个红木按钮 + 右侧分类页签 + 关闭按钮全部跟着走
    Layout();
}
