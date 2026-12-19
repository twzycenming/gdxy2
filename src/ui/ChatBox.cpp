// ============================================================================
//  ChatBox.cpp -- 左下角富文本信息面板（对齐 lua 聊天栏 内容区域 + 聊天列表 + 9 个按钮）
//
//  几何（照 lua）：
//    内容区域 350x140，黑 alpha150，锚在屏幕左下，底边 = 屏高 - 25
//    聊天列表 (5,5,340,115)  —— 115 = 面板高 140 - 25（上面留 5，下面 20 给按钮条）
//    9 个按钮 x = 5 + (i-1)*20，贴在面板【底部】一行
//    列表从第 1 行开始往下排（1 条消息就显示在第 1 行），自动滚动时才顶到最新
// ============================================================================

#include "ChatBox.h"
#include "InputScale.h"
#include "MobileSafeArea.hpp"
#include "ui/UiDraw.h"
#include "TextRender.h"
#include "utils.hpp"
#include "core/ItemLibrary.hpp"    // 道具信息浮窗：ItemById / ItemIconRelPath
#include "war/BattleItems.h"       // 战斗道具表：BattleItemById
#include "res/Image.h"             // 道具 120x120 图标
#include "ui/ItemTip.h"            // 统一道具富文本提示框（与 BagWindow 共用）

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

namespace
{
    // 与 BagWindow/AttrWindow 同一套：解包目录（GBK 路径）读原始素材
    bool ReadLooseRes(const char* rel, std::vector<uint8_t>& out)
    {
        std::ifstream in(ResDataPathGbk(rel).c_str(), std::ios::binary);
        if (!in) return false;
        out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        return !out.empty();
    }

    // lua 聊天栏 的 9 个按钮（顺序 = 工具栏下标）
    const char* kBtnTcp[9] = {
        "gires4/经典红木/元件按钮/左键按钮.tcp",
        "gires4/经典红木/元件按钮/上键按钮.tcp",
        "gires4/经典红木/元件按钮/下键按钮.tcp",
        "gires4/经典红木/元件按钮/移动按钮.tcp",
        "gires4/经典红木/元件按钮/加号.tcp",
        "gires4/经典红木/元件按钮/最小化按钮.tcp",
        "gires4/经典红木/元件按钮/频道选择按钮.tcp",
        "gires4/经典红木/元件按钮/滚动按钮.tcp",
        "gires4/经典红木/元件按钮/历史按钮.tcp",
    };

    // 对应 lua 的 按钮:置提示(...)
    const char* kBtnTip[9] = {
        "#Y收起/展开聊天栏", "#Y上滚", "#Y下滚", "#Y移动", "#Y加大",
        "#Y缩小", "#Y频道选择", "#Y滚动开关", "#Y聊天记录",
    };

    // lua 输入框频道（聊天栏.lua 频道控件 列表 + 频道按钮 列表）：
    //   当前 / 队伍 / 帮派 / 世界 / ＧＭ / 私聊，对应服务端聊天前缀图标
    //   （角色\界面.lua 注释表：64游侠 65队伍 66当前 67帮派 68夫妻 69世界 70GM 72私聊）
    const int   kChannelCount = 6;
    const char* kChannelName[kChannelCount] = { "当前", "队伍", "帮派", "世界", "ＧＭ", "私聊" };
    const int   kChannelIcon[kChannelCount] = { 66, 65, 67, 69, 70, 72 };

    const int kBtnH       = 20;   // 按钮条高度（19x20 素材）
    const int kListTopPad = 5;    // 列表上边距
    const int kListBottomPad = 20;// 列表下方留给按钮条
    const int kMaxChatMessages = 100; // 聊天记录最多保留 100 条，超过从最旧开始删

    // ---- 「【系统】」文字前缀 → lua 的系统频道素材图标（#71）-----------------
    //  lua 侧的聊天只有一种形态：`界面信息_聊天('#%d ' .. str)`，即「图标 emote + 空格 + 正文」，
    //  正文里从不写「【系统】」这类文字（lua 提示窗口 = 界面.lua L719 `'#71 ' .. str`）。
    //  本工程早期为了区分来源，在正文前硬拼了 `#Y【系统】#W`，聊天框就多出四个字的文字标记。
    //  这里在唯一入口做一次归一化，所有调用点（main.cpp 的 Add("#Y【系统】#W…")、
    //  任务脚本 NewbieQuest::Say 的整段聊天、AddBattle 的战斗提示…）自动变成素材图标。
    //
    //  逐行规则：
    //    ① 行首若有频道图标 "#NNN "（AddIcon/AddBattle 产生的）→ 丢掉，系统图标接管
    //    ② 保留「【系统】」前面的颜色码（那正是 lua 原文的颜色，如 #Y）
    //    ③ 删掉「【系统】」本身
    //    ④ 紧跟其后的一个回正色码（#W 等，C++ 为了让正文回白才加的）也删掉
    bool IsColorLetter(char c)
    {
        return c == 'R' || c == 'G' || c == 'B' || c == 'W' || c == 'Y' || c == 'K' || c == 'C';
    }

    // 「【xx】」文字标记 → lua 频道图标（角色\界面.lua 注释表：65队伍 67帮派 69世界
    //   70GM 72私聊 73经济 71系统 115战斗）。只在正文开头出现时才替换。
    struct BracketMark { const char* mark; int icon; };
    const BracketMark kBracketMarks[] = {
        { "【系统】", 71 }, { "【帮派】", 67 }, { "【队伍】", 65 }, { "【组队】", 65 },
        { "【世界】", 69 }, { "【GM】", 70 }, { "【ＧＭ】", 70 }, { "【私聊】", 72 },
        { "【交易】", 73 }, { "【经济】", 73 }, { "【战斗】", 115 },
    };

    // 行首是否已经是「#图标号 + 空格」（AddIcon / AddSelfChat 产生的形态）
    bool HasLeadingIcon(const std::string& s)
    {
        if (s.size() < 3 || s[0] != '#') return false;
        size_t q = 1;
        while (q < s.size() && s[q] >= '0' && s[q] <= '9') ++q;
        return q > 1 && q < s.size() && s[q] == ' ';
    }

