#pragma once
// SkillWindow.h
//   对应 lua 界面\窗口\人物\技能.lua：
//     441×395，背景 gires2/0x44CD19AE.tcp
//     技能列表 (26,63,155,306)：名称列 x=3 宽100、熟练度列 x=90 宽56，行高 20
//     技能说明 (236,63,154,306)：门派/师傅/法术系/熟练度/消耗MP + 法术取描述
//   数据来自「技能」表，目录/排序来自 数据\技能库.lua（区域*100+位置）。

#include "UIWindow.h"
#include "res/Was.h"
#include "WasButton.h"
#include "RichText.h"
#include "core/SkillCatalog.hpp"

#include <string>
#include <vector>

class SkillWindow : public UIWindow
{
public:
    static const int kPanelW = 441;
    static const int kPanelH = 395;

    bool Init(SDL_Renderer* r, int screenW, int screenH);
    void SetRole(long long roleId);
    void Toggle(int screenW, int screenH);
    void CenterOn(int screenW, int screenH);

    void Refresh();

    void Update() override;
    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;

protected:
    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;
    void OnMove() override;

private:
    struct Row
    {
        std::string nid;
        std::string name;
        long long   prof = 1;
        const SkillCatalog::Rec* cat = nullptr;
    };

    void Layout();
    void UpdateDesc();
    void DrawList();
    void DrawDesc();
    void DrawBar(int x, int y, int h, int visible, int total, int offset);
    int  RowAt(int mx, int my) const;
    int  ListScrollMax() const;
    int  DescScrollMax() const;

    SDL_Renderer* renderer_ = nullptr;
    Was           panel_;
    Was           closeWas_;
    WasButton     closeBtn_;
    bool          closeLoaded_ = false;
    bool          inited_ = false;

    RichText      desc_;

    long long     roleId_ = 0;
    int           selected_ = -1;
    int           listScroll_ = 0;
    int           descScroll_ = 0;
    int           screenW_ = 0;
    int           screenH_ = 0;

    std::vector<Row> rows_;
};
