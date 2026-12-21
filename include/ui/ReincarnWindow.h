#pragma once
// ============================================================================
//  ReincarnWindow -- 转生窗口（lua 界面\窗口\npc\转生窗口.lua）
//
//  566×465 经典红木：
//    · 标题「转  生」
//    · 四族标签：人族(66,24) 魔族(155,24) 仙族(244,24) 鬼族(333,24)，80×41（选中 41 高 / 未选 32 高下移 6）
//    · 性别单选：男(25,311) 女(104,311)
//    · 头像格 2 列 × 3 行，格 67×80，坐标组 {15,23}{90,23}{15,113}{90,113}{15,203}{90,203}
//      （相对区域原点 (50,56)；选中格压「红色选择框56」拉伸 67×80）
//    · 介绍文本 (275,78,232,140)；确定 (350,393,70×24)；右上关闭
//  可见外形数量照 lua 置角色数量：转生<2 显示 4 个，>=2 显示 5 个（鬼族只有 3 个）
//  注意：本窗口不播放 lua 的 attack 循环动画，只显示 photo/face 头像（美术资源所限）
// ============================================================================

#include <SDL2/SDL.h>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "UIWindow.h"
#include "Was.h"
#include "ui/RichText.h"

class Image;

class ReincarnWindow : public UIWindow
{
public:
    ~ReincarnWindow() override;

    bool Init(SDL_Renderer* r, int screenW, int screenH);
    // turn = 当前转生次数（决定可选外形数量）
    void OpenWith(int turn, int screenW, int screenH);
    void CenterOn(int screenW, int screenH);

    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;

    // 确定：回调选中的外形 id（main 侧再做转生条件复检 + 扣物品 + Reincarn::Process）
    std::function<void(int shape)> OnConfirm;
    std::function<void()> OnClosed;

    bool IsOpenNow() const { return IsOpen(); }

protected:
    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;
    void OnMove() override;

private:
    void LoadAssets();
    void ReloadAvatars();
    void DrawPanel();
    void DrawTabs();
    void DrawGender();
    void DrawAvatars();
    void DrawInfo();
    void LayoutControls();

    int  TabAt(int mx, int my) const;
    int  GenderAt(int mx, int my) const;
    int  AvatarAt(int mx, int my) const;

    SDL_Renderer* renderer_ = nullptr;
    int screenW_ = 0, screenH_ = 0;

    int turn_ = 0;
    int race_ = 1;
    int sex_ = 1;
    int shape_ = 1;

    Was panelBase_, panelFlower_, closeWas_, btnWas_, radioWas_, selectWas_;
    Was tagWas_, tagBarWas_;
    bool assetsLoaded_ = false;
    bool closeLoaded_ = false;

    std::vector<int> avatars_;
    struct Face
    {
        int shape = 0;
        Image* img = nullptr;
    };
    std::vector<Face> faces_;
    RichText desc_;
};
