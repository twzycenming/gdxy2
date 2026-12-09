// ============================================================================
//  RichText.cpp -- 富文本控件实现（逐条对齐引擎 GGE/文本.lua）
// ============================================================================

#include "RichText.h"
#include "TextRender.h"
#include "Was.h"
#include "WdfManager.hpp"
#include "utils.hpp"
#include "res/ResLoad.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <set>

namespace
{
    // UTF-8 单字符字节数
    inline size_t Utf8Len(const std::string& s, size_t i)
    {
        unsigned char c = (unsigned char)s[i];
        if (c >= 0xF0) return 4;
        if (c >= 0xE0) return 3;
        if (c >= 0xC0) return 2;
        return 1;
    }

    int MeasureOne(TTF_Font* f, const std::string& one)
    {
        if (!f) return 0;
        int w = 0, h = 0;
        if (TTF_SizeUTF8(f, one.c_str(), &w, &h) != 0) return 0;
        return w;
    }

    int MeasureStr(TTF_Font* f, const std::string& s, int* hOut = nullptr)
    {
        if (!f) { if (hOut) *hOut = 0; return 0; }
        int w = 0, h = 0;
        if (TTF_SizeUTF8(f, s.c_str(), &w, &h) != 0)
        {
            if (hOut) *hOut = 0;
            return 0;
        }
        if (hOut) *hOut = h;
        return w;
    }

    // lua _split：从 s 里切出"还放得进 avail 像素"的最长前缀
    void SplitByWidth(TTF_Font* f, const std::string& s, int avail,
                      std::string* head, std::string* tail)
    {
        int acc = 0;
        size_t i = 0;
        while (i < s.size())
        {
            size_t len = Utf8Len(s, i);
            if (i + len > s.size()) len = s.size() - i;
            std::string one = s.substr(i, len);
            int w = MeasureOne(f, one);
            if (acc + w > avail) break;
            acc += w;
            i += len;
        }
        head->assign(s, 0, i);
        tail->assign(s, i, s.size() - i);
    }

    std::string NormalizeNewlines(const std::string& s)
    {
        std::string out;
        out.reserve(s.size() + 8);
        for (size_t i = 0; i < s.size(); ++i)
        {
            char c = s[i];
            if (c == '\r')
            {
                if (i + 1 < s.size() && s[i + 1] == '\n') ++i;
                out += "#r";
            }
            else if (c == '\n')
            {
                out += "#r";
            }
            else
            {
                out += c;
            }
        }
        return out;
    }

    // ---- 表情：gires/emote/NN.tca（lua 资源层做的就是这件事）----
    // 缓存是 RichText 的静态成员（见本文件后面），这里只留读取工具

    bool ReadLooseFile(const char* path, std::vector<uint8_t>& buf)
    {
        std::ifstream in(path, std::ios::binary);
        if (!in) return false;
        buf.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        return !buf.empty();
    }
}

// ---- 共享缓存：文字纹理 / 表情（lua 资源层 emote 就是同一份动画对象）----
std::map<std::string, RichText::TexRec>& RichText::TexCache()
{
    static std::map<std::string, TexRec> c;
    return c;
}

void RichText::ClearTexCache()
{
    for (auto& kv : TexCache())
        if (kv.second.tex) SDL_DestroyTexture(kv.second.tex);
    TexCache().clear();
}

std::map<int, Was*>& RichText::EmoteCache()
{
    static std::map<int, Was*> c;
    return c;
}

std::set<int>& RichText::EmoteMiss()
{
    static std::set<int> c;
    return c;
}

void RichText::Shutdown()
{
    for (auto& kv : EmoteCache())
    {
        if (kv.second)
        {
            kv.second->Destroy();   // 表情是 Was 动画，贴图要趁渲染器还活着销毁
            delete kv.second;
        }
    }
    EmoteCache().clear();
    EmoteMiss().clear();
    ClearTexCache();
}

