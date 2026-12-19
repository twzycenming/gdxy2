#include "TextBox.h"
#include "ImageRenderer.h"
#include "gge_utf8.h"
#include <cctype>

// 判断一个 UTF-8 字符是否为 ASCII 数字 '0'-'9'
static bool IsDigitChar(const std::string& c) {
    return c.size() == 1 && c[0] >= '0' && c[0] <= '9';
}

// 全局唯一持焦输入框：任一 TextBox 置聚焦时自动把旧的失焦
static TextBox* sActiveFocus = nullptr;

// ---------------- 构造/析构 ----------------
TextBox::TextBox(TTF_Font* font, const SDL_Color& color, int width, int height, int caretWidth)
    : font_(font), color_(color)
{
    bounds_.w = width;
    bounds_.h = height;
    // 光标高度取框高的 2/3，看起来更接近系统输入框
    int caretH = height * 2 / 3;
    if (caretH < 6) caretH = 6;
    caret_ = Image::CreateEmpty(caretWidth, caretH, Argb(255,255,255,255));
    caret_->SetFilter(false);
    caret_->SetBlend(SDL_BLENDMODE_BLEND);

    if (font_) {
        // 下拉每行高度略大于字高
        itemHeight_ = TTF_FontHeight(font_) + 4;
    }

    RebuildText();
}

TextBox::~TextBox() {
    if (sActiveFocus == this) sActiveFocus = nullptr;
#if defined(GDXY2_ANDROID)
    // 输入框没了就把软键盘收起来，避免残留在别的界面上
    if (focused_) SDL_StopTextInput();
#endif
    if (caret_) { caret_->Release(); caret_ = nullptr; }
}

// ---------------- 内容操作 ----------------
// 半角字符判定：单字节且是可打印 ASCII（0x20~0x7E）
// 中文、全角标点、全角数字都是多字节，一律判为不合格
static bool IsAsciiChar(const std::string& c) {
    if (c.size() != 1) return false;
    unsigned char b = (unsigned char)c[0];
    return b >= 0x20 && b <= 0x7E;
}

// ---------------- 半角模式 ----------------
void TextBox::SetAsciiOnly(bool on) {
    asciiOnly_ = on;
    if (!asciiOnly_) return;

    // 打开时把已有的中文 / 全角字符剔掉
    std::vector<std::string> kept;
    kept.reserve(chars_.size());
    for (size_t i = 0; i < chars_.size(); ++i) {
        if (IsAsciiChar(chars_[i])) kept.push_back(chars_[i]);
    }
    chars_.swap(kept);
    if (caretPos_ > (int)chars_.size()) caretPos_ = (int)chars_.size();
    RebuildText();
    RefreshSuggestions();
}

void TextBox::SetText(const std::string& utf8) {
    chars_.clear();

    std::vector<std::string> tmp;
    UTF8SplitInto(utf8, tmp);

    if (digitsOnly_) {
        bool minusUsed = false;
        for (size_t i = 0; i < tmp.size(); ++i) {
            const std::string& c = tmp[i];
            if (IsDigitChar(c)) {
                chars_.push_back(c);
                if (maxLen_ > 0 && (int)chars_.size() >= maxLen_) break;
            } else if (allowNegative_ && !minusUsed && chars_.empty() && c == "-") {
                chars_.push_back(c);
                minusUsed = true;
            }
        }
    } else {
        for (size_t i = 0; i < tmp.size(); ++i) {
            if (maxLen_ > 0 && (int)chars_.size() >= maxLen_) break;
            if (AsciiStrict() && !IsAsciiChar(tmp[i])) continue;  // 半角或密码框禁中文
            chars_.push_back(tmp[i]);
        }
    }

    ClampToWidth();                  // 程序塞进来的超长文本按框宽裁掉
    caretPos_ = (int)chars_.size();   // 光标放到末尾
    RebuildText();
    RefreshSuggestions();
}

