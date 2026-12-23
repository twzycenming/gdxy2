#pragma once
// ============================================================================
//  MapThumbWindow.h -- 信息栏「缩略图」入口弹出的圆形地图缩略图框
//
//  对齐 GGE 示例「其它_圆形地图框」的做法：
//    · map.png（156x168）是圆形地图框，中间偏下留了一个 111x111 的圆窗 (19,37)；
//    · 圆形蒙版改为纯代码生成（圆内透明、圆外不透明黑，边缘 1px 抗锯齿），不再需要 A.png/B.png；
//    · 先把当前地图缩略图（smap/patch_2011/<地图号%10000>.tcp，与「当前地图」小地图窗同一份）
//      画进 111x111 离屏纹理，再用代码圆形蒙版把圆外涂黑，最后用 ADD 混合（lua 置混合(2)）
//      叠到地图框的圆窗上 —— 黑色加 0 等于透明，露出底下的圆框。
//    · 圆窗是"跟着角色走"的取景窗：每帧按主角在整张缩略图上的比例位置取 111x111 的
//      缩略图像素区域（主角始终在圆心，图跟着人滚；走到地图边时圆外/图外露底框），
//      圆心画主角点 gires/scene/point.tca。
//    · 位置贴在左上信息栏正下方（含移动端安全区偏移），右键 / 再点「缩略图」收起。
// ============================================================================

#include <SDL2/SDL.h>
#include <string>

#include "UIWindow.h"
#include "res/Was.h"

class MapThumbWindow : public UIWindow
{
public:
    MapThumbWindow();
    ~MapThumbWindow() override;

    bool Init(SDL_Renderer* renderer);
    void SetScreenSize(int w, int h);
    void CenterOn(int w, int h);

    // 信息栏「缩略图」按钮：开着再点一次收起
    void Toggle(int mapId, const std::string& mapName, int screenW, int screenH);
    int  MapId() const { return mapId_; }
    void SetMap(int mapId, const std::string& mapName);   // 开着时切图 → 换缩略图

    // 主角位置（世界像素）/ 地图像素尺寸：开着时每帧同步，缩略图跟着角色滚动
    void UpdateHero(float worldX, float worldY, int mapPixelW, int mapPixelH);

    void Render() override;

protected:
    bool IsInWindow(int mx, int my) const override;

private:
    void LoadMap(int mapId);
    void BuildDisc();            // 缩略图 + 圆形蒙版（代码生成）→ 111x111 离屏纹理
    void Layout();               // 贴信息栏下方

private:
    static constexpr int kFrameW = 156;   // map.png 原始尺寸
    static constexpr int kFrameH = 168;
    static constexpr int kDiscW  = 111;   // 圆窗尺寸（原 A.png 尺寸）
    static constexpr int kDiscH  = 111;
    static constexpr int kDiscX  = 19;    // lua：渲染精灵:显示(19,37)
    static constexpr int kDiscY  = 37;

    int screenW_ = 0, screenH_ = 0;
    int mapId_ = 0;
    std::string mapName_;

    SDL_Texture* frameTex_ = nullptr;   // smap/map.png 圆形地图框
    SDL_Texture* maskTex_  = nullptr;   // 代码生成的圆形蒙版（111x111）
    SDL_Texture* discTex_  = nullptr;   // 111x111 离屏纹理（ADD 混合）
    bool discValid_ = false;
    bool discDirty_ = false;            // 主角移动后需要重画离屏纹理
    Was  mapImage_;                     // smap/patch_2011/<id>.tcp 缩略图
    int  thumbW_ = 0, thumbH_ = 0;      // 缩略图像素尺寸
    Was  heroPoint_;                    // gires/scene/point.tca 主角点
    bool  hasHero_ = false;
    float heroRatioX_ = 0.5f, heroRatioY_ = 0.5f;   // 主角在整张缩略图上的比例位置 0..1
};