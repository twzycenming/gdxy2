#pragma once
// ============================================================================
//  ChatBox.h -- 主界面左下角"实时信息"富文本面板（移植自 lua 聊天栏）
//
//  lua 侧结构（lua-Client/界面/界面/聊天栏.lua）：
//    内容区域  350x140，黑色 alpha 150 的精灵底，锚在屏幕左下（0,-140）
//    聊天列表  5,5,340,115，行间距 2，自动滚动
//    每条消息 = 一个 GGE文本 控件（也就是 RichText），按 340 宽折行
//    消息入口  界面层:添加聊天(s, ...) / RPC:界面信息_聊天(s, ...)
//    满 50 条清空一次
//    工具栏    9 个按钮，x = 5 + (i-1)*20，y = -20（浮在内容区域上沿）：
//      左键按钮(切换聊天窗口) / 上键按钮(上滚) / 下键按钮(下滚) / 移动按钮(拖动) /
//      加号(加大 50) / 最小化按钮(缩小 50) / 频道选择按钮 / 滚动按钮(滚动开关，多选) /
//      历史按钮(聊天记录)
//    按钮精灵 gires4/经典红木/元件按钮/<name>.tcp，选中态用 禁止按钮.tcp
//    提示文本 = #Y切换聊天窗口 / #Y上滚 / #Y下滚 / #Y移动 / #Y加大 / #Y缩小 /
//              #Y频道选择 / #Y滚动开关 / #Y聊天记录
//
//  本类：Add(s) 就是 lua 的 界面层:添加聊天；支持全部富文本标记；
//  新消息自动贴底（自动滚动），鼠标在列表内滚轮可以往上翻历史。
//  按钮统一复用项目已有的 WasButton（InitFromSprite + OnClick/OnPress/OnHold），
//  不另造按钮实现。
// ============================================================================

#include <SDL2/SDL.h>
#include <functional>
#include <string>
#include <vector>

#include "RichText.h"
#include "Was.h"
#include "WasButton.h"

class Image;

class ChatBox
{
public:

    static ChatBox& Get();

    void Init(SDL_Renderer* r, int screenW, int screenH);
    void Resize(int screenW, int screenH);

    // 退出前调用（必须在 SDL_DestroyRenderer 之前）：
    // 本类是进程级静态单例，若让它的 Was 精灵走静态析构，
    // SDL_DestroyTexture 会打在已销毁的渲染器上，进程退出卡死。
    void Shutdown();

    // lua 界面层:添加聊天（字符串里可以带 #R / #Y / #r 等富文本标记）
    void Add(const std::string& markup);

    // ---- lua 频道图标编号（lua-Server\对象\角色\界面.lua L178-196 注释表）----
    //   lua 每条聊天都是「图标 emote 编号 + 空格 + 正文」，从不写【系统】这种文字前缀
    enum ChatIcon
    {
        kIconYouxia    = 64,   // 游侠
        kIconTeam      = 65,   // 队伍
        kIconCurrent   = 66,   // 当前
        kIconGuild     = 67,   // 帮派
        kIconCouple    = 68,   // 夫妻
        kIconWorld     = 69,   // 世界
        kIconGM        = 70,   // ＧＭ
        kIconSystem    = 71,   // 系统    → 世界.lua L719 `界面信息_聊天('#71 ' .. str)`
        kIconPrivate   = 72,   // 私聊
        kIconEconomy   = 73,   // 经济    → 界面.lua L283（交易/买卖）
        kIconInfo      = 114,  // 信息    → 世界.lua L726
        kIconBattle    = 115,  // 战斗    → 对象.lua L92/L123 战斗内提示、属性变化
        kIconBless     = 116,  // 祝福
    };

    // 通用入口：图标 + 空格 + 正文（等价 lua 的 `界面信息_聊天('#%d ' .. str)`
    void AddIcon(int emoteId, const std::string& markup);

    // 系统公告（#71）
    void AddSystem(const std::string& markup);

    // 一般信息 / 物品 / 装备 / 场景提示（#114 信息）
    void AddInfo(const std::string& markup);

    // 战斗内提示：进/出战斗、伤害/属性变化（#115 战斗，见 lua 对象.lua:92、123 聊天框提示）
    void AddBattle(const std::string& markup);

    // 交易类：商城买卖、仙玉（#73 经济）
    void AddTrade(const std::string& markup);