    // 所有进聊天的正文都补一个图标：已有图标原样保留，否则补系统图标 #71。
    //   lua 侧的聊天只有「图标 emote + 空格 + 正文」一种形态，没有图标就是不合法的一条。
    std::string EnsureIcon(const std::string& line)
    {
        if (line.empty()) return line;
        if (line[0] != '#') return std::string("#71 ") + line;
        if (line.size() > 1 && line[1] == 'r') return line;   // "#r" 是换行标记，不插图标
        return HasLeadingIcon(line) ? line : (std::string("#71 ") + line);
    }

    std::string FixSysLine(const std::string& in)
    {
        std::string s = in;
        if (s.empty()) return s;
        while (!s.empty() && (s.back() == '\r' || s.back() == ' ')) s.pop_back();

        size_t p = 0;
        bool hadIcon = false;
        // ① 行首频道图标 "#数字 "（保持 lua "图标+空格+正文" 的排布）
        if (s[0] == '#')
        {
            size_t q = 1;
            while (q < s.size() && s[q] >= '0' && s[q] <= '9') ++q;
            if (q > 1 && q < s.size() && s[q] == ' ') { p = q + 1; hadIcon = true; }
        }
        // ② 颜色码（可能连续多个）
        const size_t colorStart = p;
        while (p + 1 < s.size() && s[p] == '#' && IsColorLetter(s[p + 1])) p += 2;
        if (p >= s.size()) return s;

        // ③ 正文开头的「【系统】/【帮派】…」换成对应频道图标
        //    （调用方已显式给了频道图标时保留它，只把文字标记吞掉，避免 #115 被 #71 顶掉）
        for (const auto& b : kBracketMarks)
        {
            const size_t len = strlen(b.mark);
            if (s.compare(p, len, b.mark) != 0) continue;
            char head[16];
            snprintf(head, sizeof(head), "#%d ", b.icon);
            std::string out = hadIcon ? s.substr(0, p)
                                      : (std::string(head) + s.substr(colorStart, p - colorStart));
            p += len;
            // ④ 紧跟其后的一个回正色码（#W 等，C++ 为了让正文回白才加的）也删掉
            if (p + 1 < s.size() && s[p] == '#' && IsColorLetter(s[p + 1])) p += 2;
            return out + s.substr(p);
        }
        return s;
    }

    int EventMouseX(const SDL_Event& e, int fallback)
    {
        if (e.type == SDL_MOUSEMOTION) return e.motion.x;
        if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) return e.button.x;
        return fallback;
    }
    int EventMouseY(const SDL_Event& e, int fallback)
    {
        if (e.type == SDL_MOUSEMOTION) return e.motion.y;
        if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) return e.button.y;
        return fallback;
    }
    bool InRect(const SDL_Rect& r, int x, int y)
    {
        return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
    }

    // 注册进来的链接回调（#m(回调) 那种自定义链接走这里；summon: 单独走召唤兽查看）
    ChatBox::LinkHandler g_linkHandler;
    ChatBox::SummonLinkHandler g_summonLinkHandler;
}

void ChatBox::SetLinkHandler(LinkHandler h)
{
    g_linkHandler = std::move(h);
}

void ChatBox::SetSummonLinkHandler(SummonLinkHandler h)
{
    g_summonLinkHandler = std::move(h);
}

ChatBox& ChatBox::Get()
{
    static ChatBox inst;
    return inst;
}

void ChatBox::Init(SDL_Renderer* r, int screenW, int screenH)
{
    r_ = r;
    screenW_ = screenW;
    screenH_ = screenH;
    LoadToolbar();
    // 道具提示底框：与 BagWindow 道具提示用同一张 透明框_2.tcp
    {
        std::vector<uint8_t> bytes;
        if (ReadLooseRes("gires4/经典红木/元件按钮/透明框_2.tcp", bytes))
            linkTipWas_.LoadFromMemory(r_, bytes.data(), bytes.size());
    }
    LayoutRects();
    if (toolbarReady_)
        Log("[CHAT] 面板(%d,%d,%d,%d) 列表(%d,%d,%d,%d) 按钮条起点(%d,%d) 共%d个\n",
            panel_.x, panel_.y, panel_.w, panel_.h,
            list_.x, list_.y, list_.w, list_.h,
            btn_[0].GetRect().x, btn_[0].GetRect().y, kBtnCount);
    else
        Log("[CHAT] 工具栏素材全部缺失，按钮不显示\n");
}

void ChatBox::Resize(int screenW, int screenH)
{
    screenW_ = screenW;
    screenH_ = screenH;
    LayoutRects();
}

void ChatBox::Shutdown()
{
    // 清空消息（RichText 自己只是排版，贴图在共享缓存里，统一由 RichText::Shutdown 回收）
    msgs_.clear();
    bigCache_.clear();
    scroll_ = 0.0f;
    bigScroll_ = 0.0f;

    linkTipOpen_ = false;
    linkTipItemId_ = -1;
    linkTipName_.clear();
    linkTipDesc_.clear();
    if (linkTipIcon_) { linkTipIcon_->Release(); linkTipIcon_ = nullptr; }
    linkTipWas_.Destroy();

    // 工具栏精灵：趁渲染器还在，就地销毁贴图（否则静态析构时 SDL_DestroyTexture 会卡死）
    for (int i = 0; i < kBtnCount; ++i)
        btnSpr_[i].Destroy();
    btnSel_.Destroy();
    bigCloseSpr_.Destroy();
    bigCloseReady_ = false;
    toolbarReady_ = false;
    r_ = nullptr;
}

