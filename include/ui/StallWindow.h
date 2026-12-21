#pragma once
// ============================================================================
//  StallWindow -- 摆摊盘点（lua 界面\窗口\摆摊\摆摊盘点.lua）
//
//  总尺寸 712×516：
//    · 左侧 392×516 经典红木窗口「摆摊盘点」：头像框(19,31,46,46)、摊位名(71,47,212,20)、
//      改名(255,45,50)、收摊(320,45,50)、关闭(361,5)、展开记录(376,220)
//    · 出售/收购 小标签按钮 (18,90)/(58,90) 41×25（未选中 20 高下移 5）
//    · 出售页：道具网格 4×6 @(20,116) 步进 51、召唤网格 6 格 @(20,348)、
//      选中对象(22,411)、单价/总价/现金(128,415/441/467)、上架(300,412 50)、
//      更新(300,438 50)、预览(300,464 50)、召唤翻页(362,348)/(362,385)
//    · 收购页：搜索(158,265)、树形列表(24,138,106,148)、物品列表(159,138,184,117)、
//      单价/数量/总价/现金、收购网格 2×6 @(24,375)、搜索(321,261)、收购(282,343)
//    · 右侧 271×450 记录面板 @(393,9)：摊位广告 / 交易记录 / 更改(218,118,40)
//  数据：StallStore（角色 数据.blob「摆摊」）
// ============================================================================

#include <SDL2/SDL.h>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "UIWindow.h"
#include "Was.h"
#include "core/ItemStore.hpp"
#include "core/StallStore.hpp"

class RoleInfo;
class TextBox;
class Image;
class RichText;

class StallWindow : public UIWindow
{
public:
    StallWindow();
    ~StallWindow() override;

    bool Init(SDL_Renderer* r, int screenW, int screenH);
    void SetRole(RoleInfo* role) { role_ = role; }
    void Toggle(RoleInfo* role, int screenW, int screenH);
    void OpenWith(RoleInfo* role, int screenW, int screenH);
    void CenterOn(int screenW, int screenH);

    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;

    std::function<void(const std::string&)> OnToast;
    std::function<void()> OnChanged;
    std::function<void(RoleInfo*)> OnPreview;
    std::function<void(const std::string&, std::function<void(const std::string&)>)> OnEditAd;

protected:
    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;
    void OnMove() override;

private:
    struct TreeRow
    {
        bool isCategory = false;
        std::string category;
        std::string label;
    };

    void LoadAssets();
    void LayoutControls();
    void Reload();
    void RebuildTree();
    void SelectTreeChild(const std::string& category, const std::string& name);
    void RefreshItemList(const std::string& filter = std::string());
    void SelectSaleIndex(int idx, bool summon);
    void DoSellToggle();
    void DoUpdate();
    void DoBuyAdd();
    void DoRemoveByOrder(int idx);

    void DrawClassicPanel(SDL_Texture* base, SDL_Texture* flower, int x, int y, int w, int h, const char* title);
    void DrawSmallTab(int x, int y, const char* text, bool on);
    void DrawButton(int x, int y, int w, const char* text, bool enabled = true);
    void DrawCell(int x, int y, int w, int h);
    void DrawOverlay(Was& w, int x, int y);
    void DrawItemIcon(const std::string& name, int x, int y, int w, int h);
    void DrawSummonFace(int shape, int x, int y, int w, int h);
    void DrawFace(int shape, int x, int y, int w, int h);
    void DrawPanelBase();
    void DrawSellTab();
    void DrawBuyTab();
    void DrawRecordPanel();
    void DrawBox(TextBox* box);

    void ParseMouse();     // 读三个输入框当前数字
    SDL_Texture* ItemTex(const std::string& name);
    SDL_Texture* SummonTex(int shape);
    SDL_Texture* FaceTex(int shape);

    SDL_Renderer* renderer_ = nullptr;
    RoleInfo* role_ = nullptr;
    int screenW_ = 0, screenH_ = 0;
    bool sellTab_ = true;
    bool recordVisible_ = true;
    StallStore::Snapshot snap_;

    Was panelBase_, panelFlower_, closeWas_, smallTabWas_, cellWas_, boxWas_, titleWas_, tabBarWas_, avatarFrameWas_, expandWas_, upWas_, downWas_, redBtnWas_, smallBtnWas_, plusWas_, minusWas_;
    Was selectFrame_, highlightFrame_;   // gires2/dialog/selectframe.tcp / high_light_frame.tcp
    bool closeLoaded_ = false;
    bool assetsLoaded_ = false;

    std::unique_ptr<TextBox> nameBox_, searchBox_, sellPriceBox_, buyPriceBox_, buyCountBox_;
    RichText* adText_ = nullptr;
    RichText* recordText_ = nullptr;

    // 出售页
    int itemPage_ = 0;
    int summonPage_ = 0;
    int selKind_ = 0;        // 0 无 / 1 物品 / 2 召唤
    int selIndex_ = -1;      // 在当前页列表中的下标
    StallStore::SaleItem selObj_;
    int selCount_ = 0;
    long long unitPrice_ = 0;

    // 收购页
    std::vector<TreeRow> tree_;
    std::map<std::string, bool> categoryOpen_;
    int treeScroll_ = 0;
    int selTreeIdx_ = -1;    // 当前选中树行下标（lua GUI树形列表 选中行）
    std::string selCategory_;
    std::vector<std::string> itemNames_;
    std::string selItemName_;
    int itemScroll_ = 0;
    long long buyUnit_ = 0;
    int buyCount_ = 0;
    long long buyPrepaid_ = 0;
    int selOrder_ = -1;      // 当前选中的收购单下标（0 基）
    std::vector<StallStore::SaleItem> sellable_;
    int sellableScroll_ = 0;
    int sellableSel_ = -1;

    std::map<int, std::unique_ptr<Image>> icons_;
    std::map<std::string, std::unique_ptr<Image>> itemIcons_;
    std::map<int, std::unique_ptr<Image>> faces_;
    // 召唤头像 tcp 必须由 Was 解码（Image 只吃 tga/bmp），否则网格里全显示“宝宝”
    std::map<int, std::unique_ptr<Was>> summonFaces_;
    std::map<int, bool> summonFaceMissing_;
};