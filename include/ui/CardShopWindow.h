#pragma once
// ============================================================================
//  CardShopWindow -- 丹青生「出售变身卡」窗（lua 界面\窗口\npc\变身卡.lua）
//
//  722×465 经典红木：左侧 452×334 五列卡册（卡名/种类/亲和/价格/五行），
//  顶部名称查询 + 抗性/物理/强法三分类；右侧 185×200 介绍、50×50 卡图标、
//  数量输入、单价/总额/现金、购买按钮。
//  购买走 CardStore::Buy（lua 角色_添加变身卡）。
// ============================================================================

#include <SDL2/SDL.h>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "UIWindow.h"
#include "Was.h"
#include "WasButton.h"
#include "core/CardStore.hpp"
#include "ui/RichText.h"

class RoleInfo;
class Image;

class CardShopWindow : public UIWindow
{
public:
    ~CardShopWindow() override;

    bool Init(SDL_Renderer* r, int screenW, int screenH);
    void SetRole(RoleInfo* role);
    void Toggle(int screenW, int screenH);
    void CenterOn(int screenW, int screenH);

    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;

    std::function<void(const std::string&)> OnToast;
    std::function<void()> OnChanged;

protected:
    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;
    void OnMove() override;

private:
    void LoadAssets();
    void LayoutControls();
    void Reload();
    void RebuildList();
    void Select(int index);
    void DrawPanel();
    void DrawTabs();
    void DrawList();
    void DrawInfo();
    void DrawInputs();
    void DrawTooltip();
    SDL_Texture* IconTexture(const std::string& name, int fallbackId);
    int RowAt(int mx, int my) const;
    std::string DescText(const TransformCardDef& c) const;

    SDL_Renderer* renderer_ = nullptr;
    RoleInfo* role_ = nullptr;
    int screenW_ = 0, screenH_ = 0;

    Was panelBase_, panelFlower_, textBox_, listTitle_, cellWas_, radioWas_, smallBtn_, closeWas_, tipWas_;
    bool assetsLoaded_ = false;
    std::unique_ptr<WasButton> closeBtn_;
    std::unique_ptr<WasButton> queryBtn_;
    std::unique_ptr<WasButton> buyBtn_;
    std::unique_ptr<WasButton> radioBtn_[3];

    int kind_ = 0;                 // 0 抗性 / 1 物理 / 2 强法
    int selected_ = -1;            // filtered_ 下标
    int scroll_ = 0;
    int qty_ = 1;
    int focus_ = 0;                // 0 无 / 1 查询 / 2 数量
    std::string search_;
    std::string qtyText_ = "1";
    std::vector<const TransformCardDef*> filtered_;
    std::vector<const TransformCardDef*> all_;
    std::map<int, std::unique_ptr<Image>> icons_;
    std::map<int, bool> iconMissing_;
    RichText desc_;

    bool hover_ = false;
};
