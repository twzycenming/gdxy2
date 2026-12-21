#pragma once
// ============================================================================
//  ReincarnPickWindow -- 转种族 / 转生重选（lua 界面\窗口\npc\转种族.lua、转生重选.lua）
//
//  两个窗口布局一致：566×465，四族标签 (66/155/244/333, 24, 80×41)、
//  头像区域 (50,56,172,342) 2列×3行 (67×80)、男/女单选框 (25/104, 311)、
//  右侧介绍文本 (275,78,232)、确定按钮 (350,393,70,25)。
//  · 转种族：经典红木窗口 + 标签.tcp 标签按钮（未选中 32 高下移 6）+ 动画展示框/多行文本框 + 转种族按钮
//  · 转生重选：ui/zzzh.png 背景（缺失时回落经典红木暗底）+ 自定义小标签按钮（ui/0x00000041.tcp，
//              缺失时回落经典标签）+ 确 定 按钮
//  候选数量（lua 置角色数量）：0转 3 个，1~2转 4 个，3转及以上 5 个；鬼族固定 3 个。
// ============================================================================

#include <SDL2/SDL.h>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "UIWindow.h"
#include "Was.h"

class Image;
class RichText;
struct HeroAnim;

class ReincarnPickWindow : public UIWindow
{
public:
    enum class Mode { RaceChange, Reselect };

    ReincarnPickWindow() = default;
    ~ReincarnPickWindow() override;

    bool Init(SDL_Renderer* r, int screenW, int screenH, Mode mode);
    void OpenWith(int turn, int screenW, int screenH);
    void CenterOn(int screenW, int screenH);

    void Render() override;
    void Update() override;
    bool HandleEvent(const SDL_Event& e) override;

    std::function<void(int race, int sex, int shape)> OnConfirm;
    std::function<void()> OnClosed;

protected:
    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;
    void OnMove() override;

private:
    struct Face { int shape = 0; Image* img = nullptr; };

    void LoadAssets();
    void ReloadAvatars();
    void LoadPreviewAnim();
    int  VisibleCount() const;
    int  TabAt(int mx, int my) const;
    int  GenderAt(int mx, int my) const;
    int  AvatarAt(int mx, int my) const;

    void DrawPanel();
    void DrawTabs();
    void DrawGender();
    void DrawAvatars();
    void DrawInfo();
    void DrawPreviewBoxes();

    SDL_Renderer* renderer_ = nullptr;
    Mode mode_ = Mode::RaceChange;
    int screenW_ = 0, screenH_ = 0;
    int turn_ = 0;
    int race_ = 1;
    int sex_ = 1;
    int shape_ = 1;
    int pick_[5][3] = {};     // [race 1..4][sex 1..2] 当前选中的头像下标

    Was panelBase_, panelFlower_, btnWas_, tagWas_, tagBarWas_, radioWas_, selectWas_, closeWas_;
    Was animBoxWas_, multiBoxWas_, customTabWas_;
    Image* altBg_ = nullptr;
    bool closeLoaded_ = false;
    bool assetsLoaded_ = false;

    std::vector<int> avatarsForShow_;
    std::vector<Face> faces_;
    std::unique_ptr<HeroAnim> anim1_, anim2_;   // 转种族：两个循环 attack 动作预览（lua 动画1/动画2）
    RichText* desc_ = nullptr;
};