RichText::RichText() = default;

RichText::~RichText() = default;

void RichText::SetRenderer(SDL_Renderer* r)
{
    renderer_ = r;
}

void RichText::SetFont(int size, bool bold)
{
    if (size < 8)  size = 8;
    if (size > 96) size = 96;
    if (size_ == size && bold_ == bold) return;
    size_ = size;
    bold_ = bold;
    if (!spans_.empty()) Layout();
}

void RichText::SetWidth(int w)
{
    if (w < 16) w = 16;
    if (width_ == w) return;
    width_ = w;
    if (!spans_.empty()) Layout();
}

bool RichText::ColorOf(char code, Uint32* out)
{
    // lua _colors 表：R/G/B/W/Y/K/C
    switch (code)
    {
    case 'R': if (out) *out = 0xFF0000; return true;
    case 'G': if (out) *out = 0x00FF00; return true;
    case 'B': if (out) *out = 0x0000FF; return true;
    case 'W': if (out) *out = 0xFFFFFF; return true;
    case 'Y': if (out) *out = 0xFFFF00; return true;
    case 'K': if (out) *out = 0x000000; return true;
    case 'C': if (out) *out = 0x00FFFF; return true;
    default:  return false;
    }
}

std::vector<RichText::Span> RichText::Parse(const std::string& raw, Uint32 defaultColor)
{
    std::vector<Span> out;
    std::string codes;

    bool hasColor = false;
    Uint32 styleC = defaultColor;
    bool styleB = false;
    bool styleU = false;
    bool fontCollect = false;      // #F ... :
    int  fontSize = 0;
    bool inCallback = false;       // #m / #[ ... ] 段内
    int  lineNo = 0;

    auto pushRun = [&](bool newline) {
        Span sp;
        sp.text = codes;
        sp.color = hasColor ? styleC : defaultColor;
        sp.blink = styleB;
        sp.underline = styleU;
        sp.newline = newline;
        sp.fontSize = fontSize;
        sp.line = lineNo;
        out.push_back(sp);
        codes.clear();
    };

    size_t n = raw.size();
    for (size_t i = 0; i < n; ++i)
    {
        char ch = raw[i];

        if (ch == '#')
        {
            if (i + 1 >= n) break;          // lua: '#' 结尾直接 break
            char c = raw[++i];

            // lua 第 106 行：遇到新标记前，先把已收集的正文落成一段
            if (!codes.empty() && c != '#' && c != 'r' && !inCallback)
                pushRun(false);

            if (c == '#')
            {
                codes += '#';
            }
            else if (c == 'b')
            {
                styleB = !styleB;
            }
            else if (c == 'c')
            {
                // #cFFFFFF：取其后 6 个字符做十六进制
                size_t start = i + 1;
                size_t cnt = (start + 6 <= n) ? 6 : (n - start);
                std::string hex = raw.substr(start, cnt);
                unsigned long v = 0;
                bool ok = cnt > 0;
                for (char h : hex)
                {
                    if (!isxdigit((unsigned char)h)) { ok = false; break; }
                }
                if (ok)
                {
                    v = strtoul(hex.c_str(), nullptr, 16);
                    styleC = (Uint32)(v & 0xFFFFFF);
                    hasColor = true;
                    i += cnt;
                }
                else
                {
                    hasColor = false;      // lua：tonumber 失败 → style_c = nil
                }
            }
            else if (ColorOf(c, &styleC))
            {
                hasColor = true;
            }
            else if (c == 'm')
            {
                if (inCallback)
                {
                    // 关闭：codes = "(回调)文字"
                    std::string s = codes;
                    std::string cb, txt;
                    size_t lp = s.find('(');
                    size_t rp = s.rfind(')');
                    if (lp != std::string::npos && rp != std::string::npos && rp > lp)
                    {
                        cb = s.substr(lp + 1, rp - lp - 1);
                        txt = s.substr(rp + 1);
                    }
                    else
                    {
                        txt = s;
                    }
                    Span sp;
                    sp.text = txt;
                    sp.color = hasColor ? styleC : defaultColor;
                    sp.blink = styleB;
                    sp.underline = styleU;
                    sp.fontSize = fontSize;
                    sp.cb = cb;
                    sp.line = lineNo;
                    out.push_back(sp);
                    codes.clear();
                    inCallback = false;
                }
                else
                {
                    inCallback = true;
                }
            }
            else if (c == '[')
            {
                inCallback = true;
            }
            else if (c == ']')
            {
                if (inCallback)
                {
                    // 关闭：codes = "显示文字$链接"
                    std::string s = codes;
                    std::string txt = s, url;
                    size_t d = s.find('$');
                    if (d != std::string::npos)
                    {
                        txt = s.substr(0, d);
                        url = s.substr(d + 1);
                    }
                    Span sp;
                    sp.text = txt;
                    sp.color = hasColor ? styleC : defaultColor;
                    sp.blink = styleB;
                    sp.underline = true;      // lua 超链接段自动下划线
                    sp.fontSize = fontSize;
                    sp.cb = url;
                    sp.line = lineNo;
                    out.push_back(sp);
                    codes.clear();
                    inCallback = false;
                }
            }
            else if (c == 'n')
            {
                hasColor = false;             // 颜色复位（回默认白）
            }
            else if (c == 'u')
            {
                styleU = !styleU;
            }
            else if (c == 'r')
            {
                pushRun(true);                // 换行
                ++lineNo;
            }
            else if (c == 'F')
            {
                fontCollect = true;
            }
            else if (c >= '0' && c <= '9')
            {
                // #0..#999 表情：最多 3 位数字
                std::string num(1, c);
                size_t j = i;
                for (int k = 0; k < 2; ++k)
                {
                    if (j + 1 >= n) break;
                    char d = raw[j + 1];
                    if (d < '0' || d > '9') break;
                    num += d;
                    ++j;
                }
                i = j;
                Span sp;
                sp.emote = atoi(num.c_str());
                sp.color = hasColor ? styleC : defaultColor;
                sp.blink = styleB;
                sp.fontSize = fontSize;
                sp.line = lineNo;
                out.push_back(sp);
            }
            // 其它未识别标记：lua 直接忽略（整个 '#'+字符 被吃掉）
            continue;
        }

        if (fontCollect && ch == ':')
        {
            // 解析 "名字+字号"，本项目只用 sun.ttf，取字号
            std::string s = codes;
            size_t d = 0;
            while (d < s.size() && (s[d] < '0' || s[d] > '9')) ++d;
            if (d < s.size())
                fontSize = atoi(s.c_str() + d);
            codes.clear();
            fontCollect = false;
            continue;
        }

        codes += ch;
    }

    if (!codes.empty())
        pushRun(false);

    return out;
}

