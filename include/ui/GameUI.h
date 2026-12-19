#pragma once

#include <SDL2/SDL.h>

#include "StatusBar.h"
#include "InfoBar.h"
#include "Was.h"
#include "WasButton.h"
#include "DropDown.h"

struct RoleInfo;

class GameUI
{
public:

    GameUI();
    bool Init(SDL_Renderer* renderer,int screenW,int screenH);
    bool HandleEvent(const SDL_Event& e);
    void Update();
    void Render(bool battleMode);
    void Resize(int w,int h);
    void SetBattleMode(bool b) { battleMode_ = b; }

    // 鼠标是否停在任一可用按钮上（含禁用判断）—— 驱动 lua 鼠标层的 手指形状()
    bool HoverAnyButton(int mx, int my) const;

    // ---- 左下角「频道按钮」（对齐 lua 聊天栏.lua 输入区域 频道按钮 41x25）----
    //  lua：频道按钮 在 输入区域(0,0)，点击弹出 频道控件（弹出的 6 项列表）
    //  本控件点击后弹 6 项频道列表（当前/队伍/帮派/世界/ＧＭ/私聊），
    //  选一项就把按钮精灵换成那一项（"名字"跟着变），并切 ChatBox 的发送频道。
    //  事件必须排在 ChatBox 之前调用（弹出列表伸进聊天面板区域，否则被面板吃掉）
    bool HandleChannelEvent(const SDL_Event& e);
    //  绘制必须排在 ChatBox::Render 之后（按钮压在输入条上沿，列表压在面板上）
    void RenderChannelButton();
    bool HoverChannelButton(int mx, int my) const;

public:

    // 右上状态栏（lua 界面\界面\状态栏.lua）：人物头像/召唤头像/六条进度
    StatusBar statusBar;

    // 左上信息栏（lua 界面\界面\信息栏.lua）：地图名+坐标+5 个入口
    InfoBar infoBar;

    WasButton hero1;
    WasButton hero2;
    WasButton hero3;
    WasButton hero4;
    WasButton hero5;
    WasButton hero6;
    WasButton hero7;
    WasButton hero8;
    WasButton hero9;
    WasButton hero10;
    WasButton hero11;
    WasButton huabt;

    // ---- 表情按钮（lua 界面\界面\按钮栏.lua:151 界面层:创建按钮('表情按钮', -361, -23, 50, 50)）----
    //   素材 gires/emote/41.tca（46x19，8 帧，key 12,24）：
    //     常态 = 取精灵(1) 静态帧；经过/按下 = 取动画(1) 按 lua 的 0.125 秒/帧播放
    //   位置：原「人物」小人（hero12）那一格已删除，改由表情按钮占用 ——
    //     右边缘 = 屏宽-323（小人原右边缘），再右 6px 是最左「宝宝」按钮（屏宽-317）；
    //     垂直与 29 高的按钮行居中（y = 屏高-24，19 高 → 屏高-24..屏高-5）。
    Was        emoteBtnSpr_;
    bool       emoteBtnReady_ = false;
    int        emoteKeyX_ = 0;          // 当前帧 key（绘制位置 = 位置-key）
    int        emoteKeyY_ = 0;
    SDL_Rect   emoteBtnRect_{0,0,0,0};  // 实际绘制矩形（= 命中矩形）
    bool       emoteBtnHover_ = false;
    bool       emoteBtnPressed_ = false;
    uint32_t   emoteBtnT0_ = 0;         // 动画起点（进入悬停/按下那一刻）
    std::function<void()> emoteOnClick; // 点中 → main.cpp 里接 ToggleEmote()

private:

    void RenderNormal();
    void RenderBattle();
    // 底部输入条底图：按 lua 的三分横向拉伸（左右各 50 原样、中段平铺）铺满屏宽，
    //   y = 屏高 - 25（lua 置坐标(0, -spr.高度)），画在 Ui2 之上、频道按钮/输入文字之下
    void RenderBottomBar();

    // ---- 表情按钮（见下方成员注释）----
    void LoadEmoteButton();
    void LayoutEmoteButton();
    void UpdateEmoteButton();
    void RenderEmoteButton();
    bool HandleEmoteEvent(const SDL_Event& e);

    // ---- 左下角频道按钮（lua 聊天栏.lua 频道按钮 + 频道控件）----
    void LoadChannelSprites();
    void SyncChannelButton();       // 按 ChatBox 当前频道换精灵（按钮上的字就是换图）
    void LayoutChannelButton();
    void LayoutChannelMenu();
    int  ChannelRowAt(int mx, int my) const;
    void DrawChannelMenu();
    void PickChannel(int idx);

private:

    SDL_Renderer* renderer;
    int SCREEN_W;
    int SCREEN_H;
    bool battleMode_;
    Was Ui1;
    // 底部输入条底图（lua 界面\界面\聊天栏.lua:300 输入区域:初始化
    //   取拉伸精灵_宽度('gires4/经典红木/其他/快速工具栏/底图.tcp', 引擎.宽度)
    //   该图 323x25，lua 资源.lua:164 三分拉伸 p1/p2 = 50/50（左右各 50 原样，中段平铺）
    Was bottomBarBg_;
    bool bottomBarReady_ = false;
    Was Buttonbj;
    static const int HERO_COUNT = 11;
    WasButton* heroes[HERO_COUNT];
    int offsetX[HERO_COUNT];

    // 频道按钮：6 张精灵（当前/队伍/帮派/世界/ＧＭ/私聊）+ 公共下拉框（border.tcp）
    static const int CHANNEL_COUNT = 6;
    Was         channelSpr_[CHANNEL_COUNT];
    WasButton   channelbt;
    DropDownMenu channelDrop_;          // 公共下拉框（与系统设置分辨率下拉共用 DropDownMenu）
    bool       channelReady_ = false;
    int        channelSpriteIdx_ = -1;
    bool       channelMenuOpen_ = false;
    SDL_Rect   channelMenu_{ 0, 0, 0, 0 };
    int        channelMenuHover_ = -1;
};