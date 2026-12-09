#pragma once

// TeamWindow.h -- lua 界面\窗口\界面\界面_队伍.lua
//   背景 gires2/0xF5B8E062.tcp；队伍列表 (25,92) 283x142，行高 20，四列（名称/等级/种族/性别）
//   按钮（红木中按钮，宽 86）：踢出队伍(50,250) 离开队伍(200,250)
//                                移交队长(50,300) 请求列表(200,300)
//   单机版队伍成员只有自己（角色创建队伍时置队长），离开队伍 = 本地清队伍状态 + 摘掉头顶队长特效。

#include <functional>
#include <string>
#include <vector>

#include "UIWindow.h"
#include "res/Was.h"
#include "WasButton.h"

class TeamWindow : public UIWindow
{
public:
    struct Member
    {
        std::string name;
        std::string levelText;   // lua: 转生..'转'..等级
        std::string race;             // 人/魔/仙/鬼
        std::string sex;              // 男/女
        bool isLeader = false;
    };

    TeamWindow();
    ~TeamWindow() override;

    bool Init(SDL_Renderer* r, int screenW, int screenH);
    void Toggle(int screenW, int screenH);
    void SetMembers(const std::vector<Member>& members);
    void CenterOn(int screenW, int screenH);

    void Update() override;
    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;

    // 离开队伍成功（本地清状态 + 摘特效）后回调
    std::function<void()> OnLeaveTeam;
    std::function<void(const std::string&)> OnToast;

protected:
    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;
    void OnMove() override;

private:
    void Layout();
    int  RowAt(int mx, int my) const;
    int  MaxScroll() const;
    bool SelectAt(int index);
    void RequestLeave();

private:
    Was        panel_;
    Was        closeWas_;
    Was        redWas_;
    WasButton  closeBtn_;
    WasButton  kickBtn_;
    WasButton  leaveBtn_;
    WasButton  transferBtn_;
    WasButton  requestBtn_;

    bool closeLoaded_ = false;
    bool redLoaded_ = false;

    int screenW_ = 800;
    int screenH_ = 600;
    int panelW_ = 333;
    int panelH_ = 356;

    std::vector<Member> members_;
    int  selected_ = -1;
    int  scroll_ = 0;
};
