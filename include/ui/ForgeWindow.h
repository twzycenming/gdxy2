#pragma once
// ============================================================================
//  ForgeWindow -- 装备打造窗口（lua 界面\窗口\npc\装备打造.lua，370×422）
//
//  布局完全照 lua：
//    顶部 两个提交格(88,54)/(220,54) 60×60 + 标题(88,33)/(220,33)
//    消耗文本(140,130) / 银子文本(140,157)
//    确定按钮 "升级" (276,141) 60×24
//    底部 物品网格 (21,185) 6×4，51 步进、52 格
//  逻辑：ForgeStore（lua 对象\角色\作坊.lua:1574-1668）
//    · 点背包物品 → 依次填进两个提交格（lua 左/右键都走这一步）
//    · 右键提交格 → 取回
//    · 两格齐全 → 角色_提交装备打造材料 → 显示所需金额；确定 → 角色_装备打造
//  补充：lua 这扇窗没有物品栏翻页按钮，这里用鼠标滚轮换 1..4 页（不增加控件）。
// ============================================================================

#include <SDL2/SDL.h>
#include <array>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "UIWindow.h"
#include "Was.h"
#include "WasButton.h"
#include "core/CraftStore.hpp"
#include "core/ForgeStore.hpp"
#include "core/ItemStore.hpp"
#include "res/Image.h"

class RoleInfo;

class ForgeWindow : public UIWindow
{
public:
    ~ForgeWindow() override;

    bool Init(SDL_Renderer* r, int screenW, int screenH);
    void SetRole(RoleInfo* role);
    // 同一扇 370×422 两格窗复用：装备打造 / 宝石合成 / 炼妖合成 / 宝石镶嵌
    void SetKind(CraftStore::Kind kind);
    void SetForgeMode();
    CraftStore::Kind Kind() const { return kind_; }
    void Toggle(int screenW, int screenH);
    void CenterOn(int screenW, int screenH);
    void Reload();

    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;

    std::function<void()> OnBagChanged;
    std::function<void(const std::string&)> OnToast;

protected:
    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;
    void OnMove() override;

private:
    void LoadAssets();
    void LayoutControls();
    void ReloadBag();
    void RebuildBagMap();
    int  PageCount() const;
    void SetPage(int page);
    void AddBagItem(int bagIndex);
    void RemoveSubmit(int slot);
    void RefreshPreview();
    void DoSubmit();
    const char* TitleText() const;
    const char* SlotText(int slot) const;
    const char* ButtonText() const;

    void DrawPanel();
    void DrawSlots();
    void DrawTexts();
    void DrawBagGrid();
    void DrawTooltip(int bagIndex);

    SDL_Texture* FrameTex(Was& w);
    SDL_Texture* IconTexture(int itemId);
    int  BagCellAt(int mx, int my) const;
    int  SubmitSlotAt(int mx, int my) const;
    void BagCellRect(int cell, int* x, int* y, int* w, int* h) const;
    void SubmitRect(int slot, int* x, int* y, int* w, int* h) const;

    SDL_Renderer* renderer_ = nullptr;
    RoleInfo*     role_ = nullptr;
    int screenW_ = 0;
    int screenH_ = 0;
    CraftStore::Kind kind_ = CraftStore::Kind::GEM_SYNTH;
    bool craftMode_ = false;              // false = 冯铁匠装备打造（ForgeStore）

    Was panelBase_;
    Was panelFlower_;
    Was cellBg_;
    Was cellFrame_;
    Was titleBar_;
    Was smallBtn_;
    Was closeWas_;
    Was tipWas_;

    std::unique_ptr<WasButton> closeBtn_;
    std::unique_ptr<WasButton> submitBtn_;

    std::vector<DbItem> bag_;
    std::array<int, 24> cellBag_{};        // 当前页 24 格 → bag_ 下标，空 -1
    int page_ = 1;

    std::array<std::string, 2> submitNid_;
    std::array<std::string, 2> submitName_;
    ForgeStore::Preview preview_;
    long long silver_ = 0;
    int hoverBag_ = -1;
    int hoverSubmit_ = -1;

    std::map<int, Image*> icons_;
    std::set<int> iconMissing_;
    bool assetsLoaded_ = false;
    bool tipLoaded_ = false;
};
