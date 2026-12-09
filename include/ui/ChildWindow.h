#pragma once
// ============================================================================
//  ChildWindow.h -- 孩子窗口（lua 界面\窗口\界面\孩子.lua，400x480）
//
//  背景 gires2/0xCB73AC69.tcp；孩子列表 (174,37,63,110)；属性文本 x=20/98、
//  数值 x=56/138，y=37/58/81/104/127；名称输入 (109,164,150,18)；
//  天资 1/2/3 (18,158/186/214,75)；更改乳名(115,190)、参战(115,220)、
//  使用(178,220)、整组使用(241,220)；装备 4 格 (260,42)；道具栏 (35,255,305,203)。
//
//  领养入口在 NPC 超级管家（菜单 3|领养孩子），最多 8 个，存角色 数据 blob。
// ============================================================================

#include <SDL2/SDL.h>
#include <array>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "UIWindow.h"
#include "Was.h"
#include "MultiSelectButton.h"
#include "TextBox.h"
#include "res/HeroAnim.h"
#include "res/Image.h"
#include "core/ChildStore.hpp"
#include "core/ItemStore.hpp"

struct RoleInfo;

class ChildWindow : public UIWindow
{
public:
    static const int kPanelW = 400;
    static const int kPanelH = 480;

    ChildWindow();
    ~ChildWindow() override;

    bool Init(SDL_Renderer* r, int screenW = 0, int screenH = 0);

    void Toggle(int screenW, int screenH);
    void CenterOn(int screenW, int screenH);

    // 进窗口时调用：绑定角色并读 数据 blob 的 孩子
    void SetRole(RoleInfo* role);
    void Refresh();

    bool HasChildren() const { return !children_.empty(); }

    // 提示文本（lua 窗口层:提示窗口）
    std::function<void(const std::string&)> OnToast;
    // 天资描述（lua 窗口层:打开天资）
    std::function<void(const std::string&)> OnShowTalent;

    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;
    void Update() override;

protected:
    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;
    void OnMove() override;

private:
    void Layout();
    void SelectChild(int idx);
    void LoadEquips();
    void LoadBag();
    void RebuildBagMap();
    int  PageCount() const;
    void EnsureAnim();
    SDL_Texture* IconTexture(const std::string& itemName);
    void DrawTexts();
    void DrawSlots();
    void DrawBag();
    void DrawEquips();
    void DrawTooltip(int bagIndex, int mx, int my);

    bool UseBagItem(int bagIndex, bool all);
    bool EquipBagItem(int bagIndex);
    bool UnequipPart(int part);
    void Save();

    int HitBag(int mx, int my) const;      // 当前页固定格 → bag_ 下标，空格 -1
    int HitEquip(int mx, int my) const;    // 返回部位 1..4

private:
    SDL_Renderer* r_ = nullptr;
    Was panel_;
    Was cellWas_;              // 物品栏-格子.tcp（道具/装备格）
    Was tipWas_;               // 透明框_2.tcp（物品悬停）
    bool tipLoaded_ = false;
    int screenW_ = 0;
    int screenH_ = 0;
    std::unique_ptr<MultiSelectButton> closeBtn_;
    std::unique_ptr<MultiSelectButton> renameBtn_;
    std::unique_ptr<MultiSelectButton> fightBtn_;
    std::unique_ptr<MultiSelectButton> useBtn_;
    std::unique_ptr<MultiSelectButton> useAllBtn_;
    std::unique_ptr<MultiSelectButton> talentBtn_[3];
    std::unique_ptr<MultiSelectButton> tabBtn_[4];   // 右侧物品栏 1..4（lua 孩子物品网格）
    std::unique_ptr<TextBox> nameBox_;

    std::unique_ptr<HeroAnim> anim_;
    int animShape_ = -1;

    RoleInfo* role_ = nullptr;
    long long rid_ = 0;

    std::vector<Child> children_;
    int current_ = 1;                        // 当前序列 1..N
    std::vector<DbItem> equips_;             // 下标 1..4
    std::vector<DbItem> bag_;                // 全部背包（按数据库 位置）
    std::array<int, 24> cellBag_{};          // 当前页固定格 → bag_ 下标；空格 -1
    int tabPage_ = 1;                        // 当前页 1..4（转生+1）
    int selectedBag_ = -1;
    int hoverBag_ = -1;
    int hoverX_ = 0, hoverY_ = 0;

    // 猕猴桃/金丹：待覆盖槽位（点天资按钮确认）
    std::string pendingTalent_;

    std::map<int, Image*> icons_;
    std::map<int, bool> iconMissing_;
};
