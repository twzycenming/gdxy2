#include "BattleCursor.h"
#include "InputScale.h"

#include <SDL2/SDL.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "Was.h"
#include "WdfManager.hpp"
#include "utils.hpp"
#include "res/ResLoad.h"

// ---------------------------------------------------------------------------
//  素材加载：和 BattleMenu::GetSprite 一个口径
//   ① WDF 按原样（带目录）找，② 去掉目录只留文件名找，③ 解包目录 <data>/<rel>
// ---------------------------------------------------------------------------
static std::vector<uint8_t> ReadBytes(const std::string& path)
{
    std::vector<uint8_t> out;
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return out;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n > 0) {
        out.resize((size_t)n);
        if (fread(out.data(), 1, (size_t)n, f) != (size_t)n) out.clear();
    }
    fclose(f);
    return out;
}

static Was* LoadTca(SDL_Renderer* r, const char* rel, std::vector<std::unique_ptr<Was>>& pool)
{
    if (!r || !rel) return nullptr;

    std::vector<uint8_t> buf;
    if (!ResLoadLooseFirst(rel, buf, nullptr) || buf.empty()) return nullptr;

    std::unique_ptr<Was> w(new Was());
    if (!w->LoadFromMemory(r, buf.data(), buf.size())) return nullptr;

    Was* raw = w.get();
    pool.push_back(std::move(w));
    return raw;
}

void BattleCursor::Init(SDL_Renderer* r)
{
    if (inited_) return;
    inited_ = true;
    r_ = r;
    if (!r) return;

    // 鼠标层:初始化 :11-16 —— 'a'..'v' 共 22 张，全部 循环播放
    int loaded = 0;
    for (int i = 1; i <= S_Count; ++i) {
        char rel[64];
        snprintf(rel, sizeof(rel), "gires/cursor/%c.tca", (char)('a' + i - 1));
        Was* w = LoadTca(r, rel, pool_);
        if (!w) continue;
        w->SetLoop(true);
        w->Play();
        shape_[i] = w;
        ++loaded;
    }
    Log("[CURSOR] 鼠标素材 %d/%d 张\n", loaded, (int)S_Count);
    ApplySysCursor();          // 素材就绪后立刻和"是否常驻自绘"对齐
}

int BattleCursor::ShapeIndexFor(bool allow) const
{
    switch (mode_) {
    case M_Attack:  return allow ? S_AttackYes : S_AttackNo;
    case M_Protect: return allow ? S_ProtectYes : S_ProtectNo;
    case M_Item:    return allow ? S_ItemYes : S_ItemNo;
    case M_Catch:   return allow ? S_CatchYes : S_CatchNo;
    case M_Skill:   return allow ? S_SkillYes : S_SkillNo;
    default:        return S_Normal;
    }
}

Was* BattleCursor::Shape(int idx) const
{
    if (idx < 1 || idx > S_Count) return nullptr;
    return shape_[idx];
}

bool BattleCursor::Active() const
{
    // 进了游戏就常驻自绘指针（Lua 鼠标层:显示 ：Windows 分支永远画自己的 cur）
    if (!enabled_) return false;
    if (Shape(CurIndex()) == nullptr) return false;   // 素材缺失 → 保留系统光标，别让鼠标消失
    return true;
}

int BattleCursor::CurIndex() const
{
    // UI 覆盖优先：压在按钮/输入框/道具格上时，lua 的 获得回调 会直接换形状，
    //   战斗"选目标"形状只在战场空处生效，不能盖住 UI 的手指/输入形状。
    if (uiShape_ != 0 && Shape(uiShape_) != nullptr) return uiShape_;
    // Lua 战斗\对象.lua:86：攻击形状只在指着人时出现，指针移开就 正常形状()（回普通箭头）。
    //   以前这里返回"不画"，系统光标又被藏起来 → 战斗里移开目标/悬停按钮时指针直接消失。
    if (mode_ == M_Attack && !hover_) return S_Normal;
    if (mode_ != M_Normal) return ShapeIndexFor(allow_);
    return base_;
}

void BattleCursor::Enable(bool v)
{
    if (enabled_ == v) return;
    enabled_ = v;
    if (!v) { base_ = S_Normal; mode_ = M_Normal; }
    ApplySysCursor();
    Log("[CURSOR] 自绘指针 %s\n", v ? "开启" : "关闭");
}

void BattleCursor::BaseShape(int idx)
{
    if (base_ == idx) return;
    base_ = idx;
    ApplySysCursor();
}

void BattleCursor::ApplySysCursor()
{
    const bool want = Active();
    if (hidden_ == want) return;
    hidden_ = want;
    SDL_ShowCursor(want ? SDL_DISABLE : SDL_ENABLE);
    Log("[CURSOR] 系统光标 %s\n", want ? "隐藏（自绘指针）" : "恢复");
}

void BattleCursor::SetMode(Mode m)
{
    if (mode_ == m) return;
    mode_ = m;
    if (mode_ == M_Normal) {
        hover_  = false;
        allow_  = false;
    } else {
        // 刚进入选目标态：还没指到人 → 先按"禁止"那帧
        hover_  = false;
        allow_  = false;
    }
    ApplySysCursor();
    Log("[CURSOR] 形状模式 -> %d\n", (int)mode_);
}

void BattleCursor::SetHover(bool on, bool allow)
{
    if (hover_ == on && allow_ == allow) return;
    hover_ = on;
    allow_ = allow;
    ApplySysCursor();
}

void BattleCursor::Reset()
{
    mode_  = M_Normal;
    hover_ = false;
    allow_ = false;
    base_  = S_Normal;
    ApplySysCursor();
}

void BattleCursor::Update()
{
    if (!Active()) return;
    Was* w = Shape(CurIndex());
    if (!w) return;
    if (!w->IsPlaying()) { w->SetLoop(true); w->Play(); }
    w->Update();                 // Was 自己按 tca 里的帧间隔推进
}

void BattleCursor::Draw(SDL_Renderer* r)
{
    r = r ? r : r_;
    if (!r || !Active()) return;

    Was* w = Shape(CurIndex());
    int mx = 0, my = 0;
    inputs::Mouse(&mx, &my);
    if (!w) {
        // 素材缺失兜底：小方块，别让鼠标彻底消失
        SDL_Rect q = { mx - 4, my - 4, 8, 8 };
        SDL_SetRenderDrawColor(r, 220, 60, 60, 255);
        SDL_RenderFillRect(r, &q);
        return;
    }
    w->Render(r, mx, my);
}
