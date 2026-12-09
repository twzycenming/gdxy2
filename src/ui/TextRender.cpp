#include "TextRender.h"
#include "utils.hpp"

#include <cstdio>
#include <vector>

// ============================================================================
//  TextRender.cpp -- 统一文字渲染（字体缓存 + 纹理缓存 + 对齐 + 颜色标记）
// ============================================================================

TextRender& TextRender::Get()
{
    static TextRender inst;
    return inst;
}

bool TextRender::Init(SDL_Renderer* r)
{
    renderer_ = r;
    if (!TTF_WasInit())
    {
        if (TTF_Init() != 0)
        {
            renderer_ = nullptr;
            return false;
        }
        // LoginScene 析构里有 TTF_Quit()：TTF 重新初始化后，之前缓存下来的字体句柄全部失效
        // （指向已关闭的 TTF_Font）。这里必须把缓存扔掉重开，否则 Font() 会把野句柄发给
        // 调用方，进游戏第一帧就 0xC0000005。注意：已失效的句柄不能再 TTF_CloseFont，直接清表。
        fonts_.clear();
    }
    return Font(16, false) != nullptr;
}

void TextRender::Shutdown()
{
    for (auto& kv : cache_)
    {
        if (kv.second.tex) SDL_DestroyTexture(kv.second.tex);
    }
    cache_.clear();
    for (auto& kv : fonts_)
    {
        if (kv.second) TTF_CloseFont(kv.second);
    }
    fonts_.clear();
    renderer_ = nullptr;
}

TTF_Font* TextRender::Font(int size, bool bold, bool luaFace)
{
    if (!renderer_) return nullptr;
    if (size < 8)  size = 8;
    if (size > 96) size = 96;

    // LoginScene 析构里有 TTF_Quit()，之后再用 TTF 必须先重新初始化，
    // 且旧字体句柄全部失效，缓存要清空重开。
    if (!TTF_WasInit())
    {
        if (TTF_Init() != 0) return nullptr;
        fonts_.clear();
    }

    long long key = ((long long)(luaFace ? 1 : 0) << 20) | (long long)size * 2 + (bold ? 1 : 0);
    auto it = fonts_.find(key);
    if (it != fonts_.end()) return it->second;

    // 默认字面：assets/data/font/sun.ttf（UI 一直用的那份）
    // luaFace：assets/data/font/simsun.ttc —— lua 客户端 __res.MCZ/CWZ（名字、称谓）的字体，
    //   笔画比 sun.ttf 细一档，名字要和 lua 对齐就必须用它（simsun.ttc 的第 0 个字面 = SimSun 宋体）
    const char* face = luaFace ? "font/simsun.ttc" : "font/sun.ttf";
    TTF_Font* f = TTF_OpenFont(ResDataPathGbk(face).c_str(), size);
    if (!f && luaFace) f = TTF_OpenFont(ResDataPathGbk("font/sun.ttf").c_str(), size);   // 兜底
    if (!f) return nullptr;
    if (bold) TTF_SetFontStyle(f, TTF_STYLE_BOLD);
    fonts_[key] = f;
    return f;
}

std::string TextRender::StripMarkup(const std::string& raw, SDL_Color* outColor)
{
    std::string plain;
    plain.reserve(raw.size());
    for (size_t i = 0; i < raw.size(); ++i)
    {
        if (raw[i] == '#' && i + 1 < raw.size())
        {
            SDL_Color c;
            bool hit = true;
            switch (raw[i + 1])
            {
            case 'G': c = SDL_Color{  90, 240,  90, 255 }; break;
            case 'Y': c = SDL_Color{ 255, 230,  90, 255 }; break;
            case 'R': c = SDL_Color{ 255,  90,  90, 255 }; break;
            case 'W': c = SDL_Color{ 240, 230, 190, 255 }; break;
            case 'B': c = SDL_Color{ 120, 200, 255, 255 }; break;
            case 'C': c = SDL_Color{ 110, 235, 235, 255 }; break;   // lua #C 青
            case 'K': c = SDL_Color{  40,  30,  20, 255 }; break;   // lua #K 黑
            case '#': plain += '#'; ++i; hit = false; break;   // "##" 转义
            default:  hit = false; break;
            }
            if (hit)
            {
                if (outColor)
                {
                    c.a = outColor->a;
                    *outColor = c;
                }
                ++i;        // 吃掉颜色码
                continue;
            }
        }
        plain += raw[i];
    }
    return plain;
}