// 程序追加文本（表情 "#id" 这类）：lua GUI:取输入焦点():添加文本 是纯拼接，不受输入框字数上限限制。
// 这里照 lua 拼接，但框宽塞不下时从【头部】裁 —— 保证刚追加的尾部一定可见（SetText 是从尾部裁，
// 追加内容会被整段裁没，这正是"表情点进去了但输入框里什么都没多"的成因）。
void TextBox::AppendText(const std::string& utf8) {
    std::vector<std::string> tmp;
    UTF8SplitInto(utf8, tmp);
    for (size_t i = 0; i < tmp.size(); ++i) {
        if (AsciiStrict() && !IsAsciiChar(tmp[i])) continue;
        chars_.push_back(tmp[i]);
    }
    if (overflowGuard_ && bounds_.w > 0) {
        float limit = (float)(bounds_.w - 8);
        while (!chars_.empty() && MeasureRange(0, (int)chars_.size()) > limit) {
            chars_.erase(chars_.begin());
        }
    }
    caretPos_ = (int)chars_.size();
    RebuildText();
    RefreshSuggestions();
}

// 半角限制：显式半角模式，或密码框要求禁中文（两者任一成立就只收 ASCII）
bool TextBox::AsciiStrict() const {
    return asciiOnly_ || (passwordMode_ && passwordAsciiOnly_);
}

// 当前内容是否已经塞不下（留 8px 内边距；密码模式按掩码宽度算）
bool TextBox::OverWidth() const {
    if (!overflowGuard_ || bounds_.w <= 0) return false;
    return MeasureRange(0, (int)chars_.size()) > (float)(bounds_.w - 8);
}

// 从尾部裁到刚好塞得下（给 SetText 这种整段赋值用）
void TextBox::ClampToWidth() {
    if (!overflowGuard_ || bounds_.w <= 0) return;
    float limit = (float)(bounds_.w - 8);
    while (!chars_.empty() && MeasureRange(0, (int)chars_.size()) > limit) {
        chars_.pop_back();
        if (caretPos_ > (int)chars_.size()) caretPos_ = (int)chars_.size();
    }
    RebuildText();
}

// ---------------- 字符数上限 ----------------
void TextBox::SetMaxLength(int n) {
    maxLen_ = n;
    if (n > 0 && (int)chars_.size() > n) {          // 改小上限时立即裁掉多出来的
        chars_.resize(n);
        if (caretPos_ > n) caretPos_ = n;
        RebuildText();
        RefreshSuggestions();
    }
}

// ---------------- 密码模式 ----------------
void TextBox::SetPasswordMode(bool on, char mask) {
    passwordMode_ = on;
    maskChar_     = mask;

    if (on && passwordAsciiOnly_) {                 // 进入密码模式：把已有中文/全角清掉
        std::vector<std::string> kept;
        kept.reserve(chars_.size());
        for (size_t i = 0; i < chars_.size(); ++i) {
            if (IsAsciiChar(chars_[i])) kept.push_back(chars_[i]);
        }
        chars_.swap(kept);
        if (caretPos_ > (int)chars_.size()) caretPos_ = (int)chars_.size();
    }

    RebuildText();
    RefreshSuggestions();
}

// 密码模式字符策略：一次设定「是否禁中文/全角 + 是否星号遮蔽 + 星号字符」
void TextBox::SetPasswordPolicy(bool asciiOnly, bool masked, char mask) {
    passwordAsciiOnly_ = asciiOnly;
    SetPasswordMode(masked, mask);                  // 复用：遮蔽开关 + 存量中文清理
}

void TextBox::Clear() {
    chars_.clear();
    RebuildText();
}

void TextBox::SetHintText(const std::string& s)   { hintText_ = s; }
void TextBox::SetDefaultText(const std::string& s, const SDL_Color& c) {
    defaultText_ = s;
    defaultColor_ = c;
}

const std::string& TextBox::GetText() const { return cachedText_; }

void TextBox::RebuildText() {
    cachedText_.clear();
    for (const auto& c : chars_) cachedText_ += c;

    if (chars_.empty()) caretPos_ = 0;
    if (caretPos_ < 0) caretPos_ = 0;
    if (caretPos_ > (int)chars_.size()) caretPos_ = (int)chars_.size();

    caretX_ = MeasureRange(0, caretPos_);

    caretVisible_ = true;
    blinkTimer_ = 0;
    blinkLastTick_ = SDL_GetTicks();
}

    // ---- 新增：数字模式 ----
