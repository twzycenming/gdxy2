#pragma once
// ============================================================================
//  NpcDialog.h -- NPC 对话窗口（照 lua-Client\界面\窗口\npc\对话.lua 逐条移植）
//
//  lua 原典尺寸/坐标（对话.lua）：
//      窗口      '对话'   (0,0,534,768)
//      头像控件  '头像控件' (0,0,534,350)   ← 置头像(id)：photo/npc/%04d.tga，失败回落 photo/hero/%d.tga
//                                             spr:置中心(0, spr.高度 - 350)（底边贴 350，左边贴 0）
//      窗体控件  '窗体控件' (0,350,534,144) ← 底图 gires2/0x768937BB.tcp 按高度拉伸
//      文本控件  '文本'     (10,10,500,100)（相对窗体）
//      列表      '列表'     (0,0,500,500)（相对窗体，置坐标(10, 文本高+10)）
//                行高度 18，两列 添加列(0,1,290,28) / 添加列(275,1,290,28)
//      关闭按钮  创建关闭按钮1(-5,357) → 素材 ui/gban.tcp 第 1 帧，x = 534-25+(-5)
//      位置      ((引擎.宽度-534)//2, (引擎.高度-768-100)//2)
//      模态      消息结束() return true；无选项时点窗口任意处关闭
//
//  文本协议（对话.lua _解析）：
//      "正文\nmenu\n1|选项一  选项二\n2|选项三"
//      · 正文 "\n" → "#r"
//      · 每个 menu 行的左列/右列各自按 ([^%s]+)%s*(.*) 拆分，再按 ([^|]+)|?(.*) 分出 flag 与显示文字
//      · 显示文字为空 → 用 flag 本身（_添加按钮 里 txt = txt == '' and flag or txt）
//      · 窗体高度 = #menu * 18 + 20 + 正文高，小于 144 时用 144
//
//  与 lua 的唯一差异：lua 的对话文本控件没绑 回调左键弹起（所以 #m 链接只变手指不响应）；
//  这里按用户要求把它接上了（回调语义与 界面\界面\任务追踪.lua:文本回调左键弹起 一致）。
// ============================================================================

#include <SDL2/SDL.h>
#include <functional>
#include <string>
#include <vector>

#include "ui/RichText.h"

class Was;
class WasButton;

class NpcDialog
{
public:

    struct MenuItem
    {
        std::string flag;       // 发给服务端的选项号（lua _发送选项(flag)）
        std::string label;      // 按钮上显示的文字
        int         col = 0;    // 0 = 左列(0)，1 = 右列(275)
        int         row = 0;
    };

public:

    NpcDialog();
    ~NpcDialog();

    bool Init(SDL_Renderer* r, int screenW, int screenH);
    void Destroy();
    void Resize(int screenW, int screenH);

    // 照 lua 窗口层:打开对话(nid, 外形) 的客户端部分：
    //   npcName  = 地图 NPC 的 名称（用于按脚本名查台词表）
    //   avatarId = 服务端下发的 头像（photo/npc/<id>.tga）
    //   talk     = 台词（调用方已经按 NpcDialogData 查好；空则取默认台词）
    void Open(const std::string& npcName, int avatarId, const std::string& talk);
    void Close();

    bool IsOpen() const { return open_; }
    const std::string& NpcName() const { return npcName_; }
    const std::string& Talk() const { return talk_; }
    int  MenuCount() const { return (int)items_.size(); }
    int  AvatarId() const { return avatarId_; }
    int  WindowHeight() const { return avatarArea_ + formH_; }
    bool HasOptions() const { return !items_.empty(); }
    const SDL_Rect& Rect() const { return rect_; }
    int  ClickCount() const { return clickCount_; }        // 自测：点过几次选项

    // 内部：把台词按 lua _解析 拆成正文 + 菜单按钮
    void Parse(const std::string& talk);

    void Update(float dt);
    void Render();
    bool HandleEvent(const SDL_Event& e);        // 模态：整体吞事件
    bool HoverFinger(int mx, int my) const;

    // 点是否落在对话窗自己的可点控件上（菜单按钮 / 关闭键 / 正文里的 #m 链接）。
    // 用途：对话窗画在窗口层之上（main Render 里 uiManager 之后才画 npcDialog），
    // 但窗口层里开着背包时，背包矩形会压住左列菜单；main 的 overUiWindow 判断
    // 会让对话窗整个被跳过 → 点菜单变成操作底下的背包格。命中这些控件时必须
    // 让对话窗先吃事件，不能按「窗口层优先」处理。
    bool HitWidget(int mx, int my) const;

    // lua _发送选项(flag) → __rpc:角色_NPC菜单(nid, opt)
    // 静态移植版：命中 NpcDialogData 的 opt 就换台词，否则关闭
    std::function<void(const std::string& flag)> OnMenu;

    // 文本里 #m(...) / #[..$..#] 的点击回调（cb 串原样给出，例如 "{东海渔村,45,158}"）
    std::function<void(const std::string& cb)> OnLink;

protected:

    static bool InRect(const SDL_Rect& r, int mx, int my)
    {
        return mx >= r.x && mx < r.x + r.w && my >= r.y && my < r.y + r.h;
    }

private:

    void Layout();
    void PickAvatarArea();   // 按屏幕高度选头像区高度（iOS 短横屏 150，其余 350）
    void LayoutMenu();
    void SyncControlsToRect();
    void LoadAvatar(int avatarId);
    void ReleaseAvatar();
    bool HitLink(int mx, int my, std::string* out) const;
    void AddMenu(int col, int row, const std::string& flag, const std::string& label);

    SDL_Renderer* r_ = nullptr;
    int screenW_ = 0, screenH_ = 0;
    bool loaded_ = false;
    bool open_ = false;
    Uint32 openTick_ = 0;                // 开窗时刻：用来吃掉「打开它的那次点击」的余波

    SDL_Rect rect_{ 0, 0, 0, 0 };        // 整个窗口（534 x (头像区+窗体高)）
    int      avatarArea_ = 350;          // 头像区高度：lua 是 350；iOS 短横屏压到 150，否则正文/选项落屏幕外
    int      formH_ = 144;               // 窗体控件高度
    int      textH_ = 0;                 // 正文实际高度

    Was*       base_ = nullptr;          // 窗体底图 0x768937BB.tcp
    WasButton* closeBtn_ = nullptr;      // 关闭按钮 ui/gban.tcp

    SDL_Texture* avatar_ = nullptr;
    int          avatarW_ = 0, avatarH_ = 0;
    int          avatarId_ = 0;

    RichText text_;
    std::string talk_;                   // 原始台词（含 menu 协议）
    std::string body_;                   // 正文（已把 \n 换成 #r）
    std::string npcName_;

    std::vector<MenuItem> items_;
    std::vector<WasButton*> btnList_;    // 与 items_ 一一对应（命中/状态交给 WasButton）

    int clickCount_ = 0;

    // 按住左键拖动对话窗（对齐 lua 窗口拖动）
    bool dragReady_ = false;
    bool dragging_ = false;
    int  dragStartX_ = 0, dragStartY_ = 0;
    int  dragOffX_ = 0, dragOffY_ = 0;
};