void TextRender::Measure(const std::string& utf8, int size, bool bold, int* w, int* h, bool luaFace)
{
    if (w) *w = 0;
    if (h) *h = 0;
    TTF_Font* f = Font(size, bold, luaFace);
    if (!f) return;
    std::string plain = StripMarkup(utf8);
    int tw = 0, th = 0;
    if (TTF_SizeUTF8(f, plain.c_str(), &tw, &th) != 0) return;
    if (w) *w = tw;
    if (h) *h = th;
}

int TextRender::Width(const std::string& utf8, int size, bool bold, bool luaFace)
{
    int w = 0, h = 0;
    Measure(utf8, size, bold, &w, &h, luaFace);
    return w;
}

std::string TextRender::Key(const std::string& plain, int size, bool bold, Uint32 rgba, bool luaFace) const
{
    char head[80];
    snprintf(head, sizeof(head), "%d|%d|%d|%08X|", size, bold ? 1 : 0, luaFace ? 1 : 0, (unsigned)rgba);
    return std::string(head) + plain;
}

void TextRender::ClearCache()
{
    for (auto& kv : cache_)
    {
        if (kv.second.tex) SDL_DestroyTexture(kv.second.tex);
    }
    cache_.clear();
}

TextRender::Entry* TextRender::Acquire(const std::string& raw, const TextStyle& st)
{
    SDL_Color c = st.color;
    std::string plain = StripMarkup(raw, &c);

    Uint32 rgba = ((Uint32)c.r << 24) | ((Uint32)c.g << 16) | ((Uint32)c.b << 8) | (Uint32)c.a;
    std::string key = Key(plain, st.size, st.bold, rgba, st.luaFace);

    auto it = cache_.find(key);
    if (it != cache_.end()) return &it->second;

    if (cache_.size() > 700) ClearCache();     // 数值每次变都新增 key，给个上限兜底

    Entry e;
    TTF_Font* f = Font(st.size, st.bold, st.luaFace);
    if (f && !plain.empty())
    {
        SDL_Surface* s = TTF_RenderUTF8_Blended(f, plain.c_str(), c);   // 抗锯齿出字
        if (s)
        {
            SDL_SetSurfaceBlendMode(s, SDL_BLENDMODE_BLEND);
            e.tex = SDL_CreateTextureFromSurface(renderer_, s);
            e.w = s->w;
            e.h = s->h;
            SDL_FreeSurface(s);
        }
    }
    cache_[key] = e;
    return &cache_[key];
}

void TextRender::Draw(const std::string& utf8, int x, int y, const TextStyle& st)
{
    if (!renderer_ || utf8.empty()) return;

    Entry* e = Acquire(utf8, st);
    if (!e || !e->tex) return;

    if (st.shadow)
    {
        TextStyle sh = st;
        sh.shadow = false;
        sh.color = SDL_Color{ 0, 0, 0, 255 };
        Entry* e2 = Acquire(utf8, sh);
        if (e2 && e2->tex)
        {
            SDL_Rect d = { x + 1, y + 1, e2->w, e2->h };
            SDL_SetTextureAlphaMod(e2->tex, st.alpha);
            SDL_RenderCopy(renderer_, e2->tex, nullptr, &d);
        }
    }

    SDL_Rect d = { x, y, e->w, e->h };
    SDL_SetTextureAlphaMod(e->tex, st.alpha);
    SDL_RenderCopy(renderer_, e->tex, nullptr, &d);
}
void TextRender::DrawIn(const std::string& utf8, const SDL_Rect& box, const TextStyle& st)
{
    int w = 0, h = 0;
    Measure(utf8, st.size, st.bold, &w, &h, st.luaFace);

    int x = box.x;
    if (st.align == TextAlign::Center)      x = box.x + (box.w - w) / 2;
    else if (st.align == TextAlign::Right)  x = box.x + box.w - w;
    int y = box.y + (box.h - h) / 2;

    Draw(utf8, x, y, st);
}
