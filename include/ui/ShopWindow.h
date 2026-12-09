#pragma once
// ============================================================================
//  ShopWindow.h -- 多宝阁（lua 界面\窗口\商城\多宝商城.lua）
//
//  窗口 736x485，lua 取经典红木窗口(w,h,'多宝阁')：
//      普通界面花.tcp 取区域(0,0,w-6,h-3) @ (3,0)
//      普通界面底.tcp 九宫拉伸 w×h @ (0,0)
//  叠加（局部坐标，均以窗口左上为原点）：
//      列表框底图 100x22 @ (100, 435)         ← 仙玉数值框
//      JMZ「拥有仙玉」 @ (30, 435)
//      标签栏底图 拉伸宽 700 @ (19, 61)
//      列表框底图 66x23 @ (310, 435)          ← 页数框
//      关闭按钮 @ (w-25, 0)
//  文本：仙玉文本 (103,439,92,14) / 提示文本 (21,82,600,20) / 页数文本 (331,439,58,14)
//  分类标签：x = 42 + i*72 - 72, y = 26, w = 70（标签.tcp 常态 32 高、选中 41 高）
//  商品列表：@ (20,100) 697x299，行高 100，三列 x=0/234/468 各 229x100：
//      简单面板 229x90 @ (x,y)；纯黑格 81x79 @ (x+6,y+6)；名称 F14 @ (x+92,y+8)；
//      图标 70x70 @ (x+10,y+10)；热卖标 @ (x+7,y+3)；
//      价格 F13 @ (x+92,y+31) 文本「价格:#G价格#W仙玉」；
//      红木小按钮「购 买」w=51 @ (x+93,y+69)
//  底部：首页(256,436,w34) 末页(393,436,w34) 上一页(290,435) 下一页(373,435)
// ============================================================================

#include <SDL2/SDL.h>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "UIWindow.h"
#include "Was.h"
#include "WasButton.h"
#include "core/DatabaseInit.hpp"
#include "res/Image.h"

class ShopWindow : public UIWindow
{
public:
    ShopWindow();
    ~ShopWindow() override;

    // role 用于显示仙玉（uid = role->DBNum("uid")）
    bool Init(SDL_Renderer* r, const RoleInfo* role, int screenW = 0, int screenH = 0);

    void SetRole(const RoleInfo* role) { role_ = role; }

    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;

    // 打开（lua 窗口层:打开多宝阁 → 置坐标居中 → 角色_打开商城 → 建分类 → 选中第 1 类）
    void OpenShop();
    void Refresh();                 // 重读仙玉 + 当前分类当前页

    int  CurrentCategory() const { return cat_; }
    int  CurrentPage() const { return page_; }
    long long XianYu() const { return xianyu_; }

    // 点击某件商品的「购 买」→ 交给外部打开确认购买窗口（参数=分类下标, 分类内下标）
    std::function<void(int cat, int itemIndex)> OnBuy;
    // 购买后外部刷新仙玉
    void NotifyPurchaseDone();

    void ShowToast(const std::string& utf8Msg, int ms = 1800);

    int  BgWidth()  const { return kPanelW; }
    int  BgHeight() const { return kPanelH; }

    // 自检用：把悬停态挂到当前页第 idx 件（0 基），并返回鼠标坐标
    void DebugHoverItem(int idx);
    int  DebugMouseX() const { return mouseX_; }
    int  DebugMouseY() const { return mouseY_; }
    int  X() const { return windowX; }
    int  Y() const { return windowY; }

protected:
    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;
    // 拖动窗口时 windowX/windowY 变化：必须重建 tabRects_/buyRects_/pageRects_，
    // 否则分类、购买、翻页按钮的命中矩形（以及用 pageRects_ 绘制的翻页按钮）会停在旧坐标。
    void OnMove() override;

private:
    void Layout();
    void EnsureXianYu();
    void RebuildTabs();
    int  ItemsPerPage() const { return 9; }      // 列表 697x299、行高 100 → 三行三列（对齐 lua）
    int  PageCount() const;
    void ClampPage();

    SDL_Texture* ItemIcon(int itemId);

    void DrawWindowBg();
    void DrawItemTooltip();      // lua 多宝商城 商品格 获得鼠标 → 物品提示(x+30,y+30)

private:
    static const int kPanelW = 736;
    static const int kPanelH = 485;

    const RoleInfo* role_ = nullptr;
    long long       uid_   = 0;
    long long       xianyu_ = 0;

    int  cat_  = 0;
    int  page_ = 1;

    std::string toast_;
    Uint32      toastUntil_ = 0;

    // 素材
    Was flowerWas_;      // 普通界面花
    Was panelWas_;       // 普通界面底
    Was tabWas_;         // 标签
    Was smallBtnWas_;    // 小按钮
    Was listBgWas_;      // 列表框底图
    Was tabBarWas_;      // 标签栏底图
    Was closeWas_;       // 关闭按钮
    Was cellWas_;        // 简单面板
    Was hotWas_;         // 多宝_热卖
    Was arrowLWas_;      // 左键按钮
    Was arrowRWas_;      // 右键按钮
    Was tipWas_;         // 物品提示底框 透明框_2
    bool hasAssets_ = false;

    // 控件（统一 WasButton：分类标签 / 购买 / 翻页 / 关闭）
    std::vector<std::unique_ptr<WasButton>> tabBtns_;
    std::vector<std::unique_ptr<WasButton>> buyBtns_;
    std::vector<std::unique_ptr<WasButton>> pageBtns_;   // 0 首页 1 末页 2 上一页 3 下一页
    std::unique_ptr<WasButton> closeBtn_;

    // 悬停商品（当前页 0 基）；-1 无
    int hoverItem_ = -1;
    int mouseX_ = 0, mouseY_ = 0;

    std::unordered_map<int, Image*> icons_;
    std::unordered_map<int, bool>   iconMissing_;
};
