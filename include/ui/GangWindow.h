#pragma once
// ============================================================================
//  GangWindow.h -- lua 帮派 6 个窗口的 C++ 实现（一个窗口对象按模式切换）
//
//  lua 界面\窗口\帮派\：
//    界面_帮派_帮派创建.lua   534x124  gires2/0x078463CB.tcp
//    界面_帮派_加入帮派.lua   334x443  gires2/0xF221A4EF.tcp
//    界面_帮派_帮派响应.lua   360x452  gires3/0xD5116E60.tcp
//    界面_帮派_帮派现状.lua   523x426  gires2/0xEA1D3980.tcp
//    界面_帮派_帮派管理.lua   441x451  gires2/0x8B0B5D8C.tcp
//    界面_帮派_帮派任命.lua   120x327  gires2/0x78AF50C5.tcp
//
//  入口：
//    · 长安帮派总管菜单 1/2/3（建立/响应/加入）
//    · 底部按钮栏「帮派(Alt+B)」→ 帮派现状
//    · 帮派现状「帮派管理」→ 帮派管理，管理「任命」→ 帮派任命
// ============================================================================

#include <SDL2/SDL.h>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "core/GangStore.hpp"
#include "res/Was.h"
#include "ui/MultiSelectButton.h"
#include "ui/TextBox.h"
#include "ui/UIWindow.h"

class Image;
struct RoleInfo;

class GangWindow : public UIWindow
{
public:
    enum class Mode
    {
        None = 0,
        Create,
        Apply,
        Respond,
        Info,
        Manage,
        Promote,
    };

    GangWindow();
    ~GangWindow() override;

    bool Init(SDL_Renderer* r, int screenW, int screenH);

    // 打开各窗口；role 必须是当前登录角色
    bool OpenCreate(RoleInfo* role, long long roleId);
    bool OpenApply(RoleInfo* role, long long roleId);
    bool OpenRespond(RoleInfo* role, long long roleId);
    bool OpenInfo(RoleInfo* role, long long roleId);
    bool OpenManage(RoleInfo* role, long long roleId);
    bool OpenPromote(RoleInfo* role, long long roleId, const std::string& gangName,
                     const std::string& memberNid);

    // 手动刷新（管理/现状动作后）
    void Refresh();

    // 自检用：直接把一条提示走 Notify（= 公共提示弹窗 + 聊天）
    void DebugNotify(const std::string& msg) { Notify(msg); }

    Mode CurrentMode() const { return mode_; }

    // 聊天栏/提示窗口回调（main 里接到 ChatBox）
    std::function<void(const std::string&)> OnNotify;

protected:
    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;
    void OnMove() override;

public:
    bool HandleEvent(const SDL_Event& e) override;
    void Render() override;
    void Close() override;

private:
    enum class Action
    {
        None = 0,
        Close,
        Create,
        Cancel,
        Join,
        Respond,
        Manage,
        Promote,
        Kick,
        Friend,
        Approve,
        Reject,
        Clear,
        Leave,
        Title,
    };

    struct Button
    {
        std::unique_ptr<MultiSelectButton> btn;
        Action action = Action::None;
        std::string arg;
        int rx = 0, ry = 0, rw = 0, rh = 0;
    };

    SDL_Renderer* r_ = nullptr;
    int screenW_ = 0;
    int screenH_ = 0;
    int panelW_ = 0;
    int panelH_ = 0;

    Mode mode_ = Mode::None;
    Was panelWas_;
    std::unique_ptr<MultiSelectButton> closeBtn_;
    std::vector<Button> buttons_;

    RoleInfo* role_ = nullptr;
    long long roleId_ = 0;
    std::string selfNid_;
    std::string selfName_;

    std::unique_ptr<TextBox> nameBox_;
    std::unique_ptr<TextBox> purposeBox_;
    int focusField_ = 0;      // 0=无 1=名称 2=宗旨

    std::vector<GangStore::Brief> briefs_;
    GangStore::Info info_;
    int selectedBrief_ = -1;
    int selectedMember_ = -1;
    bool memberSelected_ = false;   // lua：成员列表要左键点过才置「选择」，默认只显示第一行信息
    int selectedApp_ = -1;
    int briefScroll_ = 0;
    int memberScroll_ = 0;
    int appScroll_ = 0;

    std::string promoteGang_;
    std::string promoteNid_;

    std::string toast_;
    Uint32 toastUntil_ = 0;

    Image* avatar_ = nullptr;
    int avatarModel_ = -1;
    Was avatarFrameWas_;

    bool LoadPanel(const char* rel);
    void Center();
    void Layout();
    void BuildButtons();
    void ClearButtons();
    void AddButton(Action action, const std::string& label, int x, int y, int w, int h,
                   const std::string& arg = std::string());

    void ShowToast(const std::string& msg);
    void Notify(const std::string& msg);
    void ReloadRole();
    void UpdateAvatar(int model);

    // 列表命中（返回索引；没有命中返回 -1）
    int BriefAt(int mx, int my) const;
    int MemberAt(int mx, int my) const;
    int AppAt(int mx, int my) const;

    void OnAction(Action a, const std::string& arg);

    void RenderCreate();
    void RenderApply();
    void RenderRespond();
    void RenderInfo();
    void RenderManage();
    void RenderPromote();

    void DrawTitleBarText();
    void DrawWrapped(const std::string& text, const SDL_Rect& box, int size, SDL_Color color);
    void DrawListScrollHint(const SDL_Rect& box, int total, int visible, int scroll);
};