    // 自己说一句（完全照 lua 服务端格式）：
    //   频道图标 + 空格 + "[" + 超链接[角色名$player:角色名] + "]" + 正文
    //   对应 角色\界面.lua:196 `#66 [#[0|nid$nid#]]%s`
    void AddSelfChat(const std::string& speaker, const std::string& text);

    // ---- 发送频道（lua 聊天栏.lua 输入框.频道ID，0 基）----
    //   0 当前 / 1 队伍 / 2 帮派 / 3 世界 / 4 ＧＭ / 5 私聊
    //   左下角频道按钮（GameUI）与工具栏的频道菜单共用这一个状态
    int  Channel() const { return channel_; }
    void SetChannel(int idx);
    void Clear();

    void Update(float dt);
    void Render();
    // 悬停提示：lua 置提示的 提示控件 在 鼠标层 之上；由 main 在自绘指针之后调用
    void RenderTooltip();

    // 鼠标事件：滚轮滚历史、9 个按钮、拖动面板、大聊天窗/频道菜单
    // 返回 true = 本事件已被面板吃掉（调用方不要再让地图/战斗处理）
    bool HandleEvent(const SDL_Event& e);
    bool MouseInside(int mx, int my) const;

    // iOS 专用兜底：SDL 的「触摸→鼠标」合成在 iOS 真机上不可靠（常见只有 DOWN
    //   没有 UP，或没有 MOUSEMOTION），导致 9 个工具栏按钮（含最左「收起/展开」）
    //   点了没反应。这里直接用 SDL_FINGER* 接一遍：抬起后延迟 150ms 执行点击，
    //   期间若鼠标路径已经成功点过同一个按钮就不重复执行。
    //   安卓不走这里（安卓合成事件完整、且 inputs::FixEvent 已换算坐标）。
    bool HandleFingerEvent(const SDL_Event& e, int screenW, int screenH);

    // 战斗中"看得见但不吃鼠标"：面板位置照 lua 不动，但鼠标事件全部放行，
    // 这样被面板盖住的最下面那只怪照样能点；地图态必须关掉（否则点面板会让角色走位）
    void SetClickThrough(bool v) { clickThrough_ = v; }

    // 鼠标是否落在"可点击的东西"上（9 个按钮 / 频道菜单 / 消息里的超链接 / 大窗关闭按钮），
    // 用来驱动 lua 鼠标层的 手指形状()（自绘指针第 3 张 c.tca）
    bool HoverFinger(int mx, int my) const;

    void SetVisible(bool v) { visible_ = v; }
    bool Visible() const { return visible_; }
    // 收起态：面板、列表、整排按钮都不画，只留最左边那个按钮用来展开
    bool Collapsed() const { return collapsed_; }
    void SetFont(int size) { fontSize_ = size; }

    const SDL_Rect& PanelRect() const { return panel_; }
    const SDL_Rect& ListRect() const { return list_; }

    // 自检用：最近一条聊天最终落盘的 markup（验证「图标 + 空格 + 正文」格式）
    std::string DebugLastMarkup() const { return msgs_.empty() ? std::string() : msgs_.back().markup; }
    size_t DebugCount() const { return msgs_.size(); }
    std::string DebugMarkupAt(size_t i) const { return i < msgs_.size() ? msgs_[i].markup : std::string(); }

    // ---- 消息里的超链接（写消息时用 lua 的 #[显示文字$链接#] 标记）----
    //   #[点此打开官网$http://example.com#]   → 点击用系统浏览器打开
    //   #[金柳露$item:1001#]                  → 点击弹该道具的信息浮窗
    //   其它任意串 → 交给 SetLinkHandler 注册的回调（对应 lua 的 #m(回调) 段）
    using LinkHandler = std::function<void(const std::string& link)>;
    static void SetLinkHandler(LinkHandler h);
    // #[召唤兽名$summon:nid#] → 打开召唤兽窗口并选中该召唤兽（lua 文本回调左键弹起 t==2）
    using SummonLinkHandler = std::function<void(const std::string& nid)>;
    static void SetSummonLinkHandler(SummonLinkHandler h);

private:

    struct Msg
    {
        std::string markup;
        RichText    rt;
    };

    // 单条消息落库（Add / AddIcon 拆行 + 归一化「【系统】」前缀后调用）
    void AddLine(const std::string& markup);

    void LayoutRects();
    float ContentHeight() const;
    float MaxScroll() const;

    bool LinkAt(int mx, int my) const;      // 超链接命中测试（HoverFinger 用，不派发）

