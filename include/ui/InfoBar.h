#pragma once
// ============================================================================
//  InfoBar.h -- lua 界面\界面\信息栏.lua 的 C++ 实现
//  位置：屏幕左上角 (0,0)，底图 gires2/0xCA7D8BEC.tcp 139x53
//
//  lua 按钮：
//    当前地图 (108,25)  -> 窗口层:打开小地图当前()
//    世界地图 (112,13)  -> 窗口层:打开世界地图()
//    多宝商城 (140, 0)  -> 窗口层:打开多宝阁()
//    助战     (21, 41)  -> 快速加入队伍
//    伙伴     ( 1, 41)  -> 窗口层:打开伙伴()
//    缩略图   (116,  1)  -> 圆形地图框缩略图弹窗（点击弹出当前地图缩略图）
//  左上「信息」键仍是静态图标（lua 没有 左键弹起）。
// ============================================================================

#include <SDL2/SDL.h>
#include <functional>
#include <string>

#include "res/Was.h"
#include "ui/WasButton.h"

class InfoBar
{
public:
    InfoBar();
    ~InfoBar() = default;

    bool Init(SDL_Renderer* renderer, int screenW, int screenH);
    void SetScreenSize(int w, int h);
    // 移动端安全区：整条信息栏整体右移，避开刘海与圆角（PC/安卓偏移恒为 0）。
    //   public：移动端「边距调节」界面改了两侧微调后要能立刻重排 / 让按钮能落到新位置。
    void ApplySafeOffset();

    // 每帧由 main 同步：地图号 / 地图名 / 玩家格 X / 玩家 lua 底边格 Y
    void SetWorld(int mapId, const std::string& mapName, int tileX, int luaTileY);

    void Update();
    void Render();
    // 悬停提示：lua 置提示的 提示控件 在 鼠标层 之上；由 main 在自绘指针之后调用
    void RenderTip();

    bool HandleEvent(const SDL_Event& e);
    bool HoverAny(int mx, int my) const;

    // 按钮回调（由 main 绑定到具体窗口）
    std::function<void()> OnOpenMiniMap;
    std::function<void()> OnOpenMapThumb;   // 缩略图（左上角小图标）→ 圆形缩略图框
    std::function<void()> OnOpenWorldMap;
    std::function<void()> OnOpenMall;
    std::function<void()> OnOpenAssist;
    std::function<void()> OnOpenPartner;

private:
    void DrawStaticIcons();
    void DrawText();
    void DrawSmallButtonLabel(const WasButton& btn, const std::string& text);
    // 5 个入口按钮的坐标（必须含 offX_/offY_）：安全区一动就要重新摆一次，
    //   否则文字/图标跟着挪了、按钮还留在原地 —— 真机上就是"看得见框、点不到"。
    void LayoutButtons();

private:
    SDL_Renderer* r_ = nullptr;
    int screenW_ = 0, screenH_ = 0;
    int offX_ = 0, offY_ = 0;   // 安全区偏移（绘制与命中判定都要加）

    Was bg_;
    Was infoIcon_;

    WasButton mapBtn_;
    WasButton thumbBtn_;
    WasButton worldBtn_;
    WasButton mallBtn_;
    WasButton assistBtn_;
    WasButton partnerBtn_;

    int mapId_ = 0;
    std::string mapName_;
    int tileX_ = 0;
    int tileY_ = 0;
};
