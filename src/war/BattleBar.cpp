#include "BattleBar.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "Was.h"
#include "WdfManager.hpp"
#include "utils.hpp"
#include "res/ResLoad.h"


static bool ReadBytes(const std::string& path, std::vector<uint8_t>& out)
{
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0) { fclose(f); return false; }
    out.resize((size_t)n);
    size_t got = fread(out.data(), 1, (size_t)n, f);
    fclose(f);
    return got == (size_t)n;
}

static std::string ToBackslash(std::string s)
{
    for (auto& c : s) if (c == '/') c = '\\';
    return s;
}

Was* BattleBar::Load(const char* resPath)
{
    if (!renderer_) return nullptr;

    std::vector<uint8_t> buf;
    bool ok = ResLoadLooseFirst(resPath, buf, nullptr) && !buf.empty();

    if (!ok) {
        Log("[BAR] MISS %s\n", resPath);
        return nullptr;
    }

    Was* w = new Was();
    if (!w->LoadFromMemory(renderer_, buf.data(), buf.size())) {
        Log("[BAR] decode fail %s (%u bytes)\n", resPath, (unsigned)buf.size());
        delete w;
        return nullptr;
    }
    pool_.push_back(w);
    return w;
}

bool BattleBar::Ensure()
{
    if (tried_) return loaded_;
    tried_ = true;
    if (!renderer_) return false;

    back_ = Load("addon/hp_empty.tcp");
    hp_   = Load("addon/hp_full.tcp");
    mp_   = Load("addon/mp_full.tcp");

    loaded_ = (back_ && hp_ && mp_);
    Log("[BAR] load hp_empty=%d hp_full=%d mp_full=%d -> %s  size=%dx%d\n",
        back_ ? 1 : 0, hp_ ? 1 : 0, mp_ ? 1 : 0, loaded_ ? "OK" : "FAIL",
        hp_ ? hp_->GetWidth() : 0, hp_ ? hp_->GetHeight() : 0);
    return loaded_;
}

// 1:1 绘制一条 60x6 的条：底图整条 + 前景按比例横向截取（源矩形裁剪，不缩放）
static void DrawOne(SDL_Renderer* r, Was* back, Was* full, float x, float y, double ratio)
{
    if (!back || !full) return;

    int bw = full->GetWidth();
    int bh = full->GetHeight();
    if (bw <= 0 || bh <= 0) return;

    if (ratio < 0.0) ratio = 0.0;
    if (ratio > 1.0) ratio = 1.0;

    const WasFrame* fb = back->GetFrame(back->GetCurrentFrame());
    const WasFrame* ff = full->GetFrame(full->GetCurrentFrame());

    SDL_Rect dst = { (int)lround(x), (int)lround(y), bw, bh };
    if (fb && fb->tex) SDL_RenderCopy(r, fb->tex, NULL, &dst);

    int w = (int)lround(bw * ratio);
    if (w > 0 && ff && ff->tex) {
        SDL_Rect src = { 0, 0, w, bh };
        SDL_Rect fdst = { dst.x, dst.y, w, bh };
        SDL_RenderCopy(r, ff->tex, &src, &fdst);
    }
}

void BattleBar::Draw(SDL_Renderer* r, int cx, int spriteTop, int contentTop,
                     double hp, double maxHp, double mp, double maxMp)
{
    if (!Ensure()) return;

    int bw = hp_ ? hp_->GetWidth() : 60;
    int bh = hp_ ? hp_->GetHeight() : 6;

    // 血条在上、蓝条紧贴其下（Lua：血 y 偏移比蓝大 6，即血在蓝之上）
    // 整块底边贴在"精灵可见区顶部"上方 4px —— 帧内 contentTop 常为 0（角色轮廓顶到帧顶），
    // 此时退化为"帧顶上方 4px"，保证任何帧都不会压到头部
    int headTop = spriteTop + (contentTop > 0 ? contentTop : 0);
    int blockBottom = headTop - 4;

    int mpY = blockBottom - bh;
    int hpY = mpY - bh;

    float x = (float)(cx - bw / 2);

    double rh = (maxHp > 0) ? hp / maxHp : 0;
    double rm = (maxMp > 0) ? mp / maxMp : 0;

    DrawOne(r, back_, hp_, x, (float)hpY, rh);
    DrawOne(r, back_, mp_, x, (float)mpY, rm);
}
