#pragma once
// ============================================================================
//  StallBrowseWindow -- 查看购买（lua 界面\窗口\摆摊\查看购买.lua）
//
//  总尺寸 663×516：
//    · 左侧 391×516 经典红木「查看购买」+ 右侧 271×450 记录面板 @(392,9)
//    · 顶部：头像框(19,31)、摊位名(69,46,212,20)、添加好友(288,45,86)、关闭(361,5)、展开记录(372,220)
//    · 出售/收购 小标签按钮 (18,90)/(58,90) 41×25（未选中 20 高下移 5）
//    · 出售页：道具网格 4×6 @(20,118) 步进 51、召唤网格 6 格 @(20,351)、
//      选中对象(22,413)、单价/总价/现金(126,414/440/466)、数量输入(21,470,57,20)、
//      购买(315,438,50)、召唤翻页(358,348)/(358,385)
//    · 收购页：收购网格 2×6 @(42,153)、可出售网格 1×6 @(42,301)、选中对象(64,380)、
//      单价/总价(172,386/412)、数量输入(117,450,102,20)、出售(257,448,50)
//    · 右侧：摊位广告 (5,20,242,115) / 提示("此广告为摊主填写，谨防受骗") / 交易记录(5,160,244,287) / 更新(225,426)
//  本地单机版：查看对象为当前角色自己的摊位（摆摊盘点「预览」），购买/出售不会真的成交。
// ============================================================================

#include <SDL2/SDL.h>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "UIWindow.h"
#include "Was.h"
#include "core/StallStore.hpp"

class RoleInfo;
class TextBox;
class Image;
class RichText;

class StallBrowseWindow : public UIWindow
{
public:
    StallBrowseWindow();
    ~StallBrowseWindow() override;

    bool Init(SDL_Renderer* r, int screenW, int screenH);
    void OpenWith(RoleInfo* seller, int screenW, int screenH);
    void Reload();
    void CenterOn(int screenW, int screenH);

    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;

    std::function<void(const std::string&)> OnToast;

protected:
    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;
    void OnMove() override;

private:
    void LoadAssets();
    void LayoutControls();
    void SelectSale(int idx, bool summon);
    void SelectBuyOrder(int idx);
    void SelectSellable(int idx);
    void RefreshRecordText();

    void DrawClassic(const SDL_Texture* base, const SDL_Texture* flower, int x, int y, int w, int h, const char* title);
    void DrawSmallTab(int x, int y, const char* text, bool on);
    void DrawButton(int x, int y, int w, const char* text, bool enabled = true);
    void DrawCell(int x, int y, int w, int h);
    void DrawOverlay(Was& w, int x, int y);
    void DrawItemIcon(const std::string& name, int x, int y, int w, int h);
    void DrawSummonFace(int shape, int x, int y, int w, int h);
    void DrawFace(int shape, int x, int y, int w, int h);
    void DrawBase();
    void DrawSellTab();
    void DrawBuyTab();
    void DrawRecord();
    void DrawBox(TextBox* box, int x, int y);
    SDL_Texture* ItemTex(const std::string& name);
    SDL_Texture* FaceTex(int shape);
    SDL_Texture* SummonTex(int shape);

    SDL_Renderer* renderer_ = nullptr;
    RoleInfo* seller_ = nullptr;
    int screenW_ = 0, screenH_ = 0;
    bool sellTab_ = true;
    bool recordVisible_ = true;
    StallStore::Snapshot snap_;
    std::string recordMarkup_;

    Was panelBase_, panelFlower_, closeWas_, smallTabWas_, cellWas_, boxWas_, titleWas_, tabBarWas_, avatarFrameWas_, expandWas_, upWas_, downWas_, redBtnWas_, friendBtnWas_, smallBtnWas_;
    Was selectFrame_, highlightFrame_;   // gires2/dialog/selectframe.tcp / high_light_frame.tcp
    bool closeLoaded_ = false;
    bool assetsLoaded_ = false;
    std::unique_ptr<TextBox> qtyBox_;
    RichText* adText_ = nullptr;
    RichText* recordText_ = nullptr;
    RichText* tipText_ = nullptr;

    // 出售页选中
    int itemPage_ = 0;
    int summonPage_ = 0;
    int selKind_ = 0;
    int selIndex_ = -1;   // 出售页当前选中格在本页内的下标（物品网格2 selectframe）
    StallStore::SaleItem selObj_;
    long long unitPrice_ = 0;
    int qty_ = 0;

    // 收购页
    int selOrder_ = -1;
    std::string buyName_;
    long long buyUnit_ = 0;
    std::vector<StallStore::SaleItem> sellable_;
    int sellableSel_ = -1;
    long long sellUnit_ = 0;
    long long sellQty_ = 0;

    std::map<std::string, std::unique_ptr<Image>> itemIcons_;
    std::map<int, std::unique_ptr<Image>> faces_;
    // 召唤头像 tcp 必须由 Was 解码（Image 只吃 tga/bmp）
    std::map<int, std::unique_ptr<Was>> summonFaces_;
    std::map<int, bool> summonMissing_;
};