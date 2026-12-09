#pragma once
// ============================================================================
//  NeidanPanel.h -- 内丹栏（lua 界面\窗口\召唤\内丹栏.lua）
//
//  窗口 256x357，取经典红木窗口(256,357,'内丹栏')：
//    · 分割横线 (22,68) 宽 210
//    · 列表框底图 118x22 @ (108,85)/(108,108)/(108,131)
//      列表框底图 195x100 @ (31,159)
//      列表框底图 160x23  @ (66,264)
//    · 标签「技能名称」(30,87) /「等    级」(30,110) /「元    气」(30,133) /「经验」(30,267)
//    · 内丹图标行：内丹按钮.tcp 17x17 格 @ (68 + i*21, 50)，选中画框
//    · 名称(112,88) 等级(112,111) 元气(112,134) 经验(70,267) 介绍(40,163,187,92)
//    · 经验进度条 (69,268,152,13)
//    · 转换经验 (18,296,86,24) / 吐出内丹 (130,296,86,24)
//
//  数据：SummonStore 的召唤兽 内丹 数组（技能/等级/转生/点化/经验/元气/最大元气）
//  行为：按钮只回调给 main（转换经验 / 吐出内丹 走 SummonStore，带提示/确认）
// ============================================================================

#include <SDL2/SDL.h>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "UIWindow.h"
#include "Was.h"
#include "MultiSelectButton.h"
#include "core/SummonStore.hpp"

class NeidanPanel : public UIWindow
{
public:
    static const int kPanelW = 256;
    static const int kPanelH = 357;

    NeidanPanel();
    ~NeidanPanel() override;

    bool Init(SDL_Renderer* r, int screenW = 0, int screenH = 0);

    // lua 窗口层:打开内丹栏(携带者, i)
    void OpenNeidan(long long roleId, const std::string& nid, int index);
    void CenterOn(int screenW, int screenH);
    void Refresh();                     // 重新读召唤表（存档变了就刷）

    const SummonStore::Summon* Summon() const { return loaded_ ? &summon_ : nullptr; }
    const SummonStore::Neidan* Selected() const;

    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;

    // 按钮回调：main 负责落库 + 提示 + 刷新（lua __rpc）
    std::function<void(const std::string&)> OnConvertExp;   // 召唤_内丹经验转换
    std::function<void(const std::string&)> OnSpit;         // 召唤_吐出内丹
    std::function<void(const std::string&)> OnToast;        // 提示窗口文案

protected:
    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;
    void OnMove() override;

private:
    void Layout();
    void DrawContent();
    void DrawIcons();
    void DrawTexts();
    void DrawProgress();
    bool IconHit(int mx, int my, int* index) const;
    bool InListArea(int mx, int my) const;

private:
    SDL_Renderer* r_ = nullptr;
    int screenW_ = 0, screenH_ = 0;

    Was base_, flower_, sep_, listBox_, bar_, icon_;
    SummonStore::Summon summon_;
    bool loaded_ = false;
    bool inited_ = false;
    long long roleId_ = 0;
    std::string nid_;
    int select_ = 0;
    int hover_ = -1;

    std::unique_ptr<MultiSelectButton> closeBtn_;
    std::unique_ptr<MultiSelectButton> convertBtn_;
    std::unique_ptr<MultiSelectButton> spitBtn_;
};