void TextBox::SetDigitsOnly(bool on, bool allowLeadingMinus) {
    digitsOnly_    = on;
    allowNegative_ = on && allowLeadingMinus;

    if (!digitsOnly_) return;

    std::vector<std::string> kept;
    kept.reserve(chars_.size());
    bool minusUsed = false;

    for (size_t i = 0; i < chars_.size(); ++i) {
        const std::string& c = chars_[i];
        if (IsDigitChar(c)) {
            kept.push_back(c);
        } else if (allowNegative_ && !minusUsed && kept.empty() && c == "-") {
            kept.push_back(c);
            minusUsed = true;
        }
        // 其它字符丢弃
    }

    chars_.swap(kept);

    if (caretPos_ > (int)chars_.size()) caretPos_ = (int)chars_.size();
    RebuildText();
    RefreshSuggestions();
}
// 在光标前扫描最后一个 '@' 与其后已输入的片段，作为前缀过滤候选
void TextBox::RefreshSuggestions() {
    suggestions_.clear();
    suggestionIndex_ = -1;
    showSuggestions_ = false;
    if (!autoComplete_ || passwordMode_ || digitsOnly_) return;

    int pos = caretPos_;
    // 光标前一个字符起往前扫描，找当前是否在一个 @ 片段中
    int at = -1;
    for (int i = pos - 1; i >= 0; --i) {
        const std::string& c = chars_[i];
        if (c == "@") { at = i; break; }
        // 遇到空白就中断（@ 之前不能有空格）
        if (c == " " || c == "\t" || c == "\n") break;
    }
    if (at < 0) return;

    // 收集 @ 之后已经输入的字符（不含 @，到光标为止）
    std::string prefix;
    for (int i = at + 1; i < pos; ++i) prefix += chars_[i];

    // 前缀只允许字母/数字/./-
    for (char c : prefix) {
        if (!(isalnum((unsigned char)c) || c == '.' || c == '-' || c == '_'))
            return;
    }

    std::string lowPrefix = prefix;
    for (auto& c : lowPrefix) c = (char)tolower((unsigned char)c);

    for (const auto& d : emailDomains_) {
        std::string lowD = d;
        for (auto& c : lowD) c = (char)tolower((unsigned char)c);
        if (lowD.rfind(lowPrefix, 0) == 0) {   // 前缀匹配
            suggestions_.push_back(d);
        }
    }
    if (suggestions_.empty()) return;

    showSuggestions_ = true;
    suggestionIndex_ = 0;
}

// 应用候选：把 '@' 到光标之间的片段替换为 "@" + 候选域名
void TextBox::ApplySuggestion(int idx) {
    if (idx < 0 || idx >= (int)suggestions_.size()) return;

    // 找到当前片段起点的 '@'
    int pos = caretPos_;
    int at = -1;
    for (int i = pos - 1; i >= 0; --i) {
        if (chars_[i] == "@") { at = i; break; }
        if (chars_[i] == " " || chars_[i] == "\t" || chars_[i] == "\n") break;
    }
    if (at < 0) { showSuggestions_ = false; return; }

    // 删除 [at+1, pos) 之间的已输入片段（保留 @）
    chars_.erase(chars_.begin() + at + 1, chars_.begin() + pos);
    caretPos_ = at + 1;

    // 插入域名（按 UTF-8 拆成字符添加，方便后续处理）
    std::string insert = suggestions_[idx];
    std::vector<std::string> add;
    UTF8SplitInto(insert, add);
    for (size_t i = 0; i < add.size(); ++i) {
        chars_.insert(chars_.begin() + caretPos_, add[i]);
        ++caretPos_;
    }

    // 清空浮层
    showSuggestions_ = false;
    suggestions_.clear();
    suggestionIndex_ = -1;

    RebuildText();
}

