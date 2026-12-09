#pragma once
// ============================================================================
//  DamageNumber.h -- 战斗掉血数字：用 Lua 客户端同一套素材（位图精灵）
//
//  素材（D:\GGELUA2\projects\dahua\xy2\data，也是 WDF 里的同一份）
//    第 1~4 位： gires2/ffs/tcp/x%d.tcp
//    第 5 位起： gires2/ffs/tcp/d%d.tcp
//    符号：     gires2/ffs/tcp/-.tcp  /  +.tcp
//    后缀：     gires2/ffs/tcp/致命.tcp / 狂暴.tcp
//    调色板：   gires2/ffs/tcp/00.pp（Lua 用 替身:调色(pp, 0x01010101)）
//
//  C++ 侧不解析 .pp 调色，直接把白字精灵按调色键对应的颜色做 color-mod
//  （SDL_SetTextureColorMod），视觉与 Lua 同一套图、同一套颜色语义：
//    0x01010101 红 -> 掉血；0x02020202 绿 -> 回血；0x03030303 蓝 -> 魔法
// ============================================================================

#include <SDL2/SDL.h>
#include <memory>
#include <string>
#include <vector>

class Was;

class DamageNumber
{
public:
    // 红（掉血）/ 绿（回血）/ 蓝（魔法）
    enum Color { Red = 0, Green, Blue };

    void SetRenderer(SDL_Renderer* r) { renderer_ = r; }
    void SetScale(float s) { scale_ = (s > 0.2f) ? s : 0.2f; }

    // cx = 数字中心 x，topY = 数字顶部 y。返回 false 表示素材没加载成功。
    bool Draw(SDL_Renderer* r, int cx, int topY, int value, int tag, Uint8 alpha);

    bool Ready() { return Ensure(); }

private:
    bool Ensure();

    bool  tried_   = false;
    bool  loaded_  = false;
    SDL_Renderer* renderer_ = nullptr;
    float scale_   = 1.0f;

    std::vector<std::unique_ptr<Was>> pool_;

    Was* digitX_[10] = { nullptr };      // 前 4 位
    Was* digitD_[10] = { nullptr };      // 第 5 位起
    Was* signMinus_  = nullptr;
    Was* signPlus_   = nullptr;
    Was* tagZhiMing_ = nullptr;          // 致命
    Was* tagKuangBao_= nullptr;          // 狂暴

    Was* Load(const char* resPath);
    void DrawOne(SDL_Renderer* r, Was* w, int x, int topY, int maxH, Uint8 alpha,
                 int cr, int cg, int cb, int* outW);
};
