#pragma once
// ============================================================================
//  PetAdoptWindow -- 宠物领养窗（lua 界面\窗口\npc\宠物领养.lua）
//
//  lua 口径：
//    窗口 499x395，底图 gires2/0x8A700B0A.tcp
//    12 个单选格：4 列 × 3 行，格 (68,100)
//      列 x = 30 + (l-1)*79   （l=1..4）
//      行 y = 48 + (h-1)*109  （h=1..3）
//      每格里画 对象/基类/动作 {外形 = 4000+i, 模型='stand'}，显示在 (x+40, y+70)
//    选中框 gires3/button/领养选择框.tcp 拉伸到 (68,100)，只画在选中格
//    介绍文本 (350,50,130,240)，选中变化时换成 _介绍[i]
//    领养按钮 (369,340) 宽 86，文案 "领  养"
//    点领养 → coroutine.resume(co, 选中) → 服务端 玩家:领养时间宠(n)
//
//  单机版：OnAdopt(1..12) 回调外部落库（宠物_添加 → 「宠物」表 + 新手剧情进度）。
// ============================================================================

#include <SDL2/SDL.h>

#include <functional>
#include <memory>

#include "res/Was.h"
#include "ui/RichText.h"
#include "ui/UIWindow.h"

class MultiSelectButton;
struct HeroAnim;

class PetAdoptWindow : public UIWindow
{
public:
    PetAdoptWindow();
    ~PetAdoptWindow() override;

    bool Init(SDL_Renderer* r, int screenW = 0, int screenH = 0);
    void CenterOn(int screenW, int screenH);
    void Toggle(int screenW, int screenH);
    // 打开并复位到第 1 格（lua 窗口层:打开宠物领养 → 置坐标 + 置选中(1)）
    void OpenFor(int screenW, int screenH);

    // 点「领  养」→ 选中格（1..12）
    std::function<void(int)> OnAdopt;

    void Update() override;
    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;

    static const int kPanelW = 499;
    static const int kPanelH = 395;

protected:
    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;
    void OnMove() override;

private:
    void Layout();
    void EnsureAnim(int i);          // i = 1..12
    int  SlotAt(int mx, int my) const;
    void SetSelected(int i);
    void DestroyAnims();

    SDL_Renderer* r_ = nullptr;
    int screenW_ = 0, screenH_ = 0;

    Was panelWas_;
    Was selectWas_;
    std::unique_ptr<MultiSelectButton> closeBtn_;
    std::unique_ptr<MultiSelectButton> adoptBtn_;

    // lua 每个格一个 动作 对象；只有选中格在 更新
    HeroAnim* anims_[12] = {};
    bool      animTried_[12] = {};

     RichText desc_;
    int selected_ = 1;
};