// ---------------- 焦点 ----------------
// 没有焦点时不处理键盘输入，避免多个输入框同时"吃"同一次按键
void TextBox::SetFocused(bool on) {
    if (on) {
        // 全局单焦点：先让之前持焦点的框（例如主界面聊天输入框）失焦。
        // 必须放在 focused_ 同值 early-return 之前：有的框构造默认 focused_=true，
        // 打开时第一次 SetFocused(true) 也要把主输入框的焦点抢过来。
        if (sActiveFocus && sActiveFocus != this)
            sActiveFocus->SetFocused(false);
        if (focused_) {
            sActiveFocus = this;
            return;
        }
        focused_ = true;
        sActiveFocus = this;
        caretVisible_ = true;
        blinkTimer_ = 0.0f;
        blinkLastTick_ = SDL_GetTicks();
#if defined(GDXY2_ANDROID)
        // 安卓：SDLK_* 按键根本不会有（没有实体键盘），文字全靠 SDL_TEXTINPUT，
        // 而 SDL_TEXTINPUT 必须 SDL_StartTextInput() 打开、同时它也是唯一会去
        // 调 Java 侧 showTextInput() 唤起手机输入法的入口。
        // 之前只在场景构造时调过一次，那时窗口都还没拿到焦点，软键盘永远不出现。
        SDL_StartTextInput();
        SDL_Rect r = bounds_;
        SDL_SetTextInputRect(&r);      // 让输入法知道输入框在哪（避免候选窗盖住它）
#endif
        return;
    }

    if (sActiveFocus == this) sActiveFocus = nullptr;
    if (!focused_) return;
    focused_ = false;
    showSuggestions_ = false;
    suggestions_.clear();
    suggestionIndex_ = -1;
    selecting_ = false;
    selAnchor_ = selFocus_ = -1;
    caretVisible_ = false;
#if defined(GDXY2_ANDROID)
    // 失焦就收起软键盘，别让它挡住创建角色页的按钮
    SDL_StopTextInput();
#endif
}

void TextBox::ClearActiveFocus() {
    if (sActiveFocus) sActiveFocus->SetFocused(false);
}

