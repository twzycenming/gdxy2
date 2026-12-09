#pragma once
// ============================================================================
//  StatusBar.h -- 右上状态栏（严格对齐 lua 界面\界面\状态栏.lua）
//
//  lua 结构：
//    状态栏（宽 = 引擎.宽度，高 200）
//      头像背景 gires4/经典红木/其他/血条栏/头像框.tcp  -> (宽-135, 0) 52x52
//      人物背景 gires4/经典红木/其他/血条栏/人面板.tcp  -> (宽-135+52, 0) 82x52
//      召唤控件 (-244, 0, 109, 41)  -> 兽面板.tcp 110x41 @ (宽-244, 0)
//        召唤头像 (5,5)  35x35  gires3/button/召唤兽头像/<原形|外形>.tcp（无则 pet.tca）
//        召唤绿条 (42, 4, 66,10)  兽经验.tcp
//        召唤红条 (42,15, 66,10)  兽血.tcp
//        召唤蓝条 (42,27, 66,10)  兽法.tcp
//      人物控件 (-135, 0, 131, 47)
//        人物头像 (7,6)  40x40  photo/facesmall/<头像>.tga
//        人物绿条 (53, 6, 78,10)  人经验.tcp
//        人物红条 (53,21, 78,10)  gires2/0xE8847FA1.tcp
//        人物蓝条 (53,36, 78,10)  人法.tcp
//
//  行为：
//    · 左键点人物头像 -> 窗口层:打开人物()  -> OnOpenHero
//    · 左键点召唤头像 -> 窗口层:打开召唤()  -> OnOpenSummon
//    · 鼠标悬停显示 lua 的坐标提示（名称/等级/忠诚、气血魔法经验）
//    · 界面上三条进度按 数值/最大值 百分比裁剪，口径同 lua 置位置()
//    · 进入战斗时召唤控件 x 置 0（lua 界面层.lua:12），退出恢复（:26）
// ============================================================================

#include <SDL2/SDL.h>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "Was.h"

struct RoleInfo;
class Image;

// 召唤控件要显示的数据（对应 lua 召唤:取界面数据）
struct StatusSummonView
{
    bool        valid = false;
    std::string nid;               // 「召唤」表主键（右键打开召唤物品要它）
    std::string name;
    int         originShape = 0;   // 原形（头像优先）
    int         shape = 0;         // 外形
    int         hp = 0, maxHp = 0;
    int         mp = 0, maxMp = 0;
    long long   exp = 0, maxExp = 0;
    int         loyalty = 0;
};

class StatusBar
{
public:
    StatusBar();
    ~StatusBar();

    bool Init(SDL_Renderer* renderer, int screenW, int screenH);

    void SetScreenSize(int w, int h) { screenW_ = w; screenH_ = h; }
    void SetRole(const RoleInfo* role) { role_ = role; }
    void SetRoleId(long long roleId);
    void MarkSummonDirty() { summonLast_ = 0; }
    void Update();                 // 每秒重读一次参战召唤（血量/经验变化后自动跟上）

    // 战斗实时数据：战斗单位的 hp/mp 每回合变化，不能等状态栏每秒从数据库重读。
    //   present=false 表示该位置暂无单位（召唤兽死亡/召还），进度条按 0 处理。
    void SetBattleHeroVitals(long long hp, long long maxHp, long long mp, long long maxMp);
    void SetBattleSummonVitals(bool present, long long hp, long long maxHp,
                               long long mp, long long maxMp);
    void ClearBattleVitals() { battleHeroLive_ = false; battleSumLive_ = false; }

    void Render(bool battleMode);
    // 主界面悬停提示：lua 的 提示控件 在 鼠标层 之上；由 main 在自绘指针之后调用
    void RenderTooltip(bool battleMode);
    bool HandleEvent(const SDL_Event& e, bool battleMode);
    bool HoverAny(int mx, int my, bool battleMode) const;

    std::function<void()> OnOpenHero;     // lua 窗口层:打开人物()
    std::function<void()> OnOpenSummon;   // lua 窗口层:打开召唤()
    std::function<void()> OnRestoreHp;    // lua 人物红条 右键 -> 角色_恢复气血()
    std::function<void()> OnRestoreMp;    // lua 人物蓝条 右键 -> 角色_恢复法力()
    std::function<void()> OnOpenSummonItem; // lua 召唤头像 右键 -> 窗口层:打开召唤物品(_数据)