void RichText::SetText(const std::string& utf8)
{
    spans_.clear();
    lines_.clear();
    if (utf8.empty()) return;
    spans_ = Parse(NormalizeNewlines(utf8), defaultColor_);
    Layout();
}

void RichText::AppendText(const std::string& utf8)
{
    if (utf8.empty()) return;
    auto more = Parse(NormalizeNewlines(utf8), defaultColor_);
    spans_.insert(spans_.end(), more.begin(), more.end());
    Layout();
}

void RichText::Clear()
{
    spans_.clear();
    lines_.clear();
}

void RichText::SetAlpha(int a)
{
    alpha_ = (a < 0) ? 0 : (a > 255 ? 255 : a);
}

TTF_Font* RichText::FontFor(int size) const
{
    return TextRender::Get().Font(size > 0 ? size : size_, bold_);
}

Was* RichText::Emote(int id) const
{
    return GetSharedEmote(renderer_, id);
}

Was* RichText::GetSharedEmote(SDL_Renderer* r, int id)
{
    if (id < 0 || id > 999 || !r) return nullptr;

    auto it = EmoteCache().find(id);
    if (it != EmoteCache().end()) return it->second;
    if (EmoteMiss().count(id)) return nullptr;

    char rel[64];
    snprintf(rel, sizeof(rel), "gires/emote/%02d.tca", id);
    std::vector<uint8_t> buf;
    bool got = ResLoadLooseFirst(rel, buf, nullptr) && !buf.empty();

    Was* w = nullptr;
    if (got)
    {
        w = new Was();
        if (!w->LoadFromMemory(r, buf.data(), (int)buf.size()))
        {
            delete w;
            w = nullptr;
        }
    }
    if (!w)
    {
        EmoteMiss().insert(id);
        return nullptr;
    }
    // lua：tca:取动画(1):播放(true) + 置中心(-资源.x, -资源.y+高度)
    // 帧率统一由这里设定，聊天框和表情窗共用同一对象，不可能再出现两套节奏。
    w->SetFrameTime(kEmoteFrameMs);
    w->SetAnchor(Was::Anchor::FrameBottomKey);
    w->SetIgnoreTransform(true);
    w->SetLoop(true);
    {
        char tag[64];
        snprintf(tag, sizeof(tag), "emote/%02d", id);   // GDXY2_ANIMTRACE 用
        w->SetTag(tag);
    }
    w->Play();
    EmoteCache()[id] = w;
    return w;
}