bool TextBox::HandleEvent(const SDL_Event& e) {
    switch (e.type) {

    // ---------------- 文本输入 ----------------
    case SDL_TEXTINPUT: {
        if (!focused_) break;        // 没焦点不接收文字
        std::vector<std::string> incoming;
        UTF8SplitInto(e.text.text, incoming);

        // 若有选中，先删除选中区
        int sa = -1, sb = -1;
        GetSelRange(sa, sb);
        if (sb > sa) {                      // 有选中：左右拖动选中的都算
            chars_.erase(chars_.begin() + sa, chars_.begin() + sb);
            caretPos_ = sa;
            selAnchor_ = selFocus_ = -1;
        }

        // 数字模式：逐个字符过滤
        bool minusAllowedNext = false;
        if (digitsOnly_) {
            // 只有在 allowNegative_ 且当前无任何字符、光标在开头时，'-' 才合法
            minusAllowedNext = allowNegative_ &&
                               chars_.empty() && caretPos_ == 0;
        }

        for (const auto& ch : incoming) {
            if (maxLen_ > 0 && (int)chars_.size() >= maxLen_) break;
            if (AsciiStrict() && !IsAsciiChar(ch)) continue;     // 半角或密码框禁中文：中文/全角直接丢掉

            // ---- 数字模式：过滤 ----
            if (digitsOnly_) {
                if (IsDigitChar(ch)) {
                    // 通过
                } else if (minusAllowedNext && ch == "-") {
                    minusAllowedNext = false;   // 只允许一个前导负号
                } else {
                    continue;                   // 丢弃其它字符
                }
            }

            chars_.insert(chars_.begin() + caretPos_, ch);
            ++caretPos_;
            if (OverWidth()) {                          // 宽度塞不下：撤掉这个字符，后面不再收
                chars_.erase(chars_.begin() + caretPos_ - 1);
                --caretPos_;
                break;
            }
            if (digitsOnly_) minusAllowedNext = false;  // 后续不允许再 '-'（除非还没插入任何东西）
        }

        RebuildText();
        RefreshSuggestions();
        if (showSuggestions_) suggestionIndex_ = suggestions_.empty() ? -1 : 0;
        return true;
    }

    // ---------------- 键盘 ----------------
    case SDL_KEYDOWN: {
        if (!focused_) break;        // 没焦点不处理按键
        const SDL_Keycode k = e.key.keysym.sym;

        // 浮层开着时的按键优先给浮层
        if (showSuggestions_ && !suggestions_.empty()) {
            if (k == SDLK_DOWN) {
                suggestionIndex_ = (suggestionIndex_ + 1) % (int)suggestions_.size();
                return true;
            }
            if (k == SDLK_UP) {
                suggestionIndex_ = (suggestionIndex_ - 1 + (int)suggestions_.size()) % (int)suggestions_.size();
                return true;
            }
            if (k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_TAB) {
                ApplySuggestion(suggestionIndex_);
                return true;
            }
            if (k == SDLK_ESCAPE) {
                showSuggestions_ = false; suggestions_.clear(); suggestionIndex_ = -1;
                return true;
            }
        }

        // ---------------- 剪贴板：Ctrl+A 全选 / Ctrl+C 复制 / Ctrl+X 剪切 / Ctrl+V 粘贴 ----------------
        if (e.key.keysym.mod & KMOD_CTRL) {

            if (k == SDLK_a) {                       // 全选
                selAnchor_ = 0;
                selFocus_  = (int)chars_.size();
                caretPos_  = selFocus_;
                caretX_    = MeasureRange(0, caretPos_);
                return true;
            }

            if (k == SDLK_c || k == SDLK_x) {        // 复制 / 剪切
                int sa = -1, sb = -1;
                GetSelRange(sa, sb);
                if (sb <= sa) { sa = 0; sb = (int)chars_.size(); }   // 没选中就按整段处理
                if (sb > sa) {
                    if (!passwordMode_) {            // 密码框不把明文丢到系统剪贴板
                        std::string plain;
                        for (int i = sa; i < sb; ++i) plain += chars_[i];
                        SDL_SetClipboardText(plain.c_str());
                    }
                    if (k == SDLK_x) {
                        chars_.erase(chars_.begin() + sa, chars_.begin() + sb);
                        caretPos_ = sa;
                        selAnchor_ = selFocus_ = -1;
                        RebuildText();
                        RefreshSuggestions();
                    }
                }
                return true;
            }

            if (k == SDLK_v) {                       // 粘贴
                if (!SDL_HasClipboardText()) return true;
                char* raw = SDL_GetClipboardText();
                if (!raw) return true;
                std::string clip = raw;
                SDL_free(raw);

                std::vector<std::string> incoming;
                UTF8SplitInto(clip, incoming);

                int sa = -1, sb = -1;
                GetSelRange(sa, sb);
                if (sb > sa) {                       // 有选中就先替换掉
                    chars_.erase(chars_.begin() + sa, chars_.begin() + sb);
                    caretPos_ = sa;
                    selAnchor_ = selFocus_ = -1;
                }

                bool minusAllowedNext = false;       // 允许粘贴内容里带一个前导 '-'
                if (digitsOnly_) minusAllowedNext = allowNegative_ && chars_.empty() && caretPos_ == 0;

                for (const auto& ch : incoming) {
                    if (ch == "\n" || ch == "\r") continue;        // 单行输入，丢掉换行
                    if (maxLen_ > 0 && (int)chars_.size() >= maxLen_) break;
                    if (AsciiStrict() && !IsAsciiChar(ch)) continue;  // 半角或密码框禁中文：粘贴里的中文也丢掉
                    if (digitsOnly_) {
                        if (IsDigitChar(ch)) {
                            // 数字放行
                        } else if (minusAllowedNext && ch == "-") {
                            minusAllowedNext = false;
                        } else {
                            continue;                // 非数字字符直接丢弃
                        }
                    }
                    chars_.insert(chars_.begin() + caretPos_, ch);
                    ++caretPos_;
                    if (OverWidth()) {                      // 宽度塞不下就停
                        chars_.erase(chars_.begin() + caretPos_ - 1);
                        --caretPos_;
                        break;
                    }
                    if (digitsOnly_) minusAllowedNext = false;
                }
                RebuildText();
                RefreshSuggestions();
                return true;
            }
        }

        if (k == SDLK_BACKSPACE) {
            int sa = -1, sb = -1;
            GetSelRange(sa, sb);
            if (sb > sa) {                      // 有选中：左右拖动选中的都算
                chars_.erase(chars_.begin() + sa, chars_.begin() + sb);
                caretPos_ = sa;
                selAnchor_ = selFocus_ = -1;
            } else if (caretPos_ > 0) {
                chars_.erase(chars_.begin() + (caretPos_ - 1));
                --caretPos_;
            }
            RebuildText();
            RefreshSuggestions();
            return true;
        }

        if (k == SDLK_DELETE) {
            int sa = -1, sb = -1;
            GetSelRange(sa, sb);
            if (sb > sa) {                      // 有选中：左右拖动选中的都算
                chars_.erase(chars_.begin() + sa, chars_.begin() + sb);
                caretPos_ = sa;
                selAnchor_ = selFocus_ = -1;
            } else if (caretPos_ < (int)chars_.size()) {
                chars_.erase(chars_.begin() + caretPos_);
            }
            RebuildText();
            RefreshSuggestions();
            return true;
        }

        if (k == SDLK_LEFT) {
            bool shift = (e.key.keysym.mod & KMOD_SHIFT);
            if (shift) { if (selAnchor_ < 0) selAnchor_ = caretPos_; }
            else       { selAnchor_ = selFocus_ = -1; }
            SetCaret(caretPos_ - 1, shift);
            if (shift) selFocus_ = caretPos_;
            return true;
        }
        if (k == SDLK_RIGHT) {
            bool shift = (e.key.keysym.mod & KMOD_SHIFT);
            if (shift) { if (selAnchor_ < 0) selAnchor_ = caretPos_; }
            else       { selAnchor_ = selFocus_ = -1; }
            SetCaret(caretPos_ + 1, shift);
            if (shift) selFocus_ = caretPos_;
            return true;
        }
        if (k == SDLK_HOME) { selAnchor_ = selFocus_ = -1; SetCaret(0, false); return true; }
        if (k == SDLK_END)  { selAnchor_ = selFocus_ = -1; SetCaret((int)chars_.size(), false); return true; }

        // 输入框持有焦点时，所有按键都算被输入框吃掉：
        // 普通字母键（如 a/b/g/v/f…）虽然这里不处理文字（文字走 SDL_TEXTINPUT），
        // 也绝不能继续冒泡到主循环当全局调试快捷键。
        return true;
    }

    // ---------------- 鼠标按下：命中框内则定位光标 / 开始选择 ----------------
    case SDL_MOUSEBUTTONDOWN: {
        if (e.button.button != SDL_BUTTON_LEFT) break;
        int mx = e.button.x, my = e.button.y;
        if (mx < bounds_.x || mx >= bounds_.x + bounds_.w) break;
        if (my < bounds_.y || my >= bounds_.y + bounds_.h) break;

        int localX = mx - bounds_.x;
        int idx = HitTestCharX(localX);

        if (e.button.clicks >= 2) {
            // 双击：全选
            selAnchor_ = 0;
            selFocus_ = (int)chars_.size();
            caretPos_ = selFocus_;
            caretX_ = MeasureRange(0, caretPos_);
            selecting_ = false;
            return true;
        }

        selAnchor_ = selFocus_ = idx;
        caretPos_ = idx;
        caretX_ = MeasureRange(0, caretPos_);
        selecting_ = true;
        return true;
    }

    // ---------------- 鼠标拖动：更新选中终点 ----------------
    case SDL_MOUSEMOTION: {
        if (!focused_) break;
        if (!selecting_) break;
        if (!(e.motion.state & SDL_BUTTON_LMASK)) break;
        int localX = e.motion.x - bounds_.x;
        if (localX < 0) localX = 0;
        if (bounds_.w > 0 && localX > bounds_.w) localX = bounds_.w;   // 拖出右边也算选到末尾
        int idx = HitTestCharX(localX);
        selFocus_ = idx;
        caretPos_ = idx;
        caretX_ = MeasureRange(0, caretPos_);
        return true;
    }

    // ---------------- 鼠标松开：结束选择 ----------------
    case SDL_MOUSEBUTTONUP: {
        if (e.button.button == SDL_BUTTON_LEFT) {
            if (selecting_) selecting_ = false;
        }
        // 松开时若在浮层范围内，则应用候选
        if (showSuggestions_ && e.button.button == SDL_BUTTON_LEFT) {
            if (e.button.x >= suggestionPanel_.x && e.button.x < suggestionPanel_.x + suggestionPanel_.w &&
                e.button.y >= suggestionPanel_.y && e.button.y < suggestionPanel_.y + suggestionPanel_.h) {
                int localY = e.button.y - suggestionPanel_.y;
                int idx = localY / itemHeight_;
                if (idx >= 0 && idx < (int)suggestions_.size()) {
                    ApplySuggestion(idx);
                    return true;
                }
            }
        }
        break;
    }
    }

    return false;
}

