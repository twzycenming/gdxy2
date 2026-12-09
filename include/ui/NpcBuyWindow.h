#pragma once
// ============================================================================
//  NpcBuyWindow -- NPC 购买窗（lua 界面\窗口\npc\购买.lua）
//
//  lua 口径：
//    窗口 345x436，底图 gires2/0x39FDC699.tcp
//    商店网格 (17,45,305,203)：格子 50x50，1x1，4 行 6 列（最多 24 件）
//    价格 (143,272,140,16)、数量 (143,298,140,16)、总额 (143,326,140,16)、
//    现金 (143,353,140,16)
//    购买按钮 (165,390,50,24)，文案 "购买"
//    网格左键弹起：第一次点选中该件（数量=1，价格/总额=单价）；
//                  再点同一件 → 数量+1，总额=单价×数量
//    购买按钮 → return 选中下标, 数量 → 服务端 商店:购买（银两/背包校验）
//
//  单机版：商品来自 tools/gen_npc_shop.py 静态表；OnBuy 回调给 main 走
//          NpcShop::Buy（查银子 → 入库 → 扣银两），本窗只负责界面/提示。
// ============================================================================

#include <SDL2/SDL.h>

#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "res/Was.h"
#include "ui/UIWindow.h"

class MultiSelectButton;
class Image;

struct NpcBuyItem
{
    std::string name;
    std::string category;
    std::string attr;            // lua list 的 属性 原文
    int         price  = 0;
    int         itemId = 0;      // 查 物品表 得到（图标/描述用）
};

class NpcBuyWindow : public UIWindow
{
public:
    NpcBuyWindow();
    ~NpcBuyWindow() override;

    bool Init(SDL_Renderer* r, int screenW = 0, int screenH = 0);
    void CenterOn(int screenW, int screenH);

    // 打开某家商店（shop = lua NPC 脚本里写的 scripts/shop/xxx.lua）
    bool OpenShop(const std::string& shop, long long roleId, int screenW, int screenH);

    // 购买回调：index = 商品下标（0 基），qty = 数量；msg 回填提示；返回 true=成功
    std::function<bool(int index, int qty, std::string* msg)> OnBuy;

    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;

    void ShowToast(const std::string& utf8, int ms = 1800);

    // 自检用：把悬停态挂到网格第 idx 格（0 基），并返回鼠标坐标
    void DebugHoverCell(int idx);
    int  DebugMouseX() const { return mouseX_; }
    int  DebugMouseY() const { return mouseY_; }

    static const int kPanelW = 345;
    static const int kPanelH = 436;

protected:
    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;
    void OnMove() override;

private:
    void Layout();
    void RefreshMoney();
    int  CellAt(int mx, int my) const;       // 0 基返回；-1 未命中
    void SelectCell(int cell);
    void RebuildItems();
    SDL_Texture* IconTexture(int itemId);
    void ClearIcons();

    SDL_Renderer* r_ = nullptr;
    int screenW_ = 0, screenH_ = 0;

    Was panelWas_;
    Was selectWas_;
    Was tipWas_;
    std::unique_ptr<MultiSelectButton> closeBtn_;
    std::unique_ptr<MultiSelectButton> buyBtn_;

    std::string shop_;
    long long   roleId_ = 0;
    long long   silver_ = 0;

    std::vector<NpcBuyItem> items_;
    std::vector<SDL_Rect> cellRects_;
    int selected_ = -1;      // 网格下标（0 基）
    int qty_ = 0;

    std::string toast_;
    Uint32 toastUntil_ = 0;

    int hover_ = -1;
    int mouseX_ = 0, mouseY_ = 0;

    std::unordered_map<int, Image*> icons_;
    std::unordered_map<int, bool>   iconMissing_;
};