void RichText::UpdateSharedEmotes()
{
    // 全局唯一节拍：每渲染帧调用一次，所有表情（聊天框、表情窗、气泡）一起推进。
    // 对齐 lua 的 资源层.emote：一份动画、一处更新，不存在"谁多推一帧"。
    for (auto& kv : EmoteCache())
        if (kv.second) kv.second->Update();
}

void RichText::Layout()
{
    lines_.clear();
    if (spans_.empty())
        return;

    TTF_Font* base = FontFor(0);
    int baseH = base ? TTF_FontHeight(base) : size_;

    Line cur;
    cur.h = baseH;
    int x = 0;
    int curFontH = baseH;
    int curEmoteH = 0;

    auto flushLine = [&]() {
        cur.w = x;
        lines_.push_back(cur);
        cur = Line();
        cur.h = baseH;
        x = 0;
        curFontH = baseH;
        curEmoteH = 0;
    };

    auto recomputeH = [&]() {
        cur.h = curFontH > curEmoteH ? curFontH : curEmoteH;
    };

    auto placeText = [&](const std::string& s, int size, Uint32 color,
                         bool underline, bool blink, const std::string& cb) {
        if (s.empty()) return;
        int useSize = size > 0 ? size : size_;
        TTF_Font* f = FontFor(useSize);
        int w = 0, h = 0;
        w = MeasureStr(f, s, &h);
        Piece p;
        p.x = x;
        p.w = w;
        p.h = h > 0 ? h : curFontH;
        p.text = s;
        p.color = color;
        p.underline = underline;
        p.blink = blink;
        p.size = useSize;
        p.cb = cb;
        cur.pieces.push_back(p);
        x += w;
    };

    for (const Span& sp : spans_)
    {
        // ---- 表情段 ----
        if (sp.emote >= 0)
        {
            Was* e = Emote(sp.emote);
            if (!e) {                       // lua：表情不存在则不显示
                if (sp.newline) flushLine();
                continue;
            }
            // 排版按"所有帧的最大宽高"预留位置：帧宽在 30/34 间变，用当前帧宽会让后面的字
            // 一会儿被压、一会儿留空（lua 是排版那一刻取当前帧，视觉上同样会跳，这里取最稳的）
            int w = 0, h = 0;
            for (int fi = 0; fi < e->GetFrameCount(); ++fi)
            {
                const WasFrame* fr = e->GetFrame(fi);
                if (!fr) continue;
                if (fr->width > w) w = fr->width;
                if (fr->height > h) h = fr->height;
            }
            if (w <= 0) w = e->GetWidth();
            if (h <= 0) h = e->GetHeight();
            if (x + w > width_)
                flushLine();
            if (x + w <= width_)
            {
                Piece p;
                p.x = x;
                p.w = w;
                p.h = h;
                p.emote = sp.emote;
                p.color = sp.color;
                p.blink = sp.blink;
                p.cb = sp.cb;
                p.size = sp.fontSize;
                cur.pieces.push_back(p);
                x += w;
                if (h > curEmoteH) curEmoteH = h;
                recomputeH();
            }
            if (sp.newline) flushLine();
            continue;
        }

        // ---- 文本段 ----
        if (sp.fontSize > 0)
        {
            curFontH = sp.fontSize;
            recomputeH();
        }
        if (sp.text.empty())
        {
            if (sp.newline) flushLine();
            continue;
        }

        TTF_Font* f = FontFor(sp.fontSize);
        std::string remain = sp.text;

        while (!remain.empty())
        {
            int wRem = MeasureStr(f, remain);
            if (x + wRem <= width_)
            {
                placeText(remain, sp.fontSize, sp.color, sp.underline, sp.blink, sp.cb);
                remain.clear();
                if (sp.newline || x >= width_) flushLine();
                break;
            }

            int avail = width_ - x;
            std::string head, tail;
            SplitByWidth(f, remain, avail, &head, &tail);

            if (head.empty())
            {
                if (x == 0)
                {
                    // 单个字比整行还宽：强行放一个字，避免死循环（lua 这里会打印"宽度过小"）
                    size_t len = Utf8Len(remain, 0);
                    head = remain.substr(0, len);
                    tail = remain.substr(len);
                }
                else
                {
                    flushLine();
                    continue;
                }
            }

            placeText(head, sp.fontSize, sp.color, sp.underline, sp.blink, sp.cb);
            flushLine();
            remain = tail;

            if (remain.empty())
            {
                if (sp.newline) flushLine();
                break;
            }
        }
    }

    flushLine();

    // 行 y：lua 是逐行累加（line.y = 行底）
    int y = 0;
    for (Line& l : lines_)
    {
        y += l.h;
        l.y = y;
        y += spacing_;
    }
}