// 测量 chars_[from, to) 的像素宽度（密码模式按掩码字符测量）
float TextBox::MeasureRange(int from, int to) const {
    if (!font_) return 0.0f;
    if (from < 0) from = 0;
    if (to > (int)chars_.size()) to = (int)chars_.size();
    if (to <= from) return 0.0f;

    std::string s;
    if (passwordMode_) {
        s.assign((size_t)(to - from), maskChar_);
    } else {
        for (int i = from; i < to; ++i) s += chars_[i];
    }
    int w = 0, h = 0;
    TTF_SizeUTF8(font_, s.c_str(), &w, &h);
    return (float)w;
}

// 像素 -> 字符索引（在 chars_ 中，返回值 ∈ [0, chars_.size()]）
int TextBox::HitTestCharX(int localX) const {
    if (localX <= 0) return 0;
    int n = (int)chars_.size();
    for (int i = 0; i < n; ++i) {
        float wLeft  = MeasureRange(0, i);
        float wRight = MeasureRange(0, i + 1);
        float mid    = (wLeft + wRight) * 0.5f;
        if (localX < mid) return i;
    }
    return n;
}

void TextBox::SetCaret(int pos, bool keepSel) {
    if (pos < 0) pos = 0;
    if (pos > (int)chars_.size()) pos = (int)chars_.size();
    caretPos_ = pos;
    if (!keepSel) { selAnchor_ = -1; selFocus_ = -1; }
    caretX_ = MeasureRange(0, caretPos_);
    caretVisible_ = true;
    blinkTimer_ = 0;
    blinkLastTick_ = SDL_GetTicks();
}