    bool LoadToolbar();
    void LayoutToolbar();
    void ResetToolbarSprite(int idx);       // 滚动按钮 常态/选中 精灵切换

    void OnToolbarClick(int idx);
    void ScrollBy(float dy);
    void ScrollToBottom();

    void DrawChannelMenu();
    void DrawBigWindow();

    void BuildBigCache();
    float BigContentHeight() const;

    // ---- 超链接点击 ----
    void HandleLinkClick(int mx, int my);                 // 列表内左键抬起
    void DispatchLink(const std::string& link, int mx, int my);
    void OpenItemTip(int itemId, int mx, int my);         // 弹道具信息
    void DrawLinkTip();                                   // 画道具信息浮窗

private:

    SDL_Renderer*      r_ = nullptr;
    int                screenW_ = 0;
    int                screenH_ = 0;
    int                fontSize_ = 14;

    SDL_Rect           panel_{ 0, 0, 350, 140 };
    SDL_Rect           list_{ 0, 0, 340, 115 };

    std::vector<Msg>   msgs_;
    // 聊天记录上限：超过 100 条从最旧的一条开始删，不整表清空。
    // 原来 lua 是 50 条清空，单机长期挂机时会频繁丢历史；这里改为 100 条滚动淘汰。
    float              scroll_ = 0.0f;      // 距底部的滚动像素
    bool               visible_ = true;
    bool               clickThrough_ = false;   // 战斗态：只显示、不吃鼠标
    // 收起态（工具栏第 1 个按钮切换）：聊天面板+整排按钮全隐藏，只剩这个按钮
    bool               collapsed_ = false;

    // ---- 面板状态（lua：内容区域 的 高度 / 坐标 / 滚动开关）----
    int                panelH_ = 140;
    bool               moved_ = false;      // 拖动/改动过 → 不再跟窗口 resize 重新锚左下
    bool               paused_ = false;     // 滚动按钮选中 = 关闭自动滚动

    // ---- 9 个工具栏按钮（复用 WasButton）----
    static const int   kBtnCount = 9;
    WasButton          btn_[kBtnCount];
    Was                btnSpr_[kBtnCount];
    Was                btnSel_;             // 禁止按钮.tcp（滚动按钮选中态）
    bool               toolbarReady_ = false;
    int                hoverBtn_ = -1;

    // ---- iOS 触摸兜底（见 HandleFingerEvent）----
    Uint32             lastBtnClickTick_ = 0;   // 鼠标路径最近一次成功点击按钮的时刻
    int                fingerBtn_ = -1;         // 手指当前按住的按钮
    int                fingerPendBtn_ = -1;     // 手指抬起、等待兜底执行的按钮
    Uint32             fingerUpTick_ = 0;

    // 移动按钮拖拽
    bool               dragPressed_ = false;
    int                dragDX_ = 0, dragDY_ = 0;

    // 频道菜单（lua 窗口层:打开选择频道）
    bool               channelOpen_ = false;
    // 发送频道（lua 聊天栏.lua 输入框.频道ID，lua 是 1 基）：
    //   0 当前 #66 / 1 队伍 #65 / 2 帮派 #67 / 3 世界 #69 / 4 ＧＭ #70 / 5 私聊 #72
    int                channel_ = 0;

    // 大聊天窗（lua 窗口/聊天.lua 的内置聊天窗 / 聊天记录入口）
    int                bigMode_ = 0;        // 0关 / 1聊天窗口 / 2聊天记录
    SDL_Rect           bigRect_{ 0, 0, 0, 0 };
    SDL_Rect           bigList_{ 0, 0, 0, 0 };
    float              bigScroll_ = 0.0f;
    std::vector<RichText> bigCache_;
    WasButton          bigClose_;
    Was                bigCloseSpr_;
    bool               bigCloseReady_ = false;

    // 道具信息浮窗（点击 #[道具名$item:ID#] 弹出，共用 BagWindow 同款 ItemTip 富文本提示框）
    bool               linkTipOpen_ = false;
    int                linkTipItemId_ = -1;
    std::string        linkTipName_;
    std::string        linkTipDesc_;
    int                linkTipClickX_ = 0;   // 点击时的鼠标位置（提示框按 lua 口径摆在 +50,+50）
    int                linkTipClickY_ = 0;
    Was                linkTipWas_;          // 提示底框 透明框_2.tcp（同 BagWindow）
    Image*             linkTipIcon_ = nullptr;   // 道具 120x120 图标（按需加载，切道具时释放旧的）
};
