#pragma once
// ============================================================================
//  DivineForgeWindow -- 何大雷/崔无眠 8 个分支共用的「打造」窗口
//
//  8 个客户端窗口都在 lua 界面\窗口\npc：
//    神兵升级 / 神兵强化 / 神兵精炼 / 神兵炼化
//    灌输灵气 / 仙器升级 / 仙器炼化 / 仙器重铸
//  布局：370×422（灌输 383×422），标题统一「打造」，底部 6×4 背包；
//        双提交格、所需金额/拥有金钱、右侧按钮。
//  逻辑：core/DivineStore（作坊.lua 神兵 2052-2461 / 仙器 1283-1569）。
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
#include "core/DivineStore.hpp"
#include "core/ItemStore.hpp"
#include "res/Image.h"

class RoleInfo;

class DivineForgeWindow : public UIWindow
{
public:
    ~DivineForgeWindow() override;

    bool Init(SDL_Renderer* r, int screenW, int screenH);
    void SetRole(RoleInfo* role);
    void SetMode(DivineStore::Mode mode);
    DivineStore::Mode Mode() const { return mode_; }
    void Toggle(int screenW, int screenH);
    void CenterOn(int screenW, int screenH);
    void Reload();
    // 验收/脚本：按物品名把背包里的整件放进提交格（找不到返回 false）
    bool FillByName(const std::string& name1, const std::string& name2);
    bool FillByNid(const std::string& nid1, const std::string& nid2);

    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;

    std::function<void()> OnBagChanged;
    std::function<void(const std::string&)> OnToast;

protected:
    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;
    void OnMove() override;

private:
    enum class Modal { NONE, RECAST_CONFIRM, COMPARE };

    int  Width() const;
    int  Height() const { return 422; }
    int  SlotX(int slot) const;
    int  SlotY() const { return 59; }
    int  SlotSize() const;
    int  BagX() const;
    int  BagY() const { return 187; }
    int  ButtonX() const;
    int  ButtonW() const;
    int  ButtonY() const { return 141; }

    void LoadAssets();
    void LayoutControls();
    void ReloadBag();
    void RebuildBagMap();
    int  PageCount() const;
    void SetPage(int page);
    void AddBagItem(int bagIndex);
    void RemoveSubmit(int slot);
    void RefreshPreview(bool notify = false);
    void DoSubmit();
    void DoRecast();

    const char* TitleText() const { return "打造"; }
    const char* ButtonText() const;

    void DrawPanel();
    void DrawSlots();
    void DrawTexts();
    void DrawBagGrid();
    void DrawModal();
    void DrawTooltip(int bagIndex);

    SDL_Texture* FrameTex(Was& w);
    SDL_Texture* IconTexture(int itemId);
    int  BagCellAt(int mx, int my) const;
    int  SubmitSlotAt(int mx, int my) const;
    void BagCellRect(int cell, int* x, int* y, int* w, int* h) const;
    void SubmitRect(int slot, int* x, int* y, int* w, int* h) const;
    SDL_Rect ModalRect() const;
    bool InModalButton(int mx, int my, int index, int* count) const;

    void OpenCompare(const DivineStore::Outcome& out);
    void CloseModal();

    SDL_Renderer* renderer_ = nullptr;
    RoleInfo*     role_ = nullptr;
    int screenW_ = 0;
    int screenH_ = 0;
    DivineStore::Mode mode_ = DivineStore::Mode::DIVINE_UPGRADE;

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
    std::array<int, 24> cellBag_{};
    int page_ = 1;

    std::array<std::string, 2> submitNid_;
    std::array<std::string, 2> submitName_;
    DivineStore::Preview preview_;
    long long silver_ = 0;
    bool retain_ = false;

    Modal modal_ = Modal::NONE;
    DivineStore::Outcome compare_;
    std::string confirmStone_;
    bool hasLastPair_ = false;
    bool lastRetain_ = false;
    std::array<std::string, 2> lastNid_;
    std::array<std::string, 2> lastName_;

    int hoverBag_ = -1;
    int hoverSubmit_ = -1;

    std::map<int, Image*> icons_;
    std::set<int> iconMissing_;
    bool assetsLoaded_ = false;
    bool tipLoaded_ = false;
};
