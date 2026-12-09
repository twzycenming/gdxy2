#pragma once
// ============================================================================
//  PetWindow.h -- 宠物窗（lua 界面\窗口\界面\界面_宠物.lua）
//
//  267x331，背景 gires2/0xEB279C62.tcp
//    · 关闭按钮   (0,1)
//    · 左侧 4 按钮  x=27,  y=170+k*31-31 (k=1..4)
//        观看(多选按钮2 宽86，选中/未选中文案 '观 看'/'隐 藏')
//        喂养 / 炼妖 / 摆摊（红木大按钮，85x24）
//    · 右侧 4 按钮  x=150, y=170+(k-4)*31-31 (k=5..8)
//        召唤兽 / 更改名称 / 坐骑 / 法宝
//    · 名称输入 (156,44,88,15)
//    · 等级/耐力/经验文本 (156, 44+31k, 88, 15)
//    · 站立动画显示在 (x+60, y+125)，外形 = 宠物.外形，模型 stand
//
//  数据：单机 C++ 还没有召唤兽存档，本窗用可注入的 PetInfo（SetInfo），
//        默认显示占位；刷新接口对齐 lua 刷新界面信息(r)。
// ============================================================================

#include <SDL2/SDL.h>
#include <functional>
#include <memory>
#include <string>

#include "UIWindow.h"
#include "Was.h"
#include "MultiSelectButton.h"
#include "TextBox.h"
#include "res/HeroAnim.h"

struct PetInfo
{
    bool        valid = false;
    std::string name;
    int         level = 0;
    int         stamina = 0;
    int         maxStamina = 0;
    long long   exp = 0;
    int         shape = 0;      // 外形 id
    bool        watching = false;
};

class PetWindow : public UIWindow
{
public:
    static const int kPanelW = 267;
    static const int kPanelH = 331;

    PetWindow();
    ~PetWindow() override;

    bool Init(SDL_Renderer* r, int screenW = 0, int screenH = 0);

    void Toggle(int screenW, int screenH);
    void CenterOn(int screenW, int screenH);

    // lua 刷新界面信息(r)
    void SetInfo(const PetInfo& info);
    const PetInfo& Info() const { return info_; }

    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;
    void Update() override;

    // 按钮事件（lua 各按钮 左键弹起）
    std::function<void(bool)>        OnWatch;      // 宠物_观看(nid, 是否选中)
    std::function<void()>            OnFeed;       // 角色_喂养宠物
    std::function<void()>            OnRefine;     // 打开炼妖窗口
    std::function<void()>            OnStall;      // 摆摊
    std::function<void()>            OnSummon;     // 打开召唤
    std::function<void(const std::string&)> OnRename;   // 宠物_改名
    std::function<void()>            OnMount;      // 打开坐骑
    std::function<void()>            OnArtifact;   // 打开法宝界面

protected:
    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;
    void OnMove() override;

private:
    void Layout();
    void EnsureAnim();
    void DrawTexts();

private:
    SDL_Renderer* r_ = nullptr;
    Was panelWas_;

    std::unique_ptr<MultiSelectButton> closeBtn_;
    std::unique_ptr<MultiSelectButton> watchBtn_;
    std::unique_ptr<MultiSelectButton> feedBtn_;
    std::unique_ptr<MultiSelectButton> refineBtn_;
    std::unique_ptr<MultiSelectButton> stallBtn_;
    std::unique_ptr<MultiSelectButton> summonBtn_;
    std::unique_ptr<MultiSelectButton> renameBtn_;
    std::unique_ptr<MultiSelectButton> mountBtn_;
    std::unique_ptr<MultiSelectButton> artifactBtn_;

    std::unique_ptr<TextBox> nameBox_;

    PetInfo  info_;
    HeroAnim anim_;
    bool     animLoaded_ = false;
    int      animShape_ = 0;

    int screenW_ = 0, screenH_ = 0;
};
