#pragma once
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include "Image.h"
#include <string>
#include <vector>


class TextBox {
public:
    TextBox(TTF_Font* font, const SDL_Color& color, int width, int height, int caretWidth = 2);
    ~TextBox();

    // ---- 文本操作 ----
    void SetText(const std::string& utf8);
// 程序追加（表情 "#id"、插入道具名等）：照 lua 的 添加文本 直接拼，不吃 maxLen；
// 框宽塞不下时从头部裁，保证刚追加的尾部一定看得见。
void AppendText(const std::string& utf8);
    void Clear();
    void SetHintText(const std::string& s);
    void SetDefaultText(const std::string& s, const SDL_Color& c);
    void SetMaxLength(int n);                 // 字符数上限；0 = 不限（还有框宽保护兜底）
    const std::string& GetText() const;
    Image* GetCaretImage() { return caret_; }

    // ---- 新增：密码模式 ----
    void SetPasswordMode(bool on, char mask = '*');
    // ---- 密码模式字符策略：asciiOnly=禁中文/全角，masked=是否星号遮蔽，mask=星号字符 ----
    void SetPasswordPolicy(bool asciiOnly, bool masked = true, char mask = '*');
    bool IsPasswordAsciiOnly() const { return passwordAsciiOnly_; }
    bool IsPasswordMode() const { return passwordMode_; }

    // ---- 新增：@ 自动补全 ----
    // ---- 半角模式：只允许字母 / 数字 / 半角符号（ASCII 0x20~0x7E），中文和全角字符一律拒绝 ----
    void SetAsciiOnly(bool on);
    bool IsAsciiOnly() const { return asciiOnly_; }

    void SetAutoComplete(bool on) { autoComplete_ = on; }
    void SetEmailDomains(std::vector<std::string> domains) { emailDomains_ = std::move(domains); }

    // ---- 新增：框位置（供 HandleEvent 用鼠标命中判定）----
    void SetPosition(int x, int y) { bounds_.x = x; bounds_.y = y; }
    // 改框宽（窗口分辨率变化时按屏幕自适应，避免框压到右下按钮条挡住点击）
    void SetWidth(int w) { if (w > 0) bounds_.w = w; }

    bool HandleEvent(const SDL_Event& e);
    void Update(float dt);
    void Draw(SDL_Renderer* r, int x, int y);

    float GetCaretX() const { return caretX_; }
    const SDL_Rect& GetBounds() const { return bounds_; }
    void SetDigitsOnly(bool on, bool allowLeadingMinus = false);
    bool IsDigitsOnly() const { return digitsOnly_; }

    // ---- 焦点（默认 true，保持老代码"谁都能吃键"的行为不变，由调用方切换）----
    // 全局单焦点：任意一个 TextBox 拿到焦点时，之前持焦点的框会自动失焦，
    // 避免主界面聊天输入框和窗口里的输入框同时吃键/互相抢焦点。
    void SetFocused(bool on);
    bool IsFocused() const { return focused_; }
    // 让当前持有焦点的框失焦（鼠标点到窗口上时由主循环调用）。
    static void ClearActiveFocus();

private:
    // ---- 新增：数字模式 ----
    bool digitsOnly_ = false;          // 仅允许输入数字
    bool allowNegative_ = false;       // 是否允许一个前导 '-'（可选，默认关）
    std::vector<std::string> chars_;
    std::string cachedText_;
    void RebuildText();

    Image* caret_ = nullptr;
    float  caretX_ = 0;
    bool   caretVisible_ = true;
    float  blinkInterval_ = 0.6f;
    float  blinkTimer_ = 0.0f;
    Uint32 blinkLastTick_ = 0;   // 上次推进闪烁用的真实时钟（ms）；Draw/Update 共用，幂等

    TTF_Font*  font_ = nullptr;
    SDL_Color  color_{ 255, 255, 255, 255 };
    SDL_Color  hintColor_{ 160, 160, 160, 255 };
    SDL_Color  defaultColor_{ 255, 255, 255, 255 };

    SDL_Rect bounds_{ 0, 0, 0, 0 };
    int maxLen_ = 0;
    std::string hintText_;
    std::string defaultText_;
    bool usingDefault_ = false;

    // ---- 新增：光标位置 & 选择 ----
    int caretPos_ = 0;      // 光标在 chars_ 中的插入位置 [0, chars_.size()]
    int selAnchor_ = -1;    // 选择锚点，-1 表示无选择
    int selFocus_ = -1;     // 选择焦点
    bool selecting_ = false;// 鼠标是否按下拖动中

    // ---- 新增：密码 ----
    bool asciiOnly_ = false;           // 半角模式：只收 ASCII，禁中文/全角
    bool focused_ = true;              // 是否有焦点：无焦点时不处理键盘事件
    bool passwordMode_ = false;
    char maskChar_ = '*';
    bool passwordAsciiOnly_ = true;    // 密码框默认禁中文/全角（修「密码框能打中文」）
    bool overflowGuard_    = true;     // 内容超出框宽就不再接收，避免文字画到框外

    // ---- 新增：@ 自动补全 ----
    bool autoComplete_ = false;
    std::vector<std::string> emailDomains_ = {
        "gmail.com", "qq.com", "163.com", "126.com", "outlook.com",
        "hotmail.com", "yahoo.com", "icloud.com", "foxmail.com", "sina.com"
    };
    std::vector<std::string> suggestions_;    // 当前候选
    int  suggestionIndex_ = -1;               // -1 表示无浮层
    bool showSuggestions_ = false;
    SDL_Rect suggestionPanel_{ 0, 0, 0, 0 };
    int  itemHeight_ = 22;

    // ---- 内部工具 ----
    float MeasureRange(int from, int to) const;   // 测量 [from,to) 的像素宽（密码用掩码度量）
    int   HitTestCharX(int localX) const;         // 像素 -> 字符索引
    void  RefreshSuggestions();                   // 重新计算候选
    void  ApplySuggestion(int idx);               // 应用某条候选
    void  SetCaret(int pos, bool keepSel);
    void  AdvanceBlink();                         // 按真实时间推进光标闪烁（无 Update 的窗口也能闪）
    void  NormalizeSelection();                   // 只做越界保护，不再交换起点/终点
    void  GetSelRange(int& a, int& b) const;      // 有序选区 [a,b)：a==b 表示没选中
    void  DrawSuggestions(SDL_Renderer* r, int x, int y); // 画浮层
    bool  AsciiStrict() const;                    // 统一判定：半角模式 或 密码框禁中文
    bool  OverWidth() const;                      // 当前内容是否已塞不下（框宽 - 8 内边距）
    void  ClampToWidth();                         // 从尾部裁到刚好塞下
};