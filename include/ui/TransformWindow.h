#pragma once
// ============================================================================
//  TransformWindow -- 七十二变窗口（lua 界面\窗口\人物\七十二变.lua）
//
//  561x371，背景 gires2/0xBD566902.tcp，居中
//  · 卡片说明 (37,54,127,281)，F12 富文本
//  · 卡片图 (197,60)，card/<物品id>.tcp
//  · 卡册列表 (394,54,126,280)，列：类型(2,35) 名称(40,65) 数量(105,20)，行高18
//  · 取出卡片 (234,320,86x24)
//  数据：角色 数据 blob 的 变身卡册 = {强法={}, 抗性={}, 物理={}}
// ============================================================================

#include <SDL2/SDL.h>
#include <functional>
#include <string>
#include <vector>

#include "UIWindow.h"
#include "RichText.h"
#include "WasButton.h"
#include "core/LuaValue.hpp"
#include "res/Was.h"

class RoleInfo;

class TransformWindow : public UIWindow
{
public:
    struct Card
    {
        std::string type;
        std::string name;
        long long   count = 0;
        long long   level = 0;
        long long   affinity = 0;
        std::string kind;
        LuaValue    raw;
    };

    bool Init(SDL_Renderer* r, int screenW, int screenH);
    void SetRole(RoleInfo* role);
    void Toggle(int screenW, int screenH);
    void CenterOn(int screenW, int screenH);

    void Update() override;
    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;

    std::function<void()> OnBagChanged;      // 取出卡片后刷新背包窗
    std::function<void(const std::string&)> OnToast;
    std::function<void()> OnChanged;         // 卡册变化后刷新属性窗（可选）

    int  CardCount() const { return (int)cards_.size(); }

protected:
    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;
    void OnMove() override;

private:
    void Layout();
    void Reload();
    void SelectCard(int index);
    void TakeSelected();
    void DrawList();
    void DrawBar();
    int  RowAt(int mx, int my) const;
    int  MaxScroll() const;
    std::string BuildDesc(const Card& c) const;

    SDL_Renderer* renderer_ = nullptr;
    RoleInfo*     role_ = nullptr;

    Was       panel_;
    Was       closeWas_;
    Was       redWas_;
    Was       cardWas_;
    WasButton closeBtn_;
    WasButton takeBtn_;

    bool inited_ = false;
    bool closeLoaded_ = false;
    bool redLoaded_ = false;
    bool cardLoaded_ = false;

    int screenW_ = 0;
    int screenH_ = 0;
    int selected_ = -1;
    int scroll_ = 0;

    RichText desc_;
    std::vector<Card> cards_;
    int cardId_ = -1;
};