void RichText::Update(float dt)
{
    // 表情动画已改成全局节拍（RichText::UpdateSharedEmotes，每帧一次），
    // 这里只保留与文本自身有关的东西；不再由每条消息各推一次表情，
    // 否则 10 条聊天消息 × 每帧会把同一套表情推进多次，快慢都不对。
    (void)dt;
}

// lua 文本.lua 的 显示：每帧 b 自增，b>30 隐藏、b>60 归零 → 一个周期约 60 帧（≈1 秒），
// 前半亮、后半灭；且所有文本共用同一节奏（不是按对象各自计时）。
// 这里直接用毫秒时钟取周期，保证同屏所有 #b 字段同步闪。
bool RichText::BlinkOn()
{
    const Uint32 kPeriodMs = 1000;
    return (SDL_GetTicks() % kPeriodMs) < (kPeriodMs / 2);
}

RichText::TexRec* RichText::TextTex(const std::string& text, Uint32 color, bool underline, int size) const
{
    if (!renderer_ || text.empty()) return nullptr;

    int useSize = size > 0 ? size : size_;
    char head[64];
    snprintf(head, sizeof(head), "%d|%d|%d|%06X|", useSize, bold_ ? 1 : 0,
             underline ? 1 : 0, (unsigned)(color & 0xFFFFFF));
    std::string key = std::string(head) + text;

    auto it = TexCache().find(key);
    if (it != TexCache().end()) return &it->second;

    if (TexCache().size() > 900)
        ClearTexCache();          // 聊天文本会不断新增，给个上限兜底

    TexRec rec;
    TTF_Font* f = TextRender::Get().Font(useSize, bold_);
    if (f)
    {
        Uint32 prev = TTF_GetFontStyle(f);
        bool wantU = underline;
        Uint32 style = (bold_ ? TTF_STYLE_BOLD : TTF_STYLE_NORMAL);
        if (wantU) style |= TTF_STYLE_UNDERLINE;
        if (style != prev) TTF_SetFontStyle(f, style);

        SDL_Color c;
        c.r = (Uint8)((color >> 16) & 0xFF);
        c.g = (Uint8)((color >> 8) & 0xFF);
        c.b = (Uint8)(color & 0xFF);
        c.a = 255;

        SDL_Surface* s = TTF_RenderUTF8_Blended(f, text.c_str(), c);
        if (s)
        {
            rec.tex = SDL_CreateTextureFromSurface(renderer_, s);
            rec.w = s->w;
            rec.h = s->h;
            SDL_FreeSurface(s);
        }
        if (style != prev) TTF_SetFontStyle(f, prev);   // 恢复共享字体样式
    }

    TexCache()[key] = rec;
    return &TexCache()[key];
}