bool ChatBox::LoadToolbar()
{
    if (toolbarReady_ || !r_) return toolbarReady_;

    std::vector<uint8_t> bytes;
    bool any = false;
    for (int i = 0; i < kBtnCount; ++i)
    {
        if (ReadLooseRes(kBtnTcp[i], bytes) &&
            btnSpr_[i].LoadFromMemory(r_, bytes.data(), bytes.size()))
        {
            btn_[i].InitFromSprite(r_, &btnSpr_[i]);
            any = true;
        }
        else
        {
            Log("[CHAT] 按钮素材缺失: %s\n", kBtnTcp[i]);
        }
    }
    // 滚动按钮 的选中态精灵（lua 多选按钮的 设置按钮精灵3）
    if (ReadLooseRes("gires4/经典红木/元件按钮/禁止按钮.tcp", bytes))
        btnSel_.LoadFromMemory(r_, bytes.data(), bytes.size());

    toolbarReady_ = any;

    for (int i = 0; i < kBtnCount; ++i)
        btn_[i].OnClick = [this, i]() { OnToolbarClick(i); };

    if (toolbarReady_)
    {
        // 移动按钮：lua 左键按下记偏移，按住时 内容区域:置坐标(鼠标 - 偏移)
        btn_[3].OnPress = [this]() {
            int mx = 0, my = 0;
            inputs::Mouse(&mx, &my);
            dragPressed_ = true;
            dragDX_ = mx - panel_.x;
            dragDY_ = my - panel_.y;
        };
        btn_[3].OnHold = [this]() {
            if (!dragPressed_) return;
            int mx = 0, my = 0;
            inputs::Mouse(&mx, &my);
            panel_.x = mx - dragDX_;
            panel_.y = my - dragDY_;
            moved_ = true;
            LayoutRects();
        };
        btn_[3].OnRelease = [this]() { dragPressed_ = false; };
    }
    return toolbarReady_;
}

void ChatBox::LayoutRects()
{
    // lua：聊天控件 高度 = 引擎.高度 - 25，内容区域 350xH 锚在左下
    //      → 面板底边 = 屏幕底 - 25
    panel_.w = 350;
    panel_.h = panelH_;

    if (!moved_)
    {
        // 移动端：面板贴左下角，但最左/最下是刘海与圆角死区，整体右移 SafeLeft()、上移 SafeBottom()
        //   （PC/安卓两者恒为 0，坐标与原来一致）
        panel_.x = ui::SafeLeft();
        panel_.y = screenH_ - 25 - panelH_ - ui::SafeBottom();
    }
    if (panel_.y < 22) panel_.y = 22;
    if (panel_.y + panel_.h > screenH_ - 2) panel_.y = screenH_ - 2 - panel_.h;
    if (panel_.x < 0) panel_.x = 0;
    if (panel_.x + panel_.w > screenW_ - 2) panel_.x = screenW_ - 2 - panel_.w;
    if (panel_.y < 22) panel_.y = 22;

    // 聊天列表 (5,5,340,H-25)：上面 5 留白，下面 20 留给按钮条
    list_.x = panel_.x + 5;
    list_.y = panel_.y + kListTopPad;
    list_.w = panel_.w - 10;
    list_.h = panel_.h - kListTopPad - kListBottomPad;
    if (list_.w < 40) list_.w = 40;
    if (list_.h < 16) list_.h = 16;

    // 9 个按钮：贴在面板底部一行，x = 5 + (i-1)*20
    if (toolbarReady_)
    {
        for (int i = 0; i < kBtnCount; ++i)
        {
            int x = panel_.x + 5 + i * 20;
            int y = panel_.y + panel_.h - kBtnH;
            btn_[i].SetBounds(x, y, i == 3 ? 18 : 19, i == 3 ? 18 : kBtnH);
            if (i == 3) btn_[i].SetPosition(x, y + 1);
        }
    }

    // 大聊天窗（lua 是另开的系统窗口，这里做成游戏内浮窗）
    int bw = std::min(480, screenW_ - 20);
    int bh = std::min(320, screenH_ - 80);
    bigRect_.w = bw;
    bigRect_.h = bh;
    bigRect_.x = screenW_ - bw - 12;
    if (bigRect_.x < 10) bigRect_.x = 10;
    bigRect_.y = 60;
    bigList_.x = bigRect_.x + 10;
    bigList_.y = bigRect_.y + 32;
    bigList_.w = bigRect_.w - 20;
    bigList_.h = bigRect_.h - 44;

    if (bigMode_ != 0) BuildBigCache();
}

void ChatBox::ResetToolbarSprite(int idx)
{
    if (!toolbarReady_ || idx < 0 || idx >= kBtnCount) return;
    if (idx == 7 && btnSel_.GetWidth() > 0)
    {
        // 选中 = 禁止按钮 精灵（lua：多选按钮 选中画 设置按钮精灵3）
        Was* spr = paused_ ? &btnSel_ : &btnSpr_[7];
        SDL_Rect old = btn_[7].GetRect();
        btn_[7].InitFromSprite(r_, spr);
        btn_[7].SetBounds(old.x, old.y, old.w, old.h);
        btn_[7].OnClick = [this]() { OnToolbarClick(7); };
    }
}

void ChatBox::OnToolbarClick(int idx)
{
    Log("[CHAT] 工具栏按钮 %d 点击\n", idx);

    switch (idx)
    {
    case 0:     // 左键按钮：收起 / 展开整条聊天栏（收起时只留这一个按钮）
        //   lua 里这个按钮是"切换聊天窗口"，但聊天窗口另有第 9 个「历史按钮」能打开，
        //   两个按钮功能重复。这里改成收起/展开：手机上左下角常挡视线，
        //   一下收干净，只留自己用来还原。
        collapsed_ = !collapsed_;
        if (collapsed_)
        {
            // 一起收掉：频道菜单、道具浮窗、大聊天窗（否则收起后还挂着一块）
            channelOpen_ = false;
            linkTipOpen_ = false;
            bigMode_ = 0;
            bigCache_.clear();
            bigScroll_ = 0.0f;
            hoverBtn_ = -1;
        }
        Log("[CHAT] 聊天栏 %s\n", collapsed_ ? "已收起" : "已展开");
        break;
    case 1:     // 上键按钮：往上翻（看更早）+ 关自动滚动
        ScrollBy(-(float)list_.h / 2.0f);
        paused_ = true;
        ResetToolbarSprite(7);
        break;
    case 2:     // 下键按钮：往下翻；到底就恢复自动滚动
        ScrollBy((float)list_.h / 2.0f);
        if (scroll_ >= MaxScroll())
        {
            scroll_ = MaxScroll();
            paused_ = false;
            ResetToolbarSprite(7);
        }
        break;
    case 3:     // 移动按钮：由 OnPress/OnHold 拖动
        break;
    case 4:     // 加号：加大 50
    case 5:     // 最小化按钮：缩小 50
    {
        int v = (idx == 4) ? 50 : -50;
        int maxH = screenH_ - 100;
        if (maxH < 50) maxH = 50;
        int nh = panelH_ + v;
        if (nh < 50 || nh > maxH) return;
        int bottom = panel_.y + panel_.h;
        panelH_ = nh;
        moved_ = true;                    // lua：修改高度后 绝对坐标 = true
        panel_.y = bottom - panelH_;      // lua：置坐标(x, y - v)，底边不动
        LayoutRects();
        break;
    }
    case 6:     // 频道选择按钮
        channelOpen_ = !channelOpen_;
        break;
    case 7:     // 滚动按钮（多选）：选中 = 关自动滚动
        paused_ = !paused_;
        if (!paused_) ScrollToBottom();
        ResetToolbarSprite(7);
        break;
    case 8:     // 历史按钮：聊天记录（从最早看）
        bigMode_ = 2;
        BuildBigCache();
        bigScroll_ = 0.0f;
        break;
    default:
        break;
    }
}

