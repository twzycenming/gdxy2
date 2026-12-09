#pragma once
// ============================================================================
//  TitleWindow -- 人物称谓窗口（lua 界面\窗口\人物\称谓.lua）
//
//  294x404，背景 gires2/0x998C9040.tcp
//  · 当前称谓文本 (133,48,133,15)，颜色 #c80C0FF
//  · 称谓列表 (36,104,196,126)，行高 18，蓝色 128/192/255
//  · 更改称谓 (165,280,86x24) / 隐藏称谓 (165,310,86x24) / 删除 (45,293,50x24)
//  · 数据：角色 数据 blob 的「称谓」+「称谓列表」
// ============================================================================

#include <SDL2/SDL.h>
#include <functional>
#include <string>
#include <vector>

#include "UIWindow.h"
#include "res/Was.h"
#include "WasButton.h"

class RoleInfo;

class TitleWindow : public UIWindow
{
public:
    bool Init(SDL_Renderer* r, int screenW, int screenH);
    void SetRole(RoleInfo* role);
    void Toggle(int screenW, int screenH);
    void CenterOn(int screenW, int screenH);

    void Update() override;
    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;

    std::function<void()> OnChanged;      // 保存后回调（主程序刷新人物属性窗）
    std::function<void(const std::string&)> OnToast;

    // 自测接口
    int  TitleCount() const { return (int)titles_.size(); }
    int  Selected() const { return selected_; }
    bool SelectAt(int index);

protected:
    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;
    void OnMove() override;

private:
    void Layout();
    void Reload();
    void DrawList();
    void DrawBar();
    int  RowAt(int mx, int my) const;
    int  MaxScroll() const;

    SDL_Renderer* renderer_ = nullptr;
    RoleInfo*     role_ = nullptr;

    Was       panel_;
    Was       closeWas_;
    Was       redWas_;
    WasButton closeBtn_;
    WasButton changeBtn_;
    WasButton hideBtn_;
    WasButton deleteBtn_;

    bool inited_ = false;
    bool closeLoaded_ = false;
    bool redLoaded_ = false;

    int screenW_ = 0;
    int screenH_ = 0;
    int selected_ = -1;
    int scroll_ = 0;

    std::vector<std::string> titles_;
    std::string current_;
};
