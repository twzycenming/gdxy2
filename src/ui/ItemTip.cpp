#include "ui/ItemTip.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

#include "TextRender.h"
#include "ui/UiDraw.h"
#include "Was.h"
#include "core/EquipCatalog.hpp"
#include "core/ItemUse.hpp"      // 道具脚本 类别（印章用）
#include "utils.hpp"             // ReadFile / ResDataPathGbk

namespace
{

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
    case 'C': return SDL_Color{ 110, 235, 235, 255 };   // lua #C（青：说明里「【提示】」后那段）
    case 'K': return SDL_Color{  40,  30,  20, 255 };   // lua #K（黑）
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
            if (n == 'c' && i + 7 <= line.size())
            {
                bool hex = true;
                int r = 0, g = 0, b = 0;
                const char* p = line.c_str() + i + 2;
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

// 按像素宽度折行（UTF-8 逐字），返回每行的片段列表
//   一行里会夹多个颜色段（例「【提示】#C直接使用此内丹…」），
//   宽度必须按整行累计（已落盘的段 + 当前段），只看当前段会把整行撑出提示框。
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

// 按 lua 的 #r / 属性行的 \n 拆段，再按宽折行
void PushRaw(const std::string& raw, std::vector<std::vector<TextSeg>>& lines, int size, int maxW)
{
    std::vector<TextSeg> segs;
    ParseSegments(raw, segs);
    if (segs.empty()) return;
    std::vector<std::vector<TextSeg>> wrapped;
    WrapLine(segs, size, maxW, wrapped);
    for (auto& w : wrapped) lines.push_back(w);
}

void PushMultiline(const std::string& raw, std::vector<std::vector<TextSeg>>& lines, int size, int maxW)
{
    std::string buf;
    for (size_t i = 0; i < raw.size(); ++i)
    {
        if (raw[i] == '\n' || (raw[i] == '#' && i + 1 < raw.size() && raw[i + 1] == 'r'))
        {
            PushRaw(buf, lines, size, maxW);
            buf.clear();
            if (raw[i] == '#') ++i;
        }
        else buf += raw[i];
    }
    PushRaw(buf, lines, size, maxW);
}

// lua 数据库\装备属性_共用.lua 的 _整数范围：这些键按 %.0f 显示，其余按 %.1f%%
bool TipIsIntAttr(const std::string& k)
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

double TipNumOf(const LuaValue& v)
{
    return v.isfloat ? v.fval : (double)v.num;
}

std::string TipNumStr(const LuaValue& v)
{
    char b[32];
    if (v.isfloat && v.fval != (double)(long long)v.fval)
        snprintf(b, sizeof b, "%.1f", v.fval);
    else
        snprintf(b, sizeof b, "%lld", (long long)TipNumOf(v));
    return b;
}

std::string TipAttrLine(const std::string& key, const LuaValue& v, const std::string& color)
{
    char b[128];
    if (TipIsIntAttr(key))
        snprintf(b, sizeof b, "%s%s %+.0f", color.c_str(), key.c_str(), TipNumOf(v));
    else
        snprintf(b, sizeof b, "%s%s %+.1f%%", color.c_str(), key.c_str(), TipNumOf(v));
    return b;
}

} // namespace

namespace ItemTip
{

// lua 客户端 界面\数据\物品.lua 的物品类别表（类别码 → 印章文字）：
//   { '药物', '装备', '材料', '道具', '道具', '任务', '道具', '道具', '道具', '道具', '礼包' }
const char* CategoryOfCode(int code)
{
    switch (code)
    {
    case 1:  return "药物";
    case 2:  return "装备";
    case 3:  return "材料";
    case 6:  return "任务";
    case 11: return "礼包";
    default: return "道具";     // 4/5/7/8/9/10 与「没有脚本」都按客户端默认
    }
}

std::string CategoryLabel(const std::string& name)
{
    if (EquipCatalog::ByName(name) != nullptr) return "装备";   // 装备库条目 类别=2
    return CategoryOfCode(ItemScriptCategory(name));            // 道具脚本 类别
}

// 与 BagWindow.cpp 的 BuildEquipDescText 完全同口径
std::string BuildEquipDescText(const LuaValue& d)
{
    std::vector<std::string> t;

    if (d.Has("等级需求"))
    {
        const LuaValue& l = d["等级需求"];
        if (l.type == LuaValue::Type::Array && l.arr && !l.arr->empty())
        {
            if (l.arr->size() >= 2)
                t.push_back("#cFEFF72等级需求 " + TipNumStr((*l.arr)[1]) + "转" + TipNumStr((*l.arr)[0]));
            else
                t.push_back("#cFEFF72等级需求 " + TipNumStr((*l.arr)[0]));
        }
    }
    if (d.Has("属性要求"))
    {
        const LuaValue& l = d["属性要求"];
        if (l.type == LuaValue::Type::Array && l.arr && l.arr->size() >= 2)
            t.push_back("#cFEFF72" + (*l.arr)[0].AsStr() + "需求 " + TipNumStr((*l.arr)[1]));
    }
    if (d.Has("基本属性"))
    {
        const LuaValue& a = d["基本属性"];
        if (a.type == LuaValue::Type::Array && a.arr)
        {
            for (const LuaValue& pair : *a.arr)
            {
                if (pair.type != LuaValue::Type::Array || !pair.arr || pair.arr->size() < 2) continue;
                t.push_back(TipAttrLine((*pair.arr)[0].AsStr(), (*pair.arr)[1], "#cFEFF72"));
            }
        }
    }
    {
        long long dur = d.Has("耐久") ? (long long)TipNumOf(d["耐久"]) : 0LL;
        long long maxDur = d.Has("最大耐久") ? (long long)TipNumOf(d["最大耐久"]) : 0LL;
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

    if (d.Has("精炼属性") && d["精炼属性"].type == LuaValue::Type::Array && d["精炼属性"].arr)
        for (const LuaValue& pair : *d["精炼属性"].arr)
            if (pair.type == LuaValue::Type::Array && pair.arr && pair.arr->size() >= 2)
                t.push_back(TipAttrLine((*pair.arr)[0].AsStr(), (*pair.arr)[1], "#C"));
    if (d.Has("炼化属性") && d["炼化属性"].type == LuaValue::Type::Array && d["炼化属性"].arr)
        for (const LuaValue& pair : *d["炼化属性"].arr)
            if (pair.type == LuaValue::Type::Array && pair.arr && pair.arr->size() >= 2)
                t.push_back(TipAttrLine((*pair.arr)[0].AsStr(), (*pair.arr)[1], "#G"));
    if (d.Has("开光"))
    {
        char b[96];
        snprintf(b, sizeof b, "#r#cFEFF72【炼器】#C开光次数%lld", (long long)TipNumOf(d["开光"]));
        t.push_back(b);
    }
    if (d.Has("炼器属性") && d["炼器属性"].type == LuaValue::Type::Array && d["炼器属性"].arr)
    {
        t.push_back("#cA39BB2【炼器属性】");
        for (const LuaValue& pair : *d["炼器属性"].arr)
            if (pair.type == LuaValue::Type::Array && pair.arr && pair.arr->size() >= 2)
                t.push_back(TipAttrLine((*pair.arr)[0].AsStr(), (*pair.arr)[1], "#G"));
    }
    t.push_back("#R制作人 " + (d.Has("制作人") ? d["制作人"].AsStr() : std::string("系统制造")));

    std::string out;
    for (size_t i = 0; i < t.size(); ++i)
    {
        if (i) out += "\n";
        out += t[i];
    }
    return out;
}

namespace
{
const int kTipBoxW    = 310;
const int kTipSize    = 13;
const int kTipNameSize = 19;
const int kTipLineH   = 16;
const int kTipIconSize = 120;
const int kTipTextX   = 125;
const int kTipTextW   = 185;
const int kTipPadY    = 5;

struct TipLayout
{
    std::vector<std::vector<TextSeg>> lines;
    int boxH = 160;
};

TipLayout BuildTipLayout(const std::string& desc, const std::string& attr, bool noTrade)
{
    TipLayout L;
    if (!desc.empty()) PushMultiline(desc, L.lines, kTipSize, kTipTextW);
    if (!attr.empty()) PushMultiline(attr, L.lines, kTipSize, kTipTextW);
    if (noTrade)       PushRaw("#R【禁交易】", L.lines, kTipSize, kTipTextW);
    L.boxH = kTipPadY + 24 + (int)L.lines.size() * kTipLineH + kTipPadY;
    if (L.boxH < 160) L.boxH = 160;
    return L;
}

void DrawTipAt(SDL_Renderer* renderer, Was& tipWas, const std::string& name,
               int iconItemId, int bx, int by, const TipLayout& L,
               const std::function<SDL_Texture*(int)>& iconProvider,
               const std::string& category)
{
    const int boxH = L.boxH;

    // ---- 底框：透明框_2.tcp 九宫格 p=5 ----
    const WasFrame* f = tipWas.GetFrame(0);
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
            { bx, by, p, p }, { bx + p, by, kTipBoxW - 2 * p, p }, { bx + kTipBoxW - p, by, p, p },
            { bx, by + p, p, boxH - 2 * p }, { bx + p, by + p, kTipBoxW - 2 * p, boxH - 2 * p },
            { bx + kTipBoxW - p, by + p, p, boxH - 2 * p },
            { bx, by + boxH - p, p, p }, { bx + p, by + boxH - p, kTipBoxW - 2 * p, p },
            { bx + kTipBoxW - p, by + boxH - p, p, p },
        };
        for (int i = 0; i < 9; ++i)
            if (parts[i].w > 0 && parts[i].h > 0 && dst[i].w > 0 && dst[i].h > 0)
                UiDraw::Blit(renderer, f->tex, &parts[i], &dst[i]);
    }
    else
        UiDraw::Fill(renderer, bx, by, kTipBoxW, boxH, 0, 0, 0, 190);

    // ---- 图标 120×120 @ (5,5) ----
    if (iconProvider && iconItemId > 0)
    {
        SDL_Texture* icon = iconProvider(iconItemId);
        if (icon)
        {
            SDL_Rect dst{ bx + 5, by + 5, kTipIconSize, kTipIconSize };
            UiDraw::Blit(renderer, icon, nullptr, &dst);
        }
    }

    // ---- 名称：普通物品 19 粗体黄；法宝按 lua 13 号红 ----
    if (category == "法宝")
    {
        TextRender::Get().Draw(name, bx + kTipTextX, by + kTipPadY, TextStyle{
            kTipSize, false, SDL_Color{ 255, 90, 90, 255 }, TextAlign::Left, true, 255 });
    }
    else
    {
        TextRender::Get().Draw(name, bx + kTipTextX, by + kTipPadY, TextStyle{
            kTipNameSize, true, SDL_Color{ 255, 255, 115, 255 }, TextAlign::Left, true, 255 });
    }

    int y = by + kTipPadY + 24;
    for (auto& line : L.lines)
    {
        int x = bx + kTipTextX;
        for (auto& seg : line)
        {
            if (!seg.text.empty())
            {
                TextRender::Get().Draw(seg.text, x, y, TextStyle{
                    kTipSize, false, seg.color, TextAlign::Left, true, 255 });
                x += TextRender::Get().Width(seg.text, kTipSize, false);
            }
        }
        y += kTipLineH;
    }

    // 印章画在图标左上角（lua 提示控件:显示 → 先图标后印章，(x+5,y+5)）
    //   文字取物品类别：法宝窗口传 '法宝'；其余按名字推（装备库=装备 / 道具脚本类别 / 道具）
    DrawCategoryStamp(renderer, bx + 5, by + 5,
                      (category == "法宝") ? std::string("法宝") : CategoryLabel(name));
}
} // namespace

int MeasureHeight(const std::string& desc, const std::string& attr, bool noTrade)
{
    return BuildTipLayout(desc, attr, noTrade).boxH;
}

int DrawAt(SDL_Renderer* renderer, Was& tipWas, const std::string& name,
           const std::string& desc, const std::string& attr, int iconItemId,
           int x, int y,
           const std::function<SDL_Texture*(int)>& iconProvider,
           const std::string& category, bool noTrade)
{
    if (!renderer || name.empty()) return 0;
    TipLayout L = BuildTipLayout(desc, attr, noTrade);
    DrawTipAt(renderer, tipWas, name, iconItemId, x, y, L, iconProvider, category);
    return L.boxH;
}

void Draw(SDL_Renderer* renderer,
          Was& tipWas,
          const std::string& name,
          const std::string& desc,
          const std::string& attr,
          int iconItemId,
          int anchorX, int anchorY,
          int screenW, int screenH,
          const std::function<SDL_Texture*(int)>& iconProvider,
          const std::string& category,
          bool noTrade,
          bool centerScreen)
{
    if (!renderer || name.empty()) return;

    TipLayout L = BuildTipLayout(desc, attr, noTrade);
    const int boxH = L.boxH;

    // lua 提示控件:置中心(-x,-y)，调用方给的是已经按 lua 加过偏移的锚点
    int bx = anchorX;
    int by = anchorY;
    // 屏幕居中显示（聊天栏道具提示等）：按提示框实际大小摆到屏幕正中
    if (centerScreen && screenW > 0 && screenH > 0)
    {
        bx = (screenW - kTipBoxW) / 2;
        by = (screenH - boxH) / 2;
    }
    if (screenW > 0 && bx + kTipBoxW > screenW) bx = screenW - kTipBoxW;
    if (screenH > 0 && by + boxH  > screenH) by = screenH - boxH;
    if (bx < 0) bx = 0;
    if (by < 0) by = 0;

    DrawTipAt(renderer, tipWas, name, iconItemId, bx, by, L, iconProvider, category);
}

// ----------------------------------------------------------------------------
//  「四字印章框」印章（lua 界面\鼠标\物品.lua: 提示控件.印章）
//    lua: 取拉伸精灵_高度('gires3/button/四字印章框.tcp', utf8.len(t.类别)*16 + 4,
//                          类型字体:取图像(t.类别):置中心(-2, -2))
//    类型字体 = simsun 14 粗体 颜色(255,0,0)
// ----------------------------------------------------------------------------
namespace
{
int Utf8CharCount(const std::string& s)
{
    int n = 0;
    for (size_t i = 0; i < s.size(); )
    {
        const unsigned char c = (unsigned char)s[i];
        i += (c >= 0xF0) ? 4 : (c >= 0xE0) ? 3 : (c >= 0xC0) ? 2 : 1;
        ++n;
    }
    return n;
}

std::vector<std::string> SplitUtf8(const std::string& s)
{
    std::vector<std::string> out;
    for (size_t i = 0; i < s.size(); )
    {
        const unsigned char c = (unsigned char)s[i];
        const size_t n = (c >= 0xF0) ? 4 : (c >= 0xE0) ? 3 : (c >= 0xC0) ? 2 : 1;
        out.push_back(s.substr(i, n));
        i += n;
    }
    return out;
}

// 贴图只认当前渲染器：渲染器换了（重开窗口）就重载一次
Was& StampWas(SDL_Renderer* r)
{
    static Was  was;
    static SDL_Renderer* cur = nullptr;
    if (!r)
    {
        was.Destroy();
        cur = nullptr;
        return was;
    }
    if (cur != r)
    {
        was.Destroy();
        cur = r;
        std::vector<uint8_t> bytes = ReadFile(ResDataPathGbk("gires3/button/四字印章框.tcp").c_str());
        if (!bytes.empty() && was.LoadFromMemory(r, bytes.data(), bytes.size()))
        {
            const WasFrame* f = was.GetFrame(0);
            Log("[TIP] 四字印章框 帧0=%dx%d\n", f ? f->width : -1, f ? f->height : -1);
        }
        else
        {
            Log("[TIP] 四字印章框.tcp 加载失败\n");
        }
    }
    return was;
}
} // namespace

void ShutdownCategoryStamp()
{
    StampWas(nullptr);
}

void DrawCategoryStamp(SDL_Renderer* renderer, int x, int y, const std::string& category)
{
    if (!renderer || category.empty()) return;

    const WasFrame* f = StampWas(renderer).GetFrame(0);
    if (!f || !f->tex || f->width <= 4 || f->height <= 0) return;

    // lua: 取拉伸精灵_高度('gires3/button/四字印章框.tcp', utf8.len(类别)*16 + 4, ...)
    //   → 宽度保持贴图原宽（19），高度按字数拉伸（2字=36）
    //   九宫信息见 资源.lua _info2：{ p1 = 20, p2 = 20 }（上/下两段固定）
    const int cw = f->width;
    const int ch = Utf8CharCount(category) * 16 + 4;
    const int p1 = 20, p2 = 20;

    if (ch >= p1 + p2)
    {
        // 上段固定 / 中段平铺 / 下段固定
        SDL_Rect top = { 0, 0, cw, p1 };
        SDL_Rect topDst = { x, y, cw, p1 };
        UiDraw::Blit(renderer, f->tex, &top, &topDst);

        SDL_Rect bot = { 0, f->height - p2, cw, p2 };
        SDL_Rect botDst = { x, y + ch - p2, cw, p2 };
        UiDraw::Blit(renderer, f->tex, &bot, &botDst);

        const int midSrcH = f->height - p1 - p2;
        const int midH = ch - p1 - p2;
        if (midSrcH > 0 && midH > 0)
        {
            SDL_Rect mid = { 0, p1, cw, midSrcH };
            SDL_Rect midDst = { x, y + p1, cw, midH };
            UiDraw::Blit(renderer, f->tex, &mid, &midDst);
        }
    }
    else
    {
        // lua 在目标高 < p1+p2 时：上段画(0,0)，下段画在 (0, ch-p2) —— 两段叠成 36 高
        SDL_Rect top = { 0, 0, cw, p1 };
        SDL_Rect topDst = { x, y, cw, p1 };
        UiDraw::Blit(renderer, f->tex, &top, &topDst);

        SDL_Rect bot = { 0, f->height - p2, cw, p2 };
        SDL_Rect botDst = { x, y + ch - p2, cw, p2 };
        UiDraw::Blit(renderer, f->tex, &bot, &botDst);
    }

    // 类别文字竖排（lua 类型字体 14 号粗体红字、竖向字距 13）：
    //   每字占 16px 一格，在框内水平居中、竖直按「格」居中
    const auto chars = SplitUtf8(category);
    const int  n     = (int)chars.size();
    const int  cellH = 16;
    int ty = y + (ch - cellH * n) / 2;
    for (const auto& ch1 : chars)
    {
        int w = 0, h = 0;
        TextRender::Get().Measure(ch1, 14, true, &w, &h);
        TextRender::Get().Draw(ch1, x + (cw - w) / 2, ty + (cellH - h) / 2,
                               TextStyle{ 14, true, SDL_Color{ 255, 0, 0, 255 },
                                          TextAlign::Left, true, 255 });
        ty += cellH;
    }
}

} // namespace ItemTip
