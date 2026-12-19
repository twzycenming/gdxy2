#pragma once
// ============================================================================
//  SummonWindow.h -- 召唤兽属性窗（lua 界面\窗口\召唤\属性.lua）
//
//  尺寸/坐标照 lua：371x517，背景 gires2/0x4924E352.tcp，
//  左侧 (24,50,145,140) 召唤列表，模型 (x+280,y+220)，
//  名称输入 (58,210,100,18)，四维/气血/魔法/攻击/速度文本坐标全部按 lua。
//
//  本窗只负责显示与本地加点预览；落库动作通过回调交给 main（SummonStore）。
// ============================================================================

#include <SDL2/SDL.h>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "UIWindow.h"
#include "Was.h"
#include "WasButton.h"
#include "MultiSelectButton.h"
#include "TextBox.h"
#include "res/HeroAnim.h"
#include "res/Image.h"
#include "core/SummonStore.hpp"

class SummonWindow : public UIWindow
{
public:
    static const int kPanelW = 371;
    static const int kPanelH = 517;

    SummonWindow();
    ~SummonWindow() override;

    bool Init(SDL_Renderer* r, int screenW = 0, int screenH = 0);
    void SetRole(long long roleId) { roleId_ = roleId; }

    // lua 窗口层:重新打开召唤(nid)：整表读取后按「获得时间」排序，默认选中参战那只
    void SetSummons(const std::vector<SummonStore::Summon>& list);
    void SelectNid(const std::string& nid);

    void Toggle(int screenW, int screenH);
    void CenterOn(int screenW, int screenH);
    void RefreshLayout() { Layout(); }

    void ShowToast(const std::string& text, int ms = 1400);

    // 自检用：窗口左上角（按钮命中都基于它）
    int PanelX() const { return windowX; }
    int PanelY() const { return windowY; }

    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;
    void Update() override;

    // ---- 属性窗按钮回调（对应 lua __rpc）----
    std::function<void(const std::string& nid, const std::string& name)> OnRename;
    std::function<void(const std::string& nid, int gugen, int ling, int li, int min)> OnAddPoints;
    std::function<void(const std::string& nid)> OnResetPoints;
    std::function<void(const std::string& nid, bool active)> OnSetActive;
    std::function<void(const std::string& nid, bool watching)> OnSetWatch;
    std::function<void(const std::string& nid)> OnTame;
    std::function<void(const std::string& nid)> OnRelease;
    std::function<void(const std::string& nid)> OnOpenSkill;
    std::function<void(const std::string& nid)> OnOpenResist;
    std::function<void(const std::string& nid, int index)> OnOpenNeidan;   // lua 窗口层:打开内丹栏(携带者, i)
    // lua 召唤列表:左键弹起（Shift）= 界面层:输入对象(t) → 把 [召唤兽名] 插入聊天输入框
    std::function<void(const std::string& nid, const std::string& name)> OnRequestSummonToChat;
    std::function<void()> OnOpenItem;
    std::function<void()> OnOpenRefine;

    // 当前选中的召唤（lua 召唤窗口._数据），外部要 nid/名称时用这个
    const SummonStore::Summon* SelectedSummon() const { return Current(); }

protected:
    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;
    void OnMove() override;

private:
    void Layout();
    void LoadSelection();
    void EnsureAnim();
    void ApplyPendingStats();
    void DrawList();
    void DrawFields();
    void DrawNeidan();                                  // lua 属性.lua 内丹列表（内丹按钮 15x15）
    bool NeidanHit(int mx, int my, int* index) const;
    bool ListHit(int mx, int my, int* index) const;
    const SummonStore::Summon* Current() const;
    SummonStore::Summon* Current();
    void AddPending(int i);
    void SubPending(int i);
    void ConfirmPoints();
    void UpdateButtons();

private:
    SDL_Renderer* r_ = nullptr;
    int screenW_ = 0;
    int screenH_ = 0;
    bool inited_ = false;
    long long roleId_ = 0;

    Was panelWas_;
    Was plusWas_;
    Was minusWas_;
    Was neidanWas_;                      // 内丹按钮.tcp（3 帧 15x15）
    int hoverNeidan_ = -1;
    // lua 属性.lua:12 用的是 371x517 的 gires2/0x4924E353.tga
    // （0x4924E352.tcp 是旧的 344x452 版，背景里烤进去的标签行距不同，会导致数值行错位）
    Image* panelImg_ = nullptr;
    int    panelImgW_ = 0;
    int    panelImgH_ = 0;

    std::unique_ptr<MultiSelectButton> closeBtn_;
    std::unique_ptr<MultiSelectButton> activeBtn_;
    std::unique_ptr<MultiSelectButton> watchBtn_;
    std::unique_ptr<MultiSelectButton> renameBtn_;
    std::unique_ptr<MultiSelectButton> releaseBtn_;
    std::unique_ptr<MultiSelectButton> tameBtn_;
    std::unique_ptr<MultiSelectButton> confirmBtn_;
    std::unique_ptr<MultiSelectButton> recommendBtn_;
    std::unique_ptr<MultiSelectButton> resetBtn_;
    std::unique_ptr<MultiSelectButton> skillBtn_;
    std::unique_ptr<MultiSelectButton> resistBtn_;
    std::unique_ptr<MultiSelectButton> itemBtn_;
    std::unique_ptr<MultiSelectButton> refineBtn_;

    std::unique_ptr<WasButton> plus_[4];
    std::unique_ptr<WasButton> minus_[4];

    std::unique_ptr<TextBox> nameBox_;

    // lua 属性.lua:207-246 的加减按钮：按住 0.5 秒后每 0.1 秒一次
    uint32_t holdStart_[4] = { 0, 0, 0, 0 };
    uint32_t holdLast_[4] = { 0, 0, 0, 0 };
    bool     holdRepeat_[4] = { false, false, false, false };

    std::vector<SummonStore::Summon> list_;
    int selected_ = -1;
    int scroll_ = 0;

    // lua 的 _加点 / _数据.潜力 本地预览
    int pending_[4] = { 0, 0, 0, 0 };
    int pendingPotential_ = 0;

    SummonStore::Stats preview_{};

    HeroAnim anim_;
    int animShape_ = 0;
    uint32_t animDye_ = 0;
    bool animLoaded_ = false;

    std::string toast_;
    uint32_t toastUntil_ = 0;
};