void ChatBox::Add(const std::string& markup)
{
    if (markup.empty()) return;
    // 按行拆成独立消息（lua 每条聊天 = 一个 GGE文本 控件），并归一化「【系统】」前缀
    size_t p = 0;
    while (true)
    {
        const size_t q = markup.find('\n', p);
        std::string line = (q == std::string::npos) ? markup.substr(p)
                                                    : markup.substr(p, q - p);
        line = FixSysLine(line);
        line = EnsureIcon(line);      // 没有频道图标的正文统一补系统图标 #71
        if (!line.empty()) AddLine(line);
        if (q == std::string::npos) break;
        p = q + 1;
    }
}

void ChatBox::AddLine(const std::string& markup)
{
    if (markup.empty()) return;

    Msg m;
    m.markup = markup;
    m.rt.SetRenderer(r_);
    m.rt.SetFont(fontSize_, false);
    m.rt.SetWidth(list_.w);
    m.rt.SetLineSpacing(2);              // lua 聊天列表:行间距 = 2
    m.rt.SetText(markup);
    msgs_.push_back(std::move(m));

    if (bigMode_ != 0)                   // 大窗开着：同步一份宽排版
    {
        RichText t;
        t.SetRenderer(r_);
        t.SetFont(fontSize_, false);
        t.SetWidth(bigList_.w);
        t.SetLineSpacing(2);
        t.SetText(markup);
        bigCache_.push_back(std::move(t));
    }

    // 超过 100 条：从最旧的一条开始淘汰，不再像 lua 的 50 条那样整表清空。
    if ((int)msgs_.size() > kMaxChatMessages)
    {
        int drop = (int)msgs_.size() - kMaxChatMessages;
        float removedH = 0.0f;
        for (int i = 0; i < drop; ++i)
            removedH += (float)msgs_[i].rt.TotalHeight() + 2.0f;
        msgs_.erase(msgs_.begin(), msgs_.begin() + drop);
        Log("[CHAT] 超过 %d 条，淘汰最旧 %d 条，当前 %d 条\n",
            kMaxChatMessages, drop, (int)msgs_.size());

        if (!paused_) scroll_ = MaxScroll();
        else
        {
            scroll_ -= removedH;
            if (scroll_ < 0.0f) scroll_ = 0.0f;
            if (scroll_ > MaxScroll()) scroll_ = MaxScroll();
        }
    }

    if ((int)bigCache_.size() > kMaxChatMessages)
    {
        int drop = (int)bigCache_.size() - kMaxChatMessages;
        float removedH = 0.0f;
        for (int i = 0; i < drop; ++i)
            removedH += (float)bigCache_[i].TotalHeight() + 2.0f;
        bigCache_.erase(bigCache_.begin(), bigCache_.begin() + drop);

        if (!paused_) bigScroll_ = std::max(0.0f, BigContentHeight() - (float)bigList_.h);
        else
        {
            bigScroll_ -= removedH;
            float maxBig = BigContentHeight() - (float)bigList_.h;
            if (maxBig < 0.0f) maxBig = 0.0f;
            if (bigScroll_ < 0.0f) bigScroll_ = 0.0f;
            if (bigScroll_ > maxBig) bigScroll_ = maxBig;
        }
    }

    if (!paused_) scroll_ = MaxScroll();  // 自动滚动：顶到最新（底部）
}

void ChatBox::AddIcon(int emoteId, const std::string& markup)
{
    // lua：`界面信息_聊天('#%d ' .. str)` —— 频道图标 + 空格 + 正文
    //   多行正文（任务脚本整段聊天）每行都要带图标，所以逐行加头
    if (markup.empty()) return;
    char head[24];
    snprintf(head, sizeof(head), "#%d ", emoteId);
    size_t p = 0;
    while (true)
    {
        const size_t q = markup.find('\n', p);
        std::string line = (q == std::string::npos) ? markup.substr(p)
                                                    : markup.substr(p, q - p);
        line = FixSysLine(std::string(head) + line);   // 正文自带「【系统】/【帮派】…」时换成对应频道图标
        line = EnsureIcon(line);
        if (!line.empty()) AddLine(line);
        if (q == std::string::npos) break;
        p = q + 1;
    }
}

void ChatBox::AddSystem(const std::string& markup)
{
    AddIcon(kIconSystem, markup);
}

void ChatBox::AddInfo(const std::string& markup)
{
    AddIcon(kIconInfo, markup);
}

void ChatBox::AddBattle(const std::string& markup)
{
    AddIcon(kIconBattle, markup);
}

void ChatBox::AddTrade(const std::string& markup)
{
    AddIcon(kIconEconomy, markup);
}

void ChatBox::AddSelfChat(const std::string& speaker, const std::string& text)
{
    // lua 服务端：`界面信息_聊天('#66 [#[0|nid$nid#]]%s', nid, 名称, 正文)`
    //   图标取当前频道（当前=66 / 队伍=65 / 帮派=67 / 世界=69 / ＧＭ=70 / 私聊=72）
    //   单机没有 nid，链接串用 player:角色名
    int idx = (channel_ >= 0 && channel_ < kChannelCount) ? channel_ : 0;
    char head[32];
    snprintf(head, sizeof(head), "#%d [", kChannelIcon[idx]);
    Add(std::string(head) + "#[" + speaker + "$player:" + speaker + "#]]" + text);
}

void ChatBox::SetChannel(int idx)
{
    if (idx < 0) idx = 0;
    if (idx >= kChannelCount) idx = kChannelCount - 1;
    if (idx == channel_) return;
    channel_ = idx;
    // lua 的频道ID 是 1 基（当前=1 … 私聊=6），日志里按 lua 口径打
    Log("[CHAT] 频道切换 → %s（频道ID %d）\n", kChannelName[idx], idx + 1);
}

