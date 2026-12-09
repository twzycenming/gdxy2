#pragma once
// ============================================================================
//  BattleBar.h -- 战斗头顶气血条 / 魔法条（Lua 同一套素材，1:1 像素绘制）
//
//  权威：`lua-Client\战斗\基类\状态.lua`
//    :94  self.背景 = __res:getspr('addon/hp_empty.tcp')
//    :95  self.spr  = __res:getspr('addon/%s.tcp', name)          -- hp_full / mp_full
//    :103 self.spr:置区域(0, 0, 60, 6)                             -- 满血整条
//    :105 self.spr:置区域(0, 0, a / b * 60, 6)                     -- 按比例截取
//    :110 function _状态条:显示(xy)  self.背景:显示(xy); self.spr:显示(xy)
//    :129 self._血条 = _状态条('hp_full'):置中心(30, self:取高度() + 16)
//    :132 self._蓝条 = _状态条('mp_full'):置中心(30, self:取高度() + 10)
//
//  实测素材：hp_empty.tcp / hp_full.tcp / mp_full.tcp 均为 60x6、key=(0,0)
//  WDF 里资源名不带目录前缀，所以先试 "addon/hp_full.tcp"，再试 "hp_full.tcp"，
//  最后回退解包目录 <data>/addon/hp_full.tcp（与 DamageNumber 同一套回退链）。
// ============================================================================

#include <SDL2/SDL.h>
#include <vector>
#include <string>

class Was;

class BattleBar
{
public:
    void SetRenderer(SDL_Renderer* r) { renderer_ = r; }
    void Draw(SDL_Renderer* r, int cx, int spriteTop, int contentTop,
              double hp, double maxHp, double mp, double maxMp);

private:
    bool  Ensure();
    Was*  Load(const char* resPath);

    SDL_Renderer* renderer_ = nullptr;
    bool  tried_  = false;
    bool  loaded_ = false;
    Was*  back_ = nullptr;   // addon/hp_empty.tcp
    Was*  hp_   = nullptr;   // addon/hp_full.tcp
    Was*  mp_   = nullptr;   // addon/mp_full.tcp
    std::vector<Was*> pool_;
};
