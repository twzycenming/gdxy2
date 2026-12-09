#pragma once
// ============================================================================
//  BuyWindow.h -- 确认购买（lua 界面\窗口\商城\确定购买.lua）
//
//  396x502，取经典红木窗口(396,502,'确认购买')，叠加：
//      message_box.tga 拉伸 340x170 @ (27,47)    ← 商品图 + 介绍
//      message_box.tga 拉伸 340x94  @ (27,217)   ← 单价/优惠/数量区
//      JMZ「购买数量」@ (86,328) 「消耗仙玉」@ (86,359) 「拥有仙玉」@ (86,390)
//      F14 灰字「暂无可用优惠」@ (149,244)
//      多行文本框.tcp 144x22 @ (162,326) / (162,357) / (162,389)
//      界面分割横3.tcp 宽 296 @ (47,280) / (47,422)
//  文本：介绍 F18 (27,60,333,18)「你确定购买#G名称#W吗？」
//        单价 F18 (27,288,333,18)「单价(原价)#G价格仙玉」
//        消耗 (165,360,135,14)  仙玉 (165,392,135,14)
//      数字输入 (165,329,135,15) 最大值 99，白字
//      红木中按钮「确认购买」(148,437,w=100)
// ============================================================================

#include <SDL2/SDL.h>
#include <functional>
#include <memory>
#include <string>

#include "UIWindow.h"
#include "Was.h"
#include "WasButton.h"
#include "TextBox.h"      // 与主程序底部聊天框同一个输入框接口（数字模式 + 竖条光标）
#include "res/Image.h"

class BuyWindow : public UIWindow
{
public:
    BuyWindow();
    ~BuyWindow() override;

    bool Init(SDL_Renderer* r, int screenW = 0, int screenH = 0);

    // lua 窗口层:打开确认购买窗口(t, xy, p, i)：居中 + 单价/数量复位 + 刷新商品
    void OpenFor(const char* utf8Name, int price, long long xianyu, int cat, int index);

    void SetXianYu(long long v) { xianyu_ = v; }
    void RefreshAfterPurchase(long long xianyu);
    void ShowToast(const std::string& msg, int ms = 2000);

    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;

    // 确认购买：cat/index 是商城里的位置，count 是购买数量（1..99）
    std::function<void(int cat, int index, int count)> OnConfirm;

    int Count() const;   // 从输入框取数量并裁剪到 1..99（lua 数量输入 最大值=99）

protected:
    bool IsInWindow(int mx, int my) const override;
    void OnMove() override;          // 拖动窗口时子控件跟着走
    bool IsDragArea(int mx, int my) const override;

private:
    void Layout();
    void LayoutWidgets();          // 只摆子控件，不改窗口位置
    void SetCount(int v);
    int  Consume() const;

    void Confirm();

private:
    static const int kPanelW = 396;
    static const int kPanelH = 502;

    std::string name_;
    int         price_ = 0;
    int         count_ = 1;
    std::unique_ptr<TextBox> qtyBox_;   // 购买数量输入（统一输入框接口，带光标竖线）
    long long   xianyu_ = 0;
    int         cat_ = 0, index_ = 0;

    std::string toast_;
    Uint32      toastUntil_ = 0;

    // 素材
    Was panelWas_;      // 普通界面底
    Was flowerWas_;     // 普通界面花
    Was inputWas_;      // 多行文本框
    Was splitterWas_;   // 界面分割横3
    Was midBtnWas_;     // 按钮（中按钮）
    Was closeWas_;      // 关闭按钮
    std::unique_ptr<WasButton> closeBtn_;
    std::unique_ptr<WasButton> confirmBtn_;
    Image* boxImg_ = nullptr;   // message_box.tga
    SDL_Texture* boxTex_ = nullptr;
    int boxW_ = 0, boxH_ = 0;

    Image* iconImg_ = nullptr;  // item/item120 图标（图标120）
    SDL_Texture* iconTex_ = nullptr;
    int iconItemId_ = -1;
};