void ChatBox::Clear()
{
    msgs_.clear();
    bigCache_.clear();
    scroll_ = 0.0f;
    bigScroll_ = 0.0f;
}

float ChatBox::ContentHeight() const
{
    float total = 0.0f;
    for (size_t i = 0; i < msgs_.size(); ++i)
    {
        total += (float)msgs_[i].rt.TotalHeight();
        if (i + 1 < msgs_.size()) total += 2.0f;
    }
    return total;
}

// scroll_ = 距列表顶部的滚动像素：0 = 第 1 条在第 1 行；MaxScroll = 最新一条贴底
float ChatBox::MaxScroll() const
{
    float m = ContentHeight() - (float)list_.h;
    return m > 0.0f ? m : 0.0f;
}

void ChatBox::ScrollBy(float dy)
{
    scroll_ += dy;
    float mx = MaxScroll();
    if (scroll_ < 0.0f) scroll_ = 0.0f;
    if (scroll_ > mx) scroll_ = mx;
}

void ChatBox::ScrollToBottom()
{
    scroll_ = MaxScroll();
}

void ChatBox::BuildBigCache()
{
    bigCache_.clear();
    for (auto& m : msgs_)
    {
        RichText t;
        t.SetRenderer(r_);
        t.SetFont(fontSize_, false);
        t.SetWidth(bigList_.w);
        t.SetLineSpacing(2);
        t.SetText(m.markup);
        bigCache_.push_back(std::move(t));
    }
}

float ChatBox::BigContentHeight() const
{
    float total = 0.0f;
    for (size_t i = 0; i < bigCache_.size(); ++i)
    {
        total += (float)bigCache_[i].TotalHeight();
        if (i + 1 < bigCache_.size()) total += 2.0f;
    }
    return total;
}

void ChatBox::Update(float dt)
{
    for (auto& m : msgs_)
        m.rt.Update(dt);
    for (auto& t : bigCache_)
        t.Update(dt);
    
    if (toolbarReady_)
        for (int i = 0; i < kBtnCount; ++i)
            btn_[i].Update();            // 移动按钮的 OnHold 靠它驱动

    // iOS 手指兜底：抬起 150ms 后仍没等到鼠标路径的成功点击 → 自己执行
    if (fingerPendBtn_ >= 0 && SDL_GetTicks() - fingerUpTick_ >= 150)
    {
        const int idx = fingerPendBtn_;
        fingerPendBtn_ = -1;
        if (lastBtnClickTick_ < fingerUpTick_)     // 鼠标路径没成功才算兜底生效
        {
            Log("[CHAT] iOS 手指兜底点击按钮 %d\n", idx);
            lastBtnClickTick_ = SDL_GetTicks();
            OnToolbarClick(idx);
        }
    }

    float mx = MaxScroll();
    if (scroll_ > mx) scroll_ = mx;
    if (scroll_ < 0.0f) scroll_ = 0.0f;

    float bmx = BigContentHeight() - (float)bigList_.h;
    if (bmx < 0.0f) bmx = 0.0f;
    if (bigScroll_ > bmx) bigScroll_ = bmx;
    if (bigScroll_ < 0.0f) bigScroll_ = 0.0f;
}

bool ChatBox::MouseInside(int mx, int my) const
{
    if (collapsed_) return false;          // 收起后面板不占位，鼠标全部让给地图
    return InRect(list_, mx, my);
}

// iOS 兜底：SDL 的「触摸→鼠标」合成在真机上不可靠（常见只有 DOWN 没有 UP），
//   直接拿 SDL_FINGER* 补一遍 9 个工具栏按钮的点击。
//   去重：抬起后延迟 150ms 才执行；若这段时间内鼠标路径已经成功点过（lastBtnClickTick_
//   晚于这次手指抬起），说明合成事件是好的，直接放弃兜底，绝不双触发。
bool ChatBox::HandleFingerEvent(const SDL_Event& e, int screenW, int screenH)
{
    if (!visible_ || !toolbarReady_ || screenW <= 0 || screenH <= 0) return false;
    if (bigMode_ != 0) return false;                 // 大聊天窗不接（它有自己的关闭按钮链路）
    const int nBtn = collapsed_ ? 1 : kBtnCount;     // 收起态只剩按钮 0（用来展开）

    const int x = (int)std::lroundf(e.tfinger.x * (float)screenW);
    const int y = (int)std::lroundf(e.tfinger.y * (float)screenH);

    if (e.type == SDL_FINGERDOWN)
    {
        fingerBtn_ = -1;
        fingerPendBtn_ = -1;
        for (int i = 0; i < nBtn; ++i)
        {
            if (!btn_[i].HitTest(x, y)) continue;
            fingerBtn_ = i;
            return true;                 // 吃掉，别让底层当成点击/拖动
        }
        return false;
    }
    if (e.type == SDL_FINGERMOTION)
    {
        if (fingerBtn_ < 0) return false;
        if (!btn_[fingerBtn_].HitTest(x, y)) fingerBtn_ = -1;   // 滑出按钮 = 取消
        return true;
    }
    if (e.type == SDL_FINGERUP)
    {
        if (fingerBtn_ < 0) return false;
        const int idx = fingerBtn_;
        fingerBtn_ = -1;
        if (btn_[idx].HitTest(x, y))
        {
            fingerPendBtn_ = idx;
            fingerUpTick_  = SDL_GetTicks();
        }
        return true;
    }
    return false;
}