void RichText::Draw(SDL_Renderer* r, int x, int y) const
{
    if (!r) return;

    bool blinkOn = BlinkOn();

    // #b 闪烁：前半个周期正常亮度，后半个周期【变暗但仍可见】（不是整段消失）
    const Uint8 kDimAlpha = 120;

    const int baseAlpha = (alpha_ < 0) ? 0 : (alpha_ > 255 ? 255 : alpha_);

    for (const Line& l : lines_)
    {
        for (const Piece& p : l.pieces)
        {
            Uint8 alpha = (Uint8)baseAlpha;
            if (p.blink && !blinkOn) alpha = (Uint8)((int)baseAlpha * kDimAlpha / 255);

            if (p.emote >= 0)
            {
                Was* e = Emote(p.emote);
                if (e) e->RenderEx(r, x + p.x, y + l.y, 1.0f, alpha);   // 底边对齐
                continue;
            }

            TexRec* t = TextTex(p.text, p.color, p.underline, p.size);
            if (!t || !t->tex) continue;
            SDL_Rect dst = { x + p.x, y + l.y - p.h, t->w, t->h };
            SDL_SetTextureAlphaMod(t->tex, alpha);
            SDL_RenderCopy(r, t->tex, nullptr, &dst);
        }
    }
}

void RichText::Measure(int* w, int* h) const
{
    int maxW = 0, total = 0;
    for (const Line& l : lines_)
    {
        if (l.w > maxW) maxW = l.w;
        total += l.h + spacing_;
    }
    if (total >= spacing_) total -= spacing_;
    if (w) *w = maxW;
    if (h) *h = total;
}

int RichText::TotalHeight() const
{
    int total = 0;
    for (const Line& l : lines_)
        total += l.h + spacing_;
    return total;
}

// 超链接/回调段命中：几何和 Draw 完全一致（文字块占 [l.y - p.h, l.y)，横向 [p.x, p.x + p.w)）
bool RichText::HitLink(int lx, int ly, std::string* out) const
{
    if (out) out->clear();
    for (const Line& l : lines_)
    {
        for (const Piece& p : l.pieces)
        {
            if (p.emote >= 0 || p.cb.empty()) continue;
            int top = l.y - p.h;
            if (getenv("GDXY2_LINKDEBUG"))
                Log("[LINK] cb=%s rect=%d,%d %dx%d (lx=%d ly=%d)\n",
                    p.cb.c_str(), p.x, top, p.w, p.h, lx, ly);
            if (lx >= p.x && lx < p.x + p.w && ly >= top && ly < l.y)
            {
                if (out) *out = p.cb;
                return true;
            }
        }
    }
    return false;
}