    const StatusSummonView& GetSummon() const { return summon_; }

    // 主界面「人物头像」（lua photo/facesmall/<头像>.tga，DrawAvatars 每帧 RefreshHeroFace 跟随角色变化）。
    //   多开外壳的标签图标直接共享这一份解码结果：不重复 CreateFromFile，
    //   HeroFaceId 一变就说明头像换了，外壳那边跟着换图。没有角色（登录/创建角色页）返回 nullptr。
    Image* HeroFace() const { return heroFace_; }
    int    HeroFaceId() const { return heroFaceId_; }

private:
    void LoadRes(const char* rel, Was& out, const char* tag);
    void RefreshHeroFace();
    void RefreshSummonFace();
    void RefreshSummon();
    void RefreshBuffs();

    void DrawProgress(Was& bar, int x, int y, int w, int h, double ratio);
    void DrawPanels(bool battleMode);
    void DrawAvatars(bool battleMode);
    void DrawBuffs();

    void HeroAvatarRect(int& x, int& y) const;
    void SummonAvatarRect(bool battleMode, int& x, int& y) const;
    void SummonOrigin(bool battleMode, int& x, int& y) const;
    void BuffCellRect(int index, int& x, int& y) const;
    int  BuffAt(int mx, int my) const;
    SDL_Texture* BuffIcon(int itemId);

    double HeroRatioHp() const;
    double HeroRatioMp() const;
    double HeroRatioExp() const;
    long long HeroHpNow() const;
    long long HeroMaxHpNow() const;
    long long HeroMpNow() const;
    long long HeroMaxMpNow() const;
    long long SumHpNow() const;
    long long SumMaxHpNow() const;
    long long SumMpNow() const;
    long long SumMaxMpNow() const;
    long long SumExpNow() const;
    long long SumMaxExpNow() const;

private:
    SDL_Renderer* r_ = nullptr;
    int screenW_ = 800;
    int screenH_ = 600;

    const RoleInfo* role_ = nullptr;
    long long       roleId_ = 0;

    // lua 分件素材
    Was avatarFrame_;     // 头像框.tcp 52x52
    Was personPanel_;     // 人面板.tcp 82x52
    Was summonPanel_;     // 兽面板.tcp 110x41
    Was heroExp_;         // 人经验.tcp 80x12
    Was heroHp_;          // gires2/0xE8847FA1.tcp 80x12
    Was heroMp_;          // 人法.tcp 80x12
    Was sumExp_;          // 兽经验.tcp 66x10
    Was sumHp_;           // 兽血.tcp 66x10
    Was sumMp_;           // 兽法.tcp 66x10
    Was petSame_;         // gires/main/pet.tca 31x31（无召唤时占位）
    Was tipFrame_;        // gires4/经典红木/元件按钮/透明框_2.tcp（坐标提示底框）
    Was buffBg_;          // gires3/button/buff-di.tcp（BUFF 22x22 格子底图）

    struct BuffView
    {
        std::string name;
        std::string detail;      // lua 角色_获取任务详情：剩余分钟 / HP / MP
        int         iconId = 0;
        long long   remain = 0;  // 秒；用于到期隐藏，不另造一套倒计时
    };
    std::vector<BuffView> buffs_;
    std::map<int, Image*> buffIcons_;
    std::set<int>         buffIconMissing_;

    // 头像
    Image* heroFace_ = nullptr;
    int    heroFaceId_ = -1;
    Was    summonFace_;
    int    summonFaceId_ = -1;

    StatusSummonView summon_;
    unsigned int summonLast_ = 0;
    bool summonLogged_ = false;
    bool summonOkLogged_ = false;

    // 战斗实时覆盖（不对应数据库；退出战斗 ClearBattleVitals 后回到存档值）
    bool      battleHeroLive_ = false;
    long long battleHeroHp_ = 0, battleHeroMaxHp_ = 0;
    long long battleHeroMp_ = 0, battleHeroMaxMp_ = 0;
    bool      battleSumLive_ = false;
    bool      battleSumPresent_ = false;
    long long battleSumHp_ = 0, battleSumMaxHp_ = 0;
    long long battleSumMp_ = 0, battleSumMaxMp_ = 0;

    bool  resOk_ = false;
    bool  pressedHero_ = false;
    bool  pressedSummon_ = false;
    bool  hoverHero_ = false;
    bool  hoverSummon_ = false;
};