void TextBox::NormalizeSelection() {
    // 只做越界保护，绝对不能交换 selAnchor_/selFocus_：
    // 交换会把"拖动起点"改掉，而 Draw 每帧都会调一次，
    // 于是从右往左拖时选区被反复重置 —— 这就是只能从左往右选的根因。
    int n = (int)chars_.size();
    if (selAnchor_ < 0 || selFocus_ < 0) return;
    if (selAnchor_ > n) selAnchor_ = n;
    if (selFocus_ > n) selFocus_ = n;
}

// 有序选区 [a,b)，a==b 表示没选中
void TextBox::GetSelRange(int& a, int& b) const {
    int n = (int)chars_.size();
    if (selAnchor_ < 0 || selFocus_ < 0) { a = -1; b = -1; return; }
    a = (selAnchor_ < selFocus_) ? selAnchor_ : selFocus_;
    b = (selAnchor_ < selFocus_) ? selFocus_ : selAnchor_;
    if (a < 0) a = 0;
    if (b > n) b = n;
    if (b < a) b = a;
}
// ---------------- 每帧 ----------------
// 按真实时间推进光标闪烁：原来只靠 Update(dt) 调用方驱动，窗口里的输入框
// （召唤兽/宠物/给予/交易/帮派/GM 等）的 Update() 没喂 TextBox，光标就一直亮着不闪。
// 改为 Draw() 和 Update() 都可调用，用真实时钟计算且幂等，所有输入框都能正常闪烁。
void TextBox::AdvanceBlink() {
    if (!focused_) { caretVisible_ = false; blinkLastTick_ = 0; return; }

    const Uint32 now = SDL_GetTicks();
    if (blinkLastTick_ == 0) { blinkLastTick_ = now; return; }

    Uint32 elapsedMs = now - blinkLastTick_;
    blinkLastTick_ = now;
    if (elapsedMs > 500) elapsedMs = 500;   // 卡顿/切后台回来时不连续追帧快闪

    blinkTimer_ += (float)elapsedMs / 1000.0f;
    while (blinkTimer_ >= blinkInterval_) {
        blinkTimer_ -= blinkInterval_;
        caretVisible_ = !caretVisible_;
    }
}

void TextBox::Update(float dt) {
    (void)dt;   // 闪烁统一按真实时钟，不受调用方是否每帧喂 dt 影响
    AdvanceBlink();
}

