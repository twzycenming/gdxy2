#pragma once
// ============================================================================
//  MiniMapWindow.h -- lua 界面\窗口\界面\界面_小地图.lua 的 C++ 实现
//
//  · 底图：gires4/经典红木/窗口底图/小地图底图.tcp 九宫拉伸到 地图缩略图 +52/+64
//  · 缩略图：smap/patch_2011/<地图号>.tcp
//  · 地图区域 (26,32)，点击后按比例反算格坐标；当前地图走寻路，其它地图走跨图
//    · 参照 lua 界面_小地图.lua 的「地图区域:左键弹起 / 显示」：
//        同图点击 → 在窗口里画路径（每 10 个路点一个 4x4 红点）＋目的地（gires/scene/抵达.tcp 置中心(9,27)），
//        主角移动时显示、停下隐藏；主角点 gires/scene/point.tca 实时跟随主角
//  · 顶部 5 个多选框：全部/传送/普通/任务/商业
// ============================================================================

#include <SDL2/SDL.h>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "UIWindow.h"
#include "MultiSelectButton.h"
#include "res/Was.h"
#include "ui/WasButton.h"
#include "res/AnimFactory.h"

class MiniMapWindow : public UIWindow
{
public:
    MiniMapWindow();
    ~MiniMapWindow() override;

    bool Init(SDL_Renderer* renderer);
    void SetScreenSize(int w, int h);
    void CenterOn(int w, int h);

    // 当前地图：lua 窗口层:打开小地图当前()
    bool ToggleCurrent(int mapId, int mapPixelW, int mapPixelH,
                       float heroTileX, float heroTopTileY,
                       const std::string& mapName, int screenW, int screenH);

    // 世界地图点城市：lua 窗口层:打开小地图预览(id)
    bool OpenPreview(int mapId, int mapPixelW, int mapPixelH,
                     const std::string& mapName, int screenW, int screenH);

    void Update() override;
    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;

    // 主角实时位置（顶部起算的格子坐标）/ 是否在移动：main 每帧同步（开着时主角点跟着走、停步隐藏路径）
    void UpdateHeroTile(float heroTileX, float heroTopTileY);
    void SetMoving(bool moving);
    // lua 地图区域:左键弹起 → 目的地与路径红点
    //   dotWorldPx：沿「项目实际行走折线」（main 里 StartHeroMove 生成的 heroPath 拉直路点）
    //              按弧长每 10 格(200px)采样出的红点位置（世界像素，顶部起算）
    //   destWorldX/Y：实际目的地（世界像素，顶部起算）→ 抵达.tcp 标记位置
    void SetPath(bool hasDest, const std::vector<std::pair<float,float>>& dotWorldPx,
                 float destWorldX, float destWorldY);
    int  MapId() const { return mapId_; }

    // 悬停坐标提示：由 main 在自绘鼠标指针之后调用，保证提示框在最上层（不被指针挡住）
    void RenderHoverTip();

    // main 绑定：点击地图区域 → 跨图/同图寻路
    std::function<void(int mapId, int gx, int gy)> OnNavigate;

protected:
    bool IsInWindow(int mx, int my) const override;
    void OnMove() override;      // 拖动窗口时 关闭按钮/筛选框跟着走
    bool IsDragArea(int mx, int my) const override;

private:
    bool LoadMapImage(int mapId);
    void Layout(int screenW, int screenH, bool centerWindow);
    void SyncChildBounds();     // 窗口被拖动后把复选框/关闭按钮跟着窗口挪（每帧比对）
    void DrawMapArea();
    void DrawNpcMarks();
    void DrawFilters();
    // lua 地图区域:获得鼠标 → 缩略图像素反算地图格坐标（X 左起，Y 底起）
    bool MapTileAt(int mx, int my, int& gx, int& gy) const;
    bool CategoryVisible(const std::string& category) const;
    int  MapX() const { return windowX + 26; }
    int  MapY() const { return windowY + 32; }
    // lua：5 个多选框 (27 + k*56 - 56, -20)、文字 (47 + k*56 - 56, -18, 50, 14)
    // lua 负 y 的语义 = 从窗口底边量起的控件顶边（同 聊天栏 内容区域(0,-140,350,140)），
    // 所以按钮顶边 = 底边往上 20，文字顶边 = 底边往上 18（贴在地图下沿/底框上）
    int  FilterX(int i) const { return windowX + 27 + i * 56; }
    int  FilterY() const { return windowY + winH_ - 20; }
    int  FilterTextY() const { return windowY + winH_ - 18; }

private:
    int screenW_ = 0, screenH_ = 0;
    int winW_ = 0, winH_ = 0;
    int mapId_ = 0;
    int mapPixelW_ = 0, mapPixelH_ = 0;
    int thumbW_ = 0, thumbH_ = 0;
    std::string mapName_;

    bool previewMode_ = false;
    bool hasHero_ = false;
    float heroX_ = 0.0f, heroY_ = 0.0f;      // 注意：heroY_ 是**顶部起算**的格子 y（和缩略图同向）
    // 鼠标悬停在地图区域时的坐标提示（lua 地图区域:获得鼠标 → 置提示('X:%d Y:%d', x//20, (地图高度-y)//20)）
    bool hoverInMap_ = false;
    int  hoverX_ = 0, hoverY_ = 0;

    Was bgFrame_;
    Was mapImage_;
    Was heroPoint_;
    Was destIcon_;                       // gires/scene/抵达.tcp（目的地标记，lua 置中心(9,27)）
    Was stationIcon_;                    // gires3/button/驿站.tcp（分类=传送 的标记）
    std::vector<Anim::MiniMapNpcMark> npcMarks_;
    // 路径显示（坐标都是地图区域内的本地像素，0..thumbW_/thumbH_）
    std::vector<std::pair<float,float>> pathDots_;
    bool  hasDest_ = false;
    float destX_ = 0.0f, destY_ = 0.0f;
    bool  moving_ = false;

    WasButton closeBtn_;
    MultiSelectButton filters_[5];
    int childBoundsX_ = -99999, childBoundsY_ = -99999;   // 上次给子控件排坐标时的窗口位置
    int childBoundsW_ = -1,    childBoundsH_ = -1;        // 上次排版时的窗口尺寸（换地图缩略图会变）
    bool pressInMiniMap_ = false;                          // 本次左键按下是否落在小地图窗内
    bool filterAll_ = true;
    bool filterTeleport_ = true;
    bool filterNormal_ = true;
    bool filterTask_ = true;
    bool filterBusiness_ = true;
};
