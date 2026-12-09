#pragma once
// ============================================================================
//  WorldMapWindow.h -- lua 界面\窗口\界面\界面_世界地图.lua 的 C++ 实现
//
//  640x517 底图 gires3/worldmap/世界地图.tcp；城市按钮直接使用 lua 同名 tcp；
//  点击城市 → 打开小地图预览（不是直接传送，保持 lua 行为）。
// ============================================================================

#include <SDL2/SDL.h>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "UIWindow.h"
#include "res/Was.h"
#include "ui/WasButton.h"

class WorldMapWindow : public UIWindow
{
public:
    WorldMapWindow();
    ~WorldMapWindow() override;

    bool Init(SDL_Renderer* renderer);
    void SetScreenSize(int w, int h);
    void CenterOn(int w, int h);

    // lua 窗口层:打开世界地图() —— 再按一次关闭
    void Toggle(int screenW, int screenH, int currentMapId, const std::string& currentMapName);

    void Update() override;
    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;

    // 点击城市：main 打开对应地图的小地图预览
    std::function<void(int mapId, const std::string& mapName)> OnCity;

protected:
    bool IsInWindow(int mx, int my) const override;
    void OnMove() override;          // 拖动窗口时子控件跟着走
    bool IsDragArea(int mx, int my) const override;

private:
    void Layout();
    void LayoutWidgets();          // 只摆子控件，不改窗口位置
    void UpdateCurrentPos();

private:
    static const int kW = 640;
    static const int kH = 517;

    int screenW_ = 0, screenH_ = 0;
    Was bg_;
    Was currentPos_;
    int currentPosX_ = 0, currentPosY_ = 0;
    WasButton closeBtn_;
    std::vector<std::unique_ptr<WasButton>> cityButtons_;
    std::vector<bool> cityLoaded_;
    std::vector<int>  cityW_, cityH_;      // 各城市 tcp 的原始帧尺寸（lua 不缩放）
    int currentMapId_ = 0;
    std::string currentMapName_;
};
