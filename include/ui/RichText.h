#pragma once
// ============================================================================
//  RichText.h -- 富文本控件（移植自引擎源码 GGE/文本.lua）
//
//  lua 端主界面左下角"服务器信息"用的就是这套东西：一条消息里能带颜色、换行、
//  下划线、闪烁、表情图、可点击的对象/链接段，并且按像素宽度自动折行。
//  本类把 GGE/文本.lua 的 _Parser（解析）+ _Adjust（排版）+ 显示 三部分搬过来，
//  规则逐条对齐，不自行发明标记。
//
//  标记（与 lua 完全一致）：
//    ##           字面 '#'（转义）
//    #b           切换闪烁（亮 0.5 秒 / 灭 0.5 秒）
//    #cRRGGBB     指定 16 进制颜色（取其后的 6 个字符）
//    #R #G #B #W #Y #K #C   颜色表：
//                   R=FF0000 G=00FF00 B=0000FF W=FFFFFF Y=FFFF00 K=000000 C=00FFFF
//    #n           颜色复位（回默认白 255,255,255）
//    #u           切换下划线
//    #r           换行
//    #F名字14:    字体段（本项目只有 sun.ttf，只认其中字号）
//    #0..#999     表情（gires/emote/NN.tca，最多 3 位数字）
//    #m(回调)文字#m         回调段（点中后得到回调串）
//    #[文字$链接#]                  超链接段（自动带下划线）
//
//  排版（同 _Adjust）：
//    · 逐字符按像素宽度折行，一行放不下就把能放下的前缀排完再续排剩余；
//    · 行高 = 当前字体高（有表情时取表情高）；
//    · 行间距默认 2（聊天列表就是 2）；
//    · 返回内容宽高时末行不加行间距。
//
//  用法：
//    RichText t;  t.SetRenderer(r);  t.SetWidth(340);
//    t.SetText("#Y你进入了#R长安城#n，路上捡到#G100#n两银子");
//    t.Draw(r, x, y);        // y = 内容顶部
// ============================================================================

#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <map>
#include <set>
#include <string>
#include <vector>

class Was;

class RichText
{
public:

    struct Span
    {
        std::string text;         // 文本片段（表情段为空）
        Uint32      color = 0xFFFFFF;
        bool        blink = false;
        bool        underline = false;
        std::string cb;           // #m(...) / #[..$..#] 的回调串
        int         emote = -1;   // >0 表情编号
        bool        newline = false;   // #r
        int         fontSize = 0;      // #F字号（0 = 用控件默认字号）
        int         line = 0;     // 解析后的逻辑行号（调试用）
    };

public:

    RichText();
    ~RichText();

    void SetRenderer(SDL_Renderer* r);
    void SetFont(int size, bool bold = false);
    int  GetFontSize() const { return size_; }
    void SetWidth(int w);                       // 折行宽度（lua 的 self.宽度）
    int  GetWidth() const { return width_; }
    void SetLineSpacing(int s) { spacing_ = s; }
    int  GetLineSpacing() const { return spacing_; }
    void SetDefaultColor(Uint32 rgb) { defaultColor_ = rgb; }

    void SetText(const std::string& utf8);      // lua 置文本：替换全部内容
    void AppendText(const std::string& utf8);   // lua 添加文本：追加一行
    void Clear();                               // 清空内容
    void Update(float dt);                      // 表情动画 + 闪烁计时

    // 整体透明度（0..255）：lua 文本:置透明(v)。战斗喊话气泡 9 秒后按 300/秒 淡出用
    void SetAlpha(int a);
    int  GetAlpha() const { return alpha_; }

    // x/y = 内容左上角；内部按 line.y 往下排
    void Draw(SDL_Renderer* r, int x, int y) const;

    // 内容宽高（不含末行行间距），同 lua 置文本 的返回值
    void Measure(int* w, int* h) const;
    // 含行间距的累计高度（聊天列表按它算每条消息占用）
    int  TotalHeight() const;
    int  LineCount() const { return (int)lines_.size(); }
    bool Empty() const { return spans_.empty(); }

    // ---- 解析器（公开出来方便和 lua 逐条对照 / 自测）----
    static std::vector<Span> Parse(const std::string& raw, Uint32 defaultColor = 0xFFFFFF);
    static bool ColorOf(char code, Uint32* out);

    // ---- 超链接命中（lua 文本 的 回调/超链接段）----
    // lx/ly 是相对【内容左上角】的坐标，也就是 Draw(r, x, y) 里 x/y 对应的坐标系。
    // 命中 #m(回调)文字#m 或 #[显示文字$链接#] 段时返回 true 并把它的 cb 串写到 out。
    bool HitLink(int lx, int ly, std::string* out) const;

    // 退出前必须调用（在 SDL_DestroyRenderer 之前）：把静态缓存里的
    // 文字纹理和表情动画贴图全部就地销毁，否则静态析构发生在 SDL_Quit 之后，
    // SDL_DestroyTexture 拿不到活着的渲染器，进程退出时会卡死。
    static void Shutdown();

private:

    struct Piece
    {
        int         x = 0;         // 相对行首
        int         w = 0;
        int         h = 0;
        std::string text;
        Uint32      color = 0xFFFFFF;
        bool        underline = false;
        bool        blink = false;
        int         emote = -1;
        int         size = 0;      // 该片段的字号（#F 段用）
        std::string cb;
    };

    struct Line
    {
        std::vector<Piece> pieces;
        int w = 0;
        int h = 0;
        int y = 0;                 // 行底（同 lua 的 v.y）
    };

    void Layout();
    TTF_Font* FontFor(int size) const;
    Was* Emote(int id) const;

    struct TexRec { SDL_Texture* tex = nullptr; int w = 0; int h = 0; };
    TexRec* TextTex(const std::string& text, Uint32 color, bool underline, int size) const;

    // 全进程共享的纹理/表情缓存（聊天消息会不断产生新文本，必须统一回收）
    static std::map<std::string, TexRec>& TexCache();
    static void ClearTexCache();

public:
    // ---- 全局表情表（对齐 lua 的 界面.资源层.emote）----
    //  聊天框文本 / Alt+0 表情窗 / 头顶气泡 全部共用同一份动画对象：
    //  同一个 id 只有一套帧，同一时刻画面完全一致，帧率也只有一处（125ms，8fps）。
    static const int kEmoteFrameMs = 125;
    static Was* GetSharedEmote(SDL_Renderer* r, int id);  // 懒加载，循环播放
    static void UpdateSharedEmotes();                     // 每帧调用一次（全局唯一节拍）
    static std::map<int, Was*>& EmoteCache();
    static std::set<int>&        EmoteMiss();

private:

    SDL_Renderer*      renderer_ = nullptr;
    int                size_ = 14;
    bool               bold_ = false;
    int                width_ = 340;
    int                spacing_ = 2;
    Uint32             defaultColor_ = 0xFFFFFF;
    // ---- 闪烁（#b）：全局统一时钟，所有 #b 字段同一节奏亮灭 ----
    static bool BlinkOn();


    std::vector<Span>  spans_;
    std::vector<Line>  lines_;
    int                alpha_ = 255;   // 整体透明度（lua 文本:置透明）
};
