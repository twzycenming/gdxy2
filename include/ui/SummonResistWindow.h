#pragma once
// ============================================================================
//  SummonResistWindow.h -- 召唤兽抗性窗（lua 界面\窗口\召唤\抗性.lua）
//
//  289 宽、高度按五组行数动态计算；五组标题条 24 高，行高 15，
//  四列：名称(0,92) 数值(92,58) 名称(147,92) 数值(239,47)。
//  数据来自 SummonStore 存档 + 召唤库天生抗性/五行，只显示非 0 项。
// ============================================================================

#include <SDL2/SDL.h>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "UIWindow.h"
#include "Was.h"
#include "WasButton.h"
#include "core/SummonStore.hpp"

class SummonResistWindow : public UIWindow
{
public:
    static const int kPanelW = 289;

    SummonResistWindow();
    ~SummonResistWindow() override;

    bool Init(SDL_Renderer* r, int screenW = 0, int screenH = 0);
    void SetRole(long long roleId) { roleId_ = roleId; }
    void SetSummon(const SummonStore::Summon& s);
    void Refresh();

    void Toggle(int screenW, int screenH);
    void CenterOn(int screenW, int screenH);

    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;

    // 自测：某组的行数（不含占位）
    int GroupRowCount(int group) const;
    std::string ValueText(const std::string& name) const;

protected:
    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;
    void OnMove() override;

private:
    struct Row
    {
        std::string name;
        std::string value;
    };

    void Layout();
    void BuildRows();
    void DrawHeaders();
    void DrawRows();

private:
    SDL_Renderer* r_ = nullptr;
    int screenW_ = 0;
    int screenH_ = 0;
    bool inited_ = false;

    SummonStore::Summon summon_{};
    bool valid_ = false;
    long long roleId_ = 0;   // 坐骑管制加成要用角色 id 读「坐骑」表

    Was panelWas_;
    Was headerWas_;
    Was closeWas_;
    Was refreshWas_;
    SDL_Texture* panelTex_ = nullptr;
    SDL_Texture* headerTex_ = nullptr;

    std::unique_ptr<WasButton> closeBtn_;
    std::unique_ptr<WasButton> refreshBtn_;

    std::map<std::string, std::string> values_;
    std::vector<std::vector<Row>> groups_;
    int panelH_ = 0;
};
