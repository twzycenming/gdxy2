#pragma once
// ============================================================================
//  MountWindow.h -- 坐骑属性窗（lua 界面\窗口\界面\界面_坐骑.lua）
//
//  尺寸/坐标照 lua：
//    339x450，背景 gires2/0xEF745009.tcp；
//    坐骑列表 (24,266,131,126)，召唤列表 (179,267,118,125)；
//    模型 (x+80,y+200)，数值文本 96x15，全部 15 号字；
//    乘骑 (32,403,50,24)，技能/喂养/管制/清除 x=95/147/199/251, y=403。
// ============================================================================

#include <SDL2/SDL.h>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "UIWindow.h"
#include "Was.h"
#include "MultiSelectButton.h"
#include "res/HeroAnim.h"
#include "core/MountStore.hpp"
#include "core/SummonStore.hpp"

class MountWindow : public UIWindow
{
public:
    static const int kPanelW = 339;
    static const int kPanelH = 450;

    MountWindow();
    ~MountWindow() override;

    bool Init(SDL_Renderer* r, int screenW = 0, int screenH = 0);
    void SetRole(long long roleId, int race, int originalShape);

    // lua: 坐骑排序(list) 按几座升序；召唤排序按获得时间
    void SetMounts(const std::vector<MountStore::Mount>& list);
    void SetSummons(const std::vector<SummonStore::Summon>& list);
    void SelectNid(const std::string& nid);
    void SelectSummonNid(const std::string& nid);

    void Toggle(int screenW, int screenH);
    void CenterOn(int screenW, int screenH);
    void RefreshLayout() { Layout(); }
    void ShowToast(const std::string& text, int ms = 1600);

    // 自检用：窗口左上角（按钮命中都基于它）
    int PanelX() const { return windowX; }
    int PanelY() const { return windowY; }

    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;
    void Update() override;

    // 窗口层动作全部交给 main：main 调 MountStore 后重新 SetMounts/SetSummons
    std::function<void(const std::string& nid, bool riding)> OnRide;
    std::function<void(const std::string& mountNid, const std::string& summonNid)> OnControl;
    std::function<void(const std::string& mountNid)> OnClearControl;
    std::function<void(const std::string& mountNid)> OnOpenSkill;

protected:
    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;
    void OnMove() override;

private:
    void Layout();
    void LoadSelection();
    void EnsureAnim();
    void UpdateButtons();

    void DrawList();
    void DrawSummons();
    void DrawFields();
    void DrawModel();

    bool MountHit(int mx, int my, int* index) const;
    bool SummonHit(int mx, int my, int* index) const;
    const MountStore::Mount* CurrentMount() const;
    const SummonStore::Summon* CurrentSummon() const;
    const MountStore::Mount* OwnerMount(const std::string& summonNid) const;
    int MountShape() const;

private:
    SDL_Renderer* r_ = nullptr;
    int screenW_ = 0;
    int screenH_ = 0;
    bool inited_ = false;

    long long roleId_ = 0;
    int       race_ = 0;
    int       originalShape_ = 19;

    Was panelWas_;
    HeroAnim anim_;
    int animShape_ = 0;

    std::unique_ptr<MultiSelectButton> closeBtn_;
    std::unique_ptr<MultiSelectButton> rideBtn_;
    std::unique_ptr<MultiSelectButton> skillBtn_;
    std::unique_ptr<MultiSelectButton> feedBtn_;
    std::unique_ptr<MultiSelectButton> controlBtn_;
    std::unique_ptr<MultiSelectButton> clearBtn_;

    std::vector<MountStore::Mount> mounts_;
    std::vector<SummonStore::Summon> summons_;

    int selectedMount_ = -1;
    int selectedSummon_ = -1;
    int listScroll_ = 0;
    int summonScroll_ = 0;

    std::string toast_;
    double toastUntil_ = 0.0;
};