bool ChatBox::HandleEvent(const SDL_Event& e)
{
    if (!visible_ || !r_) return false;

    int gmx0 = 0, gmy0 = 0;
    inputs::Mouse(&gmx0, &gmy0);
    int mx0 = EventMouseX(e, gmx0);
    int my0 = EventMouseY(e, gmy0);

    // 收起态：整条聊天栏只剩下第 1 个按钮，事件也只喂给它，其余一律放行给地图/战斗
    if (collapsed_)
    {
        if (!toolbarReady_) return false;
        if (e.type != SDL_MOUSEBUTTONDOWN && e.type != SDL_MOUSEBUTTONUP &&
            e.type != SDL_MOUSEMOTION)
            return false;
        const bool hit = btn_[0].HandleEventAt(e, mx0, my0);
        if (hit) lastBtnClickTick_ = SDL_GetTicks();
        hoverBtn_ = btn_[0].HitTest(mx0, my0) ? 0 : -1;
        return hit;
    }

    // 战斗态（clickThrough_）：面板本体不挡战场（被面板盖住的最下面那只怪照样能点），
    // 但鼠标压在「9 个工具栏按钮 / 频道菜单 / 消息超链接」上时，照 lua 一样照常响应并吞掉事件。
    // （lua 里聊天栏在战斗中也显示，按钮/超链接都是可点控件，只有列表空白处才把鼠标让给战场）
    if (clickThrough_ && bigMode_ == 0 &&
        (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP ||
         e.type == SDL_MOUSEMOTION    || e.type == SDL_MOUSEWHEEL))
    {
        if (e.type == SDL_MOUSEWHEEL)
        {
            // 滚轮只面板内算（滚历史不影响点怪）
            if (!MouseInside(mx0, my0) && !InRect(panel_, mx0, my0)) return false;
        }
        else if (!HoverFinger(mx0, my0))
        {
            // 空白处：放行给战斗。但鼠标移出按钮时仍要把 motion 喂给按钮，清掉残留的悬停帧
            if (e.type == SDL_MOUSEMOTION && toolbarReady_)
            {
                for (int i = 0; i < kBtnCount; ++i) btn_[i].HandleEventAt(e, mx0, my0);
                hoverBtn_ = -1;
            }
            return false;
        }
        // 战斗里点一下也能收起道具信息浮窗
        if (linkTipOpen_ && (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP))
            linkTipOpen_ = false;
    }

    int gmx = 0, gmy = 0;
    inputs::Mouse(&gmx, &gmy);
    int mx = EventMouseX(e, gmx);
    int my = EventMouseY(e, gmy);

    // ---------- 滚轮 ----------
    if (e.type == SDL_MOUSEWHEEL)
    {
        if (bigMode_ != 0 && InRect(bigList_, mx, my))
        {
            bigScroll_ -= (float)e.wheel.y * (float)bigList_.h / 2.0f;
            float bmx = BigContentHeight() - (float)bigList_.h;
            if (bmx < 0.0f) bmx = 0.0f;
            if (bigScroll_ < 0.0f) bigScroll_ = 0.0f;
            if (bigScroll_ > bmx) bigScroll_ = bmx;
            return true;
        }
        if (bigMode_ == 0 && MouseInside(mx, my))
        {
            // 向上滚 = 看更早的历史，同时关掉自动滚动（lua 聊天列表:鼠标滚轮）
            ScrollBy(-(float)e.wheel.y * (float)list_.h / 2.0f);
            if (scroll_ < MaxScroll()) { paused_ = true; ResetToolbarSprite(7); }
            else { paused_ = false; ResetToolbarSprite(7); }
            return true;
        }
        return false;
    }

    bool isClick = (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP);
    bool isMotion = (e.type == SDL_MOUSEMOTION);
    if (!isClick && !isMotion) return false;

    // ---------- 道具信息浮窗：任意点击先关掉 ----------
    if (linkTipOpen_ && isClick)
    {
        linkTipOpen_ = false;
        return true;
    }

    // ---------- 大聊天窗：关闭按钮 / 窗口区域 ----------
    if (bigMode_ != 0)
    {
        if (bigCloseReady_ && bigClose_.HandleEventAt(e, mx, my))
            return true;
        if (isClick && InRect(bigRect_, mx, my))
            return true;                 // 吞掉点击，别让地图在窗口下面走位
        return false;
    }

    // ---------- 频道菜单（按钮在底部，菜单往上开）----------
    int menuH = kChannelCount * 22 + 8;
    if (channelOpen_)
    {
        SDL_Rect menu = { btn_[6].GetRect().x - 8, btn_[6].GetRect().y - menuH, 96, menuH };
        if (menu.x + menu.w > screenW_) menu.x = screenW_ - menu.w - 4;
        if (menu.y < 2) menu.y = 2;
        if (isClick && InRect(menu, mx, my))
        {
            if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT)
            {
                int row = (my - menu.y - 4) / 22;
                if (row >= 0 && row < kChannelCount)
                {
                    channel_ = row;
                    Log("[CHAT] 频道切换 → %s\n", kChannelName[row]);
                }
                channelOpen_ = false;
            }
            return true;
        }
        if (isClick) channelOpen_ = false;   // 点别处收起
    }

    // ---------- 9 个工具栏按钮 ----------
    bool consumed = false;
    int hover = -1;
    if (toolbarReady_)
    {
        for (int i = 0; i < kBtnCount; ++i)
        {
            if (btn_[i].HandleEventAt(e, mx, my)) { consumed = true; lastBtnClickTick_ = SDL_GetTicks(); }
            if (btn_[i].HitTest(mx, my)) hover = i;
        }
        hoverBtn_ = isMotion ? hover : (consumed ? hover : -1);
    }

    // ---------- 面板本体 ----------
    if (isClick)
    {
        // 消息里的超链接：左键抬起点命中链接才吃掉事件（其余空白处一律穿透给地图）
        if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT &&
            InRect(list_, mx, my) && LinkAt(mx, my))
        {
            HandleLinkClick(mx, my);
            return true;
        }
        // lua 聊天栏：内容区域/空白背景 鼠标消息 return false，不挡地图点地寻路；
        // 这里不再把 panel_ 内的空白点击一律 return true，否则左下角整块地图都点不进去。
    }

    return consumed;
}

void ChatBox::RenderTooltip()
{
    if (!visible_) return;
    int idx = hoverBtn_;
    if (idx < 0 || idx >= kBtnCount) return;

    int mx = 0, my = 0;
    inputs::Mouse(&mx, &my);
    if (!btn_[idx].HitTest(mx, my)) return;

    RichText tip;
    tip.SetRenderer(r_);
    tip.SetFont(14, false);
    tip.SetWidth(300);
    tip.SetLineSpacing(2);
    tip.SetText(kBtnTip[idx]);
    int w = 0, h = 0;
    tip.Measure(&w, &h);

    // 横向优先放鼠标左侧；按钮在屏幕底部，纵向优先放上方，顶部放不下再翻到下方
    SDL_Rect box;
    box.w = w + 8;
    box.h = h + 6;
    box.x = UiDraw::TipX(mx, box.w, screenW_);
    box.y = UiDraw::TipY(my, box.h, screenH_, false, 12);

    SDL_SetRenderDrawBlendMode(r_, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r_, 0, 0, 0, 210);
    SDL_RenderFillRect(r_, &box);
    tip.Draw(r_, box.x + 4, box.y + 3);
}

