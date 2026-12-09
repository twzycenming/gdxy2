#pragma once
// ============================================================================
//  ResistWindow.h -- 人物抗性窗（lua 界面\窗口\人物\抗性.lua）
//
//  尺寸/坐标/素材全部照 lua：
//    · 宽 289，高 = Σ各组行数*15 + 24*5(五个标题条) + 5
//    · 背景 gires4/经典红木/元件按钮/透明框_2.tcp 按宽高九宫拉伸
//    · 五个标题条 gires4/经典红木/元件按钮/抗性-标题.tcp（帧1，24 高）
//    · 每组 4 列：名称(0,92) 数值(92,58) 名称(147,92) 数值(239,47)，行高 15，字号 12
//    · 关闭按钮 ui/gban.tcp @(-28,0)，刷新按钮 ui/sx.tcp @(-50,1)
//  数据：RoleResist（lua 天生抗性 + 抗性上限，随等级变化）
// ============================================================================

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "UIWindow.h"
#include "Was.h"
#include "WasButton.h"
#include "core/DatabaseInit.hpp"
#include "core/RoleResist.hpp"

class ResistWindow : public UIWindow
{
public:
    ResistWindow();
    ~ResistWindow() override;

    // role 可以为空（那就按"无角色"画一个空窗，方便调试）
    bool Init(SDL_Renderer* r, const RoleInfo* role, int screenW = 0, int screenH = 0);

    void SetRole(const RoleInfo* role) { role_ = role; }

    // 重算抗性并按新行数重排（打开时/点刷新/等级变化后调用）
    void Refresh();

    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;

    int  BgWidth()  const { return panelW_; }
    int  BgHeight() const { return panelH_; }

    // 自测/日志用：某组的行数（不含占位）
    int  GroupRowCount(int group) const;
    // 自测用：取某个抗性名的显示文本（没有返回空串）
    std::string ValueText(const std::string& name) const;

protected:
    bool IsInWindow(int mx, int my) const override;
    void OnMove() override;      // 拖动窗口时 关闭/刷新 跟着走
    bool IsDragArea(int mx, int my) const override;

private:
    void Layout();
    void DrawRows();
    void DrawHeaders();

private:
    const RoleInfo* role_;

    Was    panelWas_;
    Was    headerWas_;
    Was    closeWas_;
    Was    refreshWas_;
    SDL_Texture* panelTex_;
    SDL_Texture* headerTex_;

    std::unique_ptr<WasButton> closeBtn_;
    std::unique_ptr<WasButton> refreshBtn_;

    std::map<std::string, double> vals_;
    std::vector<std::vector<ResistRow>> groups_;

    int panelW_;
    int panelH_;
    int screenW_;
    int screenH_;
};
