#pragma once
// ============================================================================
//  TextRender.h -- 全项目统一的文字渲染层
//
//  解决的老问题：
//    · 字体统一从 assets/data/font/sun.ttf 加载，按字号、粗体缓存：
//      字号写死 16，别的窗口拿不到 14 号 / 粗体；
//    · 每处显示文字都要手写 Render->CreateTexture->DestroyTexture 五步；
//    · 没有测量，没法把数值右对齐到固定列宽（属性窗口的数值列必须用）；
//    · lua 端的 "#G / #Y / #R" 颜色标记在 C++ 里无处解析。
//
//  用法：
//      TextRender::Get().Init(renderer);                 // 进程内一次
//      TTF_Font* f = TextRender::Get().Font(16, true);   // 需要裸字体时（TextBox/BattleMenu）
//      TextRender::Get().Draw("气血 5162", x, y, style);
//      TextRender::Get().DrawIn("#G180", box, style);    // 框内按 align 对齐
// ============================================================================

#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <map>
#include <string>

enum class TextAlign
{
    Left = 0,
    Center,
    Right
};

struct TextStyle
{
    int        size   = 16;                              // 字号：lua 端 F14=14 / F16B=16 粗体
    bool       bold   = false;
    SDL_Color  color  { 240, 230, 190, 255 };
    TextAlign  align  = TextAlign::Left;
    bool       shadow = true;                            // 花纹背景上保证可读（1px 黑描边）
    Uint8      alpha  = 255;
    // true = 用 lua 客户端 data/font/simsun.ttc（SimSun 宋体）渲染；
    //   lua 客户端的名字字体 __res.MCZ = getfont('simsun.ttc', 17)、称谓 CWZ 也是它，
    //   和 sun.ttf 的字重不一样（sun.ttf 笔画明显更粗），地图/战斗里的名字必须走这一档才对得上。
    //   出字统一用 TTF_RenderUTF8_Blended（抗锯齿）。
    bool       luaFace = false;
};

class TextRender
{
public:
    static TextRender& Get();

    bool Init(SDL_Renderer* r);                // 建字体缓存；失败返回 false（文字全不画，不崩）
    void Shutdown();                           // 关字体、销毁纹理缓存

    bool Ready() const { return renderer_ != nullptr; }

    TTF_Font* Font(int size = 16, bool bold = false, bool luaFace = false);  // 按 (字号,粗体,字面) 缓存
    void Measure(const std::string& utf8, int size, bool bold, int* w, int* h, bool luaFace = false);
    int  Width(const std::string& utf8, int size, bool bold, bool luaFace = false);

    void Draw(const std::string& utf8, int x, int y, const TextStyle& st);              // 左上角定位
    void DrawIn(const std::string& utf8, const SDL_Rect& box, const TextStyle& st);     // 框内按 align 对齐

    void ClearCache();

    // lua 的富文本前缀：## 转义，其余 "#G/#Y/#R/#W/#B" 改颜色并从正文里剥掉
    static std::string StripMarkup(const std::string& raw, SDL_Color* outColor = nullptr);

private:
    TextRender() = default;
    TextRender(const TextRender&) = delete;
    TextRender& operator=(const TextRender&) = delete;

    struct Entry
    {
        SDL_Texture* tex = nullptr;
        int w = 0;
        int h = 0;
    };

    Entry*      Acquire(const std::string& raw, const TextStyle& st);
    std::string Key(const std::string& plain, int size, bool bold, Uint32 rgba, bool luaFace) const;

private:
    SDL_Renderer*                        renderer_ = nullptr;
    std::map<long long, TTF_Font*>       fonts_;     // key = 字面(bit20) | size*2 + bold
    std::map<std::string, Entry>         cache_;     // key = 正文+字号+粗体+颜色
};