void ChatBox::DrawChannelMenu()
{
    if (!toolbarReady_) return;
    int menuH = kChannelCount * 22 + 8;
    SDL_Rect menu = { btn_[6].GetRect().x - 8, btn_[6].GetRect().y - menuH, 96, menuH };
    if (menu.x + menu.w > screenW_) menu.x = screenW_ - menu.w - 4;
    if (menu.y < 2) menu.y = 2;

    SDL_SetRenderDrawBlendMode(r_, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r_, 0, 0, 0, 205);
    SDL_RenderFillRect(r_, &menu);

    TextStyle st;
    st.size = 14;
    st.shadow = true;
    st.align = TextAlign::Left;
    for (int i = 0; i < kChannelCount; ++i)
    {
        SDL_Rect row = { menu.x + 4, menu.y + 4 + i * 22, menu.w - 8, 22 };
        if (i == channel_)
        {
            SDL_SetRenderDrawColor(r_, 88, 92, 232, 200);
            SDL_RenderFillRect(r_, &row);
        }
        st.color = (i == channel_) ? SDL_Color{ 255, 255, 255, 255 }
                                   : SDL_Color{ 230, 220, 200, 255 };
        TextRender::Get().DrawIn(kChannelName[i], row, st);
    }
}

void ChatBox::DrawBigWindow()
{
    if (bigMode_ == 0) return;

    SDL_SetRenderDrawBlendMode(r_, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r_, 0, 0, 0, 200);
    SDL_RenderFillRect(r_, &bigRect_);

    SDL_Rect bar = { bigRect_.x, bigRect_.y, bigRect_.w, 26 };
    SDL_SetRenderDrawColor(r_, 20, 16, 12, 230);
    SDL_RenderFillRect(r_, &bar);

    TextStyle st;
    st.size = 15;
    st.bold = true;
    st.color = SDL_Color{ 240, 210, 140, 255 };
    st.align = TextAlign::Center;
    TextRender::Get().DrawIn(bigMode_ == 2 ? "聊天记录" : "聊天窗口", bar, st);

    // 关闭按钮（复用 ui/gban.tcp + WasButton）
    if (!bigCloseReady_)
    {
        std::vector<uint8_t> bytes;
        if (ReadLooseRes("ui/gban.tcp", bytes) &&
            bigCloseSpr_.LoadFromMemory(r_, bytes.data(), bytes.size()))
        {
            bigClose_.InitFromSprite(r_, &bigCloseSpr_);
            bigClose_.OnClick = [this]() { bigMode_ = 0; bigCache_.clear(); bigScroll_ = 0.0f; };
            bigCloseReady_ = true;
        }
    }
    if (bigCloseReady_)
    {
        bigClose_.SetBounds(bigRect_.x + bigRect_.w - 26, bigRect_.y + 3, 20, 20);
        bigClose_.Render();
    }

    // 内容：同样从第 1 行往下排，bigScroll_ = 距顶部偏移
    SDL_RenderSetClipRect(r_, &bigList_);
    float y = (float)bigList_.y - bigScroll_;
    for (size_t i = 0; i < bigCache_.size(); ++i)
    {
        int h = bigCache_[i].TotalHeight();
        if (y + h > (float)bigList_.y && y < (float)(bigList_.y + bigList_.h))
            bigCache_[i].Draw(r_, bigList_.x, (int)y);
        y += (float)h + 2.0f;
    }
    SDL_RenderSetClipRect(r_, nullptr);

    TextStyle hint;
    hint.size = 12;
    hint.color = SDL_Color{ 180, 175, 160, 255 };
    hint.align = TextAlign::Right;
    SDL_Rect foot = { bigList_.x, bigRect_.y + bigRect_.h - 14, bigList_.w, 12 };
    if (BigContentHeight() > (float)bigList_.h)
        TextRender::Get().DrawIn("滚轮翻页", foot, hint);
}

void ChatBox::Render()
{
    if (!visible_ || !r_) return;
    if (screenW_ <= 0 || screenH_ <= 0) return;

    // 收起态：面板/列表/整排按钮都不画，只剩最左边那个按钮（点它展开）
    if (collapsed_)
    {
        if (toolbarReady_) btn_[0].Render();
        return;
    }

    // 大聊天窗开着时，lua 会把 聊天控件 整个隐藏
    if (bigMode_ != 0)
    {
        DrawBigWindow();
        if (linkTipOpen_) DrawLinkTip();
        return;
    }

    // ---- 半透明黑底（lua 内容区域：黑色 alpha 150）----
    SDL_SetRenderDrawBlendMode(r_, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r_, 0, 0, 0, 150);
    SDL_RenderFillRect(r_, &panel_);

    // ---- 消息区裁剪 ----
    SDL_RenderSetClipRect(r_, &list_);

    // 第 1 条消息排在第 1 行，往下累积（lua 列表从上往下加内容）
    float y = (float)list_.y - scroll_;
    for (size_t i = 0; i < msgs_.size(); ++i)
    {
        int h = msgs_[i].rt.TotalHeight();
        if (y + h > (float)list_.y && y < (float)(list_.y + list_.h))
            msgs_[i].rt.Draw(r_, list_.x, (int)y);
        y += (float)h + 2.0f;
    }

    SDL_RenderSetClipRect(r_, nullptr);

    // ---- 9 个按钮（面板底部一行）----
    if (toolbarReady_)
    {
        for (int i = 0; i < kBtnCount; ++i)
            btn_[i].Render();
    }

    // 注：原先工具栏右侧还画了一行「当前频道小字」（频道名 当前/队伍/…）。
    //   lua 聊天栏里没有这行字 —— 频道名由输入区左下角的「频道按钮」精灵自己带（gires2/0x*.tcp 上的字），
    //   所以这里不再画，避免「聊天记录按钮后面多出个『当前』」的重复显示。

    if (channelOpen_) DrawChannelMenu();
    if (linkTipOpen_) DrawLinkTip();
}

