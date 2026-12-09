#pragma once
// ============================================================================
//  TradeWindow.h -- 交易窗（照 lua 界面\窗口\界面\界面_交易.lua）
//
//  531x496，背景 ui/jiaoyi.tcp，居中；关闭按钮 (-39,0)。
//    · 道具网格（我的背包） (188,44,309,207)：6 列 4 行，格 50 间距 1
//    · 我方现金 文本 (56,246) / 我方银两 数字输入 (56,268,117,15)
//    · 我方确认 多选按钮 (142,286)   确定按钮 (175,277,50)
//    · 对方确认 多选按钮 (477,256)（只读显示）
//    · 对方名字 (280,280) "等级 级名字" / 对方银两 (350,258)
//    · 我方道具网格 (15,307) 10 格；对方道具网格 (286,306) 10 格
//
//  交互：
//    左键点背包格子 → 整格提交到我方道具网格（最多 10 格，再点一次收回）
//    点「我方确认」→ 锁定物品/银两（lua 角色_交易确认）
//    点「确定」  → 双方都确认后结算（lua 角色_交易确定）
//    关窗        → 角色_交易结束（取消整场交易）
// ============================================================================

#include <SDL2/SDL.h>
#include <array>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "UIWindow.h"
#include "Was.h"
#include "MultiSelectButton.h"
#include "TextBox.h"
#include "res/Image.h"
#include "war/Inventory.h"
#include "core/PlayerTrade.h"

struct RoleInfo;

class TradeWindow : public UIWindow
{
public:
    static const int kPanelW = 531;
    static const int kPanelH = 496;

    TradeWindow();
    ~TradeWindow() override;

    bool Init(SDL_Renderer* r, int screenW = 0, int screenH = 0);
    bool Begin(int screenW, int screenH, const PlayerTrade::Session& s,
               const RoleInfo* role);
    void CenterOn(int screenW, int screenH);
    void RefreshBag();

    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;
    void Update() override;
    void Close() override;

    // 提示（窗口内错误，例如银两超过现金）
    std::function<void(const std::string&)> OnToast;

protected:
    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;
    void OnMove() override;

private:
    struct OfferEntry
    {
        int                    bagSlot = -1;
        PlayerTrade::OfferItem item;
    };

    void Layout();
    void RebuildCellMap();
    int  SlotAt(int mx, int my) const;              // 背包格 → slots_ 下标
    int  OfferSlotAt(int mx, int my) const;         // 我方道具网格槽 → offer_ 下标
    int  PeerSlotAt(int mx, int my) const;          // 对方道具网格槽（只读，返回槽号）

    SDL_Texture* IconTexture(int itemId);
    void         ClearIcons();

    void DrawBagGrid();
    void DrawOfferGrid();
    void DrawPeerGrid();
    void DrawTexts();

    long long SilverValue() const;
    bool      PublishCurrent(bool locked);
    std::vector<PlayerTrade::OfferItem> OfferItems() const;
    void      LockOffer();

private:
    SDL_Renderer*    r_ = nullptr;
    const RoleInfo*  role_ = nullptr;
    long long        myRid_ = 0;

    Was panelWas_;

    std::unique_ptr<MultiSelectButton> closeBtn_;
    std::unique_ptr<MultiSelectButton> myConfirmBtn_;
    std::unique_ptr<MultiSelectButton> okBtn_;
    std::unique_ptr<MultiSelectButton> peerConfirmBtn_;   // 只读显示
    std::unique_ptr<TextBox>           silverBox_;

    PlayerTrade::Session   session_;
    PlayerTrade::PeerOffer peer_;

    std::vector<InvSlot>   slots_;
    std::array<int, 24>    cellSlots_{};
    std::vector<OfferEntry> offer_;

    std::unordered_map<int, Image*> icons_;
    std::unordered_map<int, bool>   iconMissing_;

    bool locked_    = false;
    bool confirmed_ = false;

    int hoverBag_   = -1;
    int hoverOffer_ = -1;

    int screenW_ = 0, screenH_ = 0;

    // lua 布局常量
    static const int kBagX = 188, kBagY = 44, kBagW = 309, kBagH = 207, kBagStep = 51;
    static const int kOfferBaseX = 15,  kOfferBaseY = 307;
    static const int kPeerBaseX  = 286, kPeerBaseY  = 306;
};
