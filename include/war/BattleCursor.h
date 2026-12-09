#pragma once

#include <memory>
#include <vector>

struct SDL_Renderer;
class Was;

// ---------------------------------------------------------------------------
//  战斗鼠标指针 —— 对照 Lua 界面/鼠标层.lua
//    · 形状 1..22 = gires/cursor/a..v.tca，逐帧循环播放（鼠标层:初始化 :11-16）
//        for i = 97,118 do self.cursor[i-96] = getani('gires/cursor/%c.tca') :播放(true)
//    · 战斗里用到的 5 种"选目标"形状（鼠标层:170-225），每对都是 可/禁 两帧图：
//        法术  10/11 (j/k)   攻击 14/15 (n/o)   保护 16/17 (p/q)
//        道具  18/19 (r/s)   捕捉 20/21 (t/u)
//    · 保护/道具/捕捉/法术/攻击 形状都会把 SDL 系统光标换成自绘动画，
//      对应 Lua 里 `_def(..., hide)` 的"藏界面 + 只画鼠标层"。
// ---------------------------------------------------------------------------
class BattleCursor
{
public:
    // 形状编号 = Lua 鼠标层.cursor 的下标（1..22 ↔ a..v）
    enum Shape
    {
        S_Normal     = 1,     // a 正常箭头
        S_Input      = 2,     // b 输入
        S_Finger     = 3,     // c 手指
        S_Forbid     = 4,     // d 禁止
        S_TeamYes    = 5,     // e 组队·可（鼠标层:组队形状(true)，不在目标上仍用 4 d）
        S_TradeNo    = 8,     // h 交易·禁止（鼠标层:交易形状(v=nil)）
        S_TradeYes   = 9,     // i 交易·可
        S_GiveNo     = 12,    // l 给予·禁止（鼠标层:给予形状(v=nil)）
        S_GiveYes    = 13,    // m 给予·可
        S_SkillNo    = 10,    // j 法术·禁止
        S_SkillYes   = 11,    // k 法术·可
        S_AttackNo   = 14,    // n 攻击·禁止
        S_AttackYes  = 15,    // o 攻击·可
        S_ProtectNo  = 16,    // p 保护·禁止
        S_ProtectYes = 17,    // q 保护·可
        S_ItemNo     = 18,    // r 道具·禁止
        S_ItemYes    = 19,    // s 道具·可
        S_CatchNo    = 20,    // t 捕捉·禁止
        S_CatchYes   = 21,    // u 捕捉·可
        S_Count      = 22
    };

    // 当前"武装的指令"决定用哪一对方便形状（Lua 鼠标层:攻击形状/保护形状/…）
    enum Mode { M_Normal = 0, M_Attack, M_Protect, M_Item, M_Catch, M_Skill };

    void  Init(SDL_Renderer* r);                       // 懒加载 22 张 tca
    void  Reset();                                     // 正常形状 + 恢复系统光标
    void  SetMode(Mode m);                             // 进出"选目标"态
    void  SetHover(bool on, bool allow);               // 悬停在单位上：能不能点
    Mode  GetMode() const { return mode_; }
    bool  Active() const;                              // 是否正在画自定义指针
    void  Update();                                    // 推进当前形状的动画帧
    void  Draw(SDL_Renderer* r);                       // 跟随鼠标画（放在绘制最后）

    // ---- 进入游戏后的"常驻鼠标指针"（Lua 鼠标层 ：Windows 下自绘指针替换系统指针）----
    //   非战斗选目标态时画 base_ 这一张；战斗 M_XXX 态优先，base_ 暂不生效
    void  Enable(bool v);                 // 进游戏开 / 退回登录关（会同步隐藏或恢复系统光标）
    bool  Enabled() const { return enabled_; }
    void  NormalShape() { BaseShape(S_Normal); }     // 1 a 正常箭头（鼠标层:正常形状）
    void  FingerShape() { BaseShape(S_Finger); }     // 3 c 手指（鼠标层:手指形状，按钮/超链接悬停）
    void  InputShape()  { BaseShape(S_Input);  }     // 2 b 输入（鼠标层:输入形状）
    void  ForbidShape() { BaseShape(S_Forbid); }     // 4 d 禁止（鼠标层:禁止形状）
    int   BaseShapeIndex() const { return base_; }

    // ---- UI 覆盖：指针压在按钮/输入框/道具格上时，形状优先于战斗"选目标"形状 ----
    //   lua 里按钮 获得回调 → 鼠标层:手指形状() 是直接改 base，一样会压过战斗形状；
    //   这里用独立的 uiShape_ 覆盖，避免把 BattleMenu 的 mode_ 临时改掉。
    void  SetUiShape(int idx) { uiShape_ = idx; }    // 传 Shape 枚举值，0 = 取消覆盖
    void  ClearUiShape() { uiShape_ = 0; }
    int   UiShapeIndex() const { return uiShape_; }

private:
    Was* Shape(int idx) const;
    int  ShapeIndexFor(bool allow) const;
    int  CurIndex() const;               // 当前该画哪一张（战斗态优先，否则 base_）
    void BaseShape(int idx);             // 切 base_ + 同步系统光标
    void ApplySysCursor();

    SDL_Renderer* r_ = nullptr;
    bool   inited_  = false;
    Was*   shape_[S_Count + 1] = {};
    std::vector<std::unique_ptr<Was>> pool_;
    Mode   mode_    = M_Normal;
    bool   hover_   = false;
    bool   allow_   = false;
    bool   hidden_  = false;     // 系统光标是否被我们藏起来了
    bool   enabled_ = false;     // 进游戏后常驻自绘指针（Lua 鼠标层 在 Windows 下一直自绘）
    int    base_    = S_Normal;  // 非战斗态画哪一张
    int    uiShape_ = 0;         // UI 覆盖形状（0=无覆盖）：按钮/输入框/道具格悬停时用
};