// ============================================================================
//  超链接：消息里写 #[显示文字$链接#]，点击时按链接串分发
//    http:// / https://  → 系统浏览器打开
//    item:ID             → 弹该道具的信息浮窗（名称 + lua 原描述）
//    其它                → 交给 SetLinkHandler 注册的回调
// ============================================================================
bool ChatBox::LinkAt(int mx, int my) const
{
    if (!InRect(list_, mx, my)) return false;
    float y = (float)list_.y - scroll_;
    for (size_t i = 0; i < msgs_.size(); ++i)
    {
        float h = (float)msgs_[i].rt.TotalHeight();
        if (my >= y && my < y + h)
        {
            std::string link;
            return msgs_[i].rt.HitLink(mx - list_.x, my - (int)y, &link) && !link.empty();
        }
        y += h + 2.0f;
    }
    return false;
}

bool ChatBox::HoverFinger(int mx, int my) const
{
    if (!visible_ || !r_) return false;

    // 收起态：只有那一个按钮算可点
    if (collapsed_) return toolbarReady_ && btn_[0].HitTest(mx, my);

    // 大聊天窗：关闭按钮 + 里面的超链接
    if (bigMode_ != 0)
    {
        if (bigCloseReady_ && bigClose_.HitTest(mx, my)) return true;
        if (InRect(bigList_, mx, my))
        {
            float y = (float)bigList_.y - bigScroll_;
            for (size_t i = 0; i < msgs_.size(); ++i)
            {
                float h = (float)msgs_[i].rt.TotalHeight();
                if (my >= y && my < y + h)
                {
                    std::string link;
                    return msgs_[i].rt.HitLink(mx - bigList_.x, my - (int)y, &link) && !link.empty();
                }
                y += h + 2.0f;
            }
        }
        return false;
    }

    // 9 个工具栏按钮（lua 按钮 hover → 鼠标层:手指形状）
    if (toolbarReady_)
        for (int i = 0; i < kBtnCount; ++i)
            if (btn_[i].HitTest(mx, my)) return true;

    // 频道菜单展开时，菜单行也算可点
    if (channelOpen_)
    {
        int menuH = kChannelCount * 22 + 8;
        SDL_Rect menu = { btn_[6].GetRect().x - 8, btn_[6].GetRect().y - menuH, 96, menuH };
        if (menu.x + menu.w > screenW_) menu.x = screenW_ - menu.w - 4;
        if (menu.y < 2) menu.y = 2;
        if (InRect(menu, mx, my)) return true;
    }

    // 消息里的超链接（lua：超链接是 手指形状，见 界面/鼠标/提示.lua:35）
    return LinkAt(mx, my);
}

void ChatBox::HandleLinkClick(int mx, int my)
{
    Log("[CHAT] 列表点击 local=(%d,%d) scroll=%.1f\n", mx - list_.x, my, scroll_);
    float y = (float)list_.y - scroll_;
    for (size_t i = 0; i < msgs_.size(); ++i)
    {
        float h = (float)msgs_[i].rt.TotalHeight();
        if (my >= y && my < y + h)
        {
            std::string link;
            if (msgs_[i].rt.HitLink(mx - list_.x, my - (int)y, &link) && !link.empty())
                DispatchLink(link, mx, my);
            return;
        }
        y += h + 2.0f;
    }
}

void ChatBox::DispatchLink(const std::string& link, int mx, int my)
{
    Log("[CHAT] 点击超链接: %s\n", link.c_str());

    if (link.rfind("http://", 0) == 0 || link.rfind("https://", 0) == 0)
    {
#ifdef _WIN32
        ShellExecuteA(nullptr, "open", link.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#else
        SDL_OpenURL(link.c_str());
#endif
        return;
    }

    if (link.rfind("item:", 0) == 0)
    {
        OpenItemTip(atoi(link.c_str() + 5), mx, my);
        return;
    }

    if (link.rfind("summon:", 0) == 0 && g_summonLinkHandler)
    {
        g_summonLinkHandler(link.substr(7));
        return;
    }

    if (g_linkHandler)
    {
        g_linkHandler(link);
        return;
    }
    Log("[CHAT] 该链接没有处理者（可 SetLinkHandler 注册）: %s\n", link.c_str());
}

void ChatBox::OpenItemTip(int itemId, int mx, int my)
{
    const ItemDef* idef = ItemById(itemId);
    const BattleItemDef* bdef = BattleItemById(itemId);

    linkTipItemId_ = itemId;
    linkTipName_ = idef ? idef->name : (bdef ? bdef->name : "未知物品");
    linkTipDesc_ = (idef && idef->desc) ? idef->desc : "";
    linkTipClickX_ = mx;
    linkTipClickY_ = my;

    // 道具图标 120x120（与 BagWindow::IconTexture 同一套 ItemIconRelPath；只缓存当前这一件）
    if (linkTipIcon_) { linkTipIcon_->Release(); linkTipIcon_ = nullptr; }
    const std::string rel = ItemIconRelPath(itemId);
    linkTipIcon_ = Image::CreateFromFile(ResDataPathGbk(rel.c_str()).c_str());
    if (!linkTipIcon_) Log("[CHAT] 道具提示图标缺失: %s\n", rel.c_str());

    linkTipOpen_ = true;
    Log("[CHAT] 道具信息: id=%d 名称=%s\n", itemId, linkTipName_.c_str());
}

void ChatBox::DrawLinkTip()
{
    if (!r_) return;

    // 共用 BagWindow 的道具富文本提示框（ItemTip::Draw：310 宽九宫底框 + 120 图标 +
    //   类别印章 + 19 号黄名称 + 13 号富文本说明），摆位同 lua 提示控件（点击点 +50,+50）
    int sw = screenW_, sh = screenH_;
    SDL_GetRendererOutputSize(r_, &sw, &sh);
    ItemTip::Draw(r_, linkTipWas_, linkTipName_, linkTipDesc_, "", linkTipItemId_,
                  linkTipClickX_ + 50, linkTipClickY_ + 50, sw, sh,
                  [this](int) -> SDL_Texture* {
                      return linkTipIcon_ ? linkTipIcon_->AcquireTexture(r_) : nullptr;
                  },
                  ItemTip::CategoryLabel(linkTipName_), false, true /*屏幕居中*/);
}
