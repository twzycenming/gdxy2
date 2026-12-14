#pragma once
// ============================================================================
//  PartnerWindow.h -- lua 界面\窗口\界面\界面_伙伴.lua 的 C++ 实现
//
//  562x383 底图 ui/hb.png；左侧 15 个伙伴列表，右侧属性；
//  底部「参战」「属性」两个按钮。
//
//  lua 口径（界面_伙伴.lua）：
//    · 列表项按 nid(1..15) 记 faightingIndex[nid] 表示「该伙伴已参战」，列表名前缀 (*)
//    · 「参战按钮」= 创建我的多选按钮2('参战按钮',260,315,'参战','休息',50)
//      —— 对**当前选中**的伙伴在「参战/休息」之间切换，切换时发
//      __rpc:角色_招募机器人(种族,性别,外形,技能,辅助技能) / 角色_踢出机器人(种族,性别,外形)
//    · 服务端 机器人生成.lua: 机器人当队伍成员（位置 2..5），战斗里由 机器人指令() 自己出招
//
//  所以本窗口对外暴露 FightingPartners()：当前标记「参战」的伙伴（含 种族/性别/外形/
//  技能/辅助技能），main.cpp 进战斗时用它把机器人摆到我方 2..5 号位。
// ============================================================================

#include <SDL2/SDL.h>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "UIWindow.h"
#include "MultiSelectButton.h"
#include "res/Image.h"
#include "res/Was.h"
#include "ui/WasButton.h"

class PartnerWindow : public UIWindow
{
public:
    // 一个「已参战」的伙伴：字段对齐 lua 角色_招募机器人 的 5 个参数 + 展示/战斗数值
    struct PartnerPick
    {
        int         index = -1;     // 列表下标 0..14（= lua nid - 1）
        std::string name;
        int         race = 1;       // 1人 2魔 3仙 4鬼
        int         sex = 1;        // 1男 2女
        int         shape = 0;      // 外形（= Anim charId，取自 lua 动画字段）
        int         skill = 0;      // 日常法术 1..4（机器人生成.lua 技能表）
        int         auxSkill = 0;   // 辅助法术 1..4（0 = 没有辅助技能）
        int         hp = 0;         // 气血（lua renderData 显示值）
        int         mp = 0;         // 魔法
        int         atk = 0;        // 攻击（'-' 记 0）
        int         spd = 0;        // 速度（含 lua 机器人生成.lua 的种族/性别速度差）
    };

    PartnerWindow();
    ~PartnerWindow() override;

    bool Init(SDL_Renderer* renderer);
    void Toggle(int screenW, int screenH);
    void SetScreenSize(int w, int h);
    void CenterOn(int w, int h);

    void Update() override;
    void Render() override;
    bool HandleEvent(const SDL_Event& e) override;
    void Close() override;

    // 参战状态变化：伙伴参战/休息时回调（main.cpp 里用来提示 + 记日志）
    std::function<void(const PartnerPick& pick, bool fight)> OnFightChanged;

    // 参战前置检查：main.cpp 注入「角色现在是不是队长」。
    //   lua 的招募机器人只对队长生效（队员点参战是无效操作），这里点之前先问一次：
    //   返回 false → 只弹提示（走 OnTip），不改参战标记。
    void SetLeaderCheck(std::function<bool()> f) { leaderCheck_ = std::move(f); }
    // 被拒 / 队伍满等提示：main.cpp 接到窗口层:提示窗口（中央弹窗 + 聊天）
    std::function<void(const std::string&)> OnTip;

    // 当前「参战」的伙伴列表（顺序 = 列表顺序，最多 4 个 = 队伍 5 人含主角）
    const std::vector<PartnerPick>& FightingPartners() const { return fighting_; }
    int FightingCount() const { return (int)fighting_.size(); }
    // 清空参战标记（退出战斗/换队长时可调用）
    void ClearFighting();
    // 自检用：等价于点一次「参战」按钮（index 从 0 起，= lua nid - 1）
    //   跳过「必须先当队长」的前置检查（自检要能在任何状态下摆参战位）
    void DebugToggleFight(int index);
    // 自检用：走「参战」按钮同一条路径（含队长前置检查），用来验提示文案/拦截
    void DebugClickFight(int index) { ToggleFight(index, false); }

protected:
    bool IsInWindow(int mx, int my) const override;
    bool IsDragArea(int mx, int my) const override;
    void OnMove() override;      // 拖动窗口时把关闭/参战按钮一起带走

private:
    struct Entry
    {
        const char* name;
        const char* sect;
        const char* level;
        const char* qual;
        const char* sex;
        int hp;
        int mp;
        const char* atk;    // lua 里有 '-' 字符串
        int spd;
        const char* anim;
        int race;           // 1人 2魔 3仙 4鬼
        int sexId;          // 1男 2女
        int shape;          // 外形 charId
        int skill;          // 日常法术 1..4
        int auxSkill;       // 辅助法术 1..4（0=无）
        bool fighting;      // lua faightingIndex[nid]
    };

    void Layout();
    void LayoutWidgets();        // 只摆子控件（不改窗口位置）
    void DrawList();
    void DrawDetail();
    void RefreshFightButton();
    void ToggleFight(int index, bool skipLeaderCheck = false);
    // 中央的伙伴动画（lua 界面_伙伴.lua: 刷新属性 → 对象/基类/动作{外形, 模型='stand'}）
    void SyncPreview();       // 选中变化后重建 / 复用预览动画
    void ReleasePreview();    // 释放预览动画（关窗、选中清空、换外形前）

private:
    static const int kW = 562;
    static const int kH = 383;
    static const int kMaxFighting = 4;   // 队伍 5 人（主角 + 4 伙伴）

    int screenW_ = 0, screenH_ = 0;
    int selected_ = -1;
    int scroll_ = 0;

    std::function<bool()> leaderCheck_;   // 参战前置：角色当前是不是队长（main.cpp 注入）

    Image* bg_ = nullptr;
    WasButton closeBtn_;
    MultiSelectButton fightBtn_;
    std::vector<Entry> entries_;
    std::vector<PartnerPick> fighting_;   // 由 entries_ 的 fighting 标记重建

    // 中央预览：同一时刻只留一份（换外形先释放旧的，关窗全释放），峰值内存固定
    std::unique_ptr<Was> previewWas_;     // 外形 shape/char/<外形>/magic.tcp
    int previewShape_ = 0;
};