void TextBox::DrawSuggestions(SDL_Renderer* r, int x, int y) {
    int n = (int)suggestions_.size();
    int w = bounds_.w;

    // 每行文本宽度不同则按最长算，简单起见直接用 bounds_.w
    SDL_Rect panel = { x, y + bounds_.h, w, n * itemHeight_ };
    suggestionPanel_ = panel;

    // 面板底
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, 30, 30, 30, 235);
    SDL_RenderFillRect(r, &panel);

    // 边框
    SDL_SetRenderDrawColor(r, 90, 90, 90, 255);
    SDL_RenderDrawRect(r, &panel);

    // 每一条
    for (int i = 0; i < n; ++i) {
        SDL_Rect row = { panel.x, panel.y + i * itemHeight_, panel.w, itemHeight_ };

        if (i == suggestionIndex_) {
            SDL_SetRenderDrawColor(r, 55, 100, 200, 200);
            SDL_RenderFillRect(r, &row);
        }

        SDL_Surface* surf = TTF_RenderUTF8_Blended(font_, suggestions_[i].c_str(), color_);
        if (surf) {
            SDL_Texture* tex = SDL_CreateTextureFromSurface(r, surf);
            if (tex) {
                SDL_Rect dst = { row.x + 6, row.y + (row.h - surf->h) / 2, surf->w, surf->h };
                SDL_RenderCopy(r, tex, nullptr, &dst);
                SDL_DestroyTexture(tex);
            }
            SDL_FreeSurface(surf);
        }
    }
}

void TextBox::Draw(SDL_Renderer* r, int x, int y) {
    // 记录位置（同时保证 HandleEvent 用到的 bounds_ 有效）
    bounds_.x = x;
    bounds_.y = y;

    AdvanceBlink();   // 即使窗口没调用 TextBox::Update，也在绘制前推进光标闪烁

    // 超出框宽的内容一律裁掉，绝不画到框外
    SDL_Rect clip = { x, y, bounds_.w, bounds_.h };
    SDL_RenderSetClipRect(r, &clip);

    // ---------- 1. 底层文本（含 hint/default/密码掩码） ----------
    std::string displayStr;
    SDL_Color   drawColor = color_;
    bool        drawPlaceholder = false;

    if (chars_.empty()) {
        // 有焦点时隐藏提示文字，光标直接落在框内（点一下就看得见）
        if (!focused_ && !defaultText_.empty()) { displayStr = defaultText_; drawColor = defaultColor_; drawPlaceholder = true; }
        else if (!focused_ && !hintText_.empty()){ displayStr = hintText_;   drawColor = hintColor_;  drawPlaceholder = true; }
    } else {
        if (passwordMode_) {
            displayStr.assign(chars_.size(), maskChar_);
        } else {
            displayStr = cachedText_;
        }
    }

    if (!displayStr.empty()) {
        SDL_Surface* surf = TTF_RenderUTF8_Blended(font_, displayStr.c_str(), drawColor);
        if (surf) {
            SDL_Texture* tex = SDL_CreateTextureFromSurface(r, surf);
            if (tex) {
                SDL_Rect dst = { x, y + (bounds_.h - surf->h) / 2, surf->w, surf->h };
                SDL_RenderCopy(r, tex, nullptr, &dst);
                SDL_DestroyTexture(tex);
            }
            SDL_FreeSurface(surf);
        }
    }

    // ---------- 2. 选中高亮（有实际选择时才画） ----------
    int sa = -1, sb = -1;
    GetSelRange(sa, sb);
    if (!drawPlaceholder && sb > sa) {
        float xStart = MeasureRange(0, sa);
        float xEnd   = MeasureRange(0, sb);
        SDL_Rect hl = { x + (int)xStart, y, (int)(xEnd - xStart), bounds_.h };
        SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(r, 60, 120, 220, 110);
        SDL_RenderFillRect(r, &hl);
    }

    // ---------- 3. 光标 ----------
    if (caretVisible_ && caret_) {
        int caretTop = y + (bounds_.h - caret_->GetHeight()) / 2;   // 垂直居中
        ImageRenderer::Draw(r, caret_, (float)(x + (int)caretX_), (float)caretTop, 1.0f, 0);
    }

    SDL_RenderSetClipRect(r, nullptr);   // 关掉裁剪：浮层要画到框下方

    // ---------- 4. @ 自动补全浮层 ----------
    if (showSuggestions_ && !suggestions_.empty()) {
        DrawSuggestions(r, x, y);
    }
}