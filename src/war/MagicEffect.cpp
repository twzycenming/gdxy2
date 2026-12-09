#include "MagicEffect.h"

#include <cstdio>
#include <string>

#include "WdfManager.hpp"
#include "utils.hpp"
#include "res/AnimRate.h"
#include "res/ResLoad.h"

static bool LoadBuf(const char* rel, std::vector<uint8_t>& buf, const char** srcOut = 0)
{
    // 【素材口径】解包 data 目录优先（lua 战斗\动作\法术.lua 只读解包），WDF 兜底。
    return ResLoadLooseFirst(rel, buf, srcOut);
}

MagicEffect::Entry* MagicEffect::Load(int id, bool wantFull)
{
    std::unique_ptr<Entry> e(new Entry());
    e->id   = id;
    e->full = wantFull;

    char rel[64];
    std::vector<uint8_t> buf;
    bool ok = false;
    const char* src = "?";

    // Lua 法术.lua:24-27 只有「特效 == 1705」那条才取 magic/fullscreen/<id>.tca，
    // 其余技能一律取 magic/<%04d>.tca（五法在「全屏法术开关 = 关」时才走 特效+10001）。
    // 原来这里对任何 wantFull 都先试 fullscreen/，会命中 WDF 里 fullscreen 的旧图，
    // 和 lua 观感不一致 —— 改成只有 1705 走 fullscreen 目录。
    if (wantFull && id == 1705) {
        snprintf(rel, sizeof(rel), "magic/fullscreen/%04d.tca", id);
        ok = LoadBuf(rel, buf, &src);
    }
    if (!ok) {
        snprintf(rel, sizeof(rel), "magic/%04d.tca", id);
        src = "?";
        ok = LoadBuf(rel, buf, &src);
    }

    if (ok && !buf.empty()) {
        // 【素材来源核对】lua 法术.lua 读的是解包 data 目录，这里走 WDF 的话可能是另一份素材
        Log("[MAGICFX] id=%d 素材来源=%s 字节=%d\n", id, src, (int)buf.size());
        std::unique_ptr<Was> was(new Was());
        if (was->LoadFromMemory(renderer_, buf.data(), buf.size())) {
            e->was.reset(was.release());
            e->state = 1;
            if (getenv("GDXY2_RESMEM")) {
                static long long fxTotal = 0;
                fxTotal += e->was->TextureBytes();
                Log("[FXMEM] 技能特效 %s%d 帧=%d 纹理=%.2fMB 特效池累计=%.1fMB\n",
                    wantFull ? "全屏" : "", id, e->was->GetTotalFrames(),
                    (double)e->was->TextureBytes() / 1048576.0,
                    (double)fxTotal / 1048576.0);
            }
        } else {
            e->state = 2;
        }
    } else {
        e->state = 2;
    }

    Entry* raw = e.get();
    pool_.push_back(std::move(e));
    return raw;
}

MagicEffect::Entry* MagicEffect::Acquire(int id, bool wantFull)
{
    for (auto& e : pool_) {
        if (e->id != id || e->full != wantFull) continue;
        if (e->state == 1 && !e->inUse) return e.get();
    }
    // 同 id 全部在播（双法术 / 群法叠加）→ 再载一份，保证两份动画互不抢帧
    Entry* e = Load(id, wantFull);
    if (e && e->state != 1) return nullptr;
    return e;
}

bool MagicEffect::Start(int id, const std::vector<SDL_Point>& spots)
{
    if (id <= 0 || !renderer_) return false;

    // 过滤已消失的目标（home 被设成 -9999）
    std::vector<SDL_Point> pts;
    for (size_t i = 0; i < spots.size(); ++i) {
        if (spots[i].x > -1000 && spots[i].y > -1000) pts.push_back(spots[i]);
    }
    if (pts.empty()) return false;

    Entry* e = Acquire(id, false);
    if (!e || !e->was) return false;

    e->inUse = true;
    Was* w = e->was.get();
    w->SetAnchor(Was::Anchor::FrameKey);               // Lua 显示(x,y) = 逐帧 key
    { char tag[64]; snprintf(tag, sizeof(tag), "magic/%04d.tca", id); w->SetTag(tag); }
    w->SetFrameTime(AnimRate::kFaShu);                 // lua 法术.lua:54 置帧率(1/20) = 50ms
    w->SetLoop(false);
    w->SetDirection(0);                                // 特效是单方向组
    w->SetFrame(0);
    w->Play();

    Instance inst;
    inst.e   = e;
    inst.spots.swap(pts);
    inst.centered = false;
    // 【缩放口径】lua 法术.lua:99-107 非全屏就是 `self.动画:显示(v.x, v.y)`，
    // 屏幕坐标直出、【任何分辨率都不缩放】。而战斗里角色/宠物/NPC 也全是 1:1 画
    // （ActionPlayer.cpp:266/397/541 都是 Render(r,x,y)）。原来这里吃
    // battleLayout.scale（800x600→0.586，640x480→0.469），等于「角色 1:1、特效缩 6 成」：
    // 九龙冰封这种硬边冰晶被缩小后逐帧重采样，叠上素材自己的逐帧 key 漂移，
    // 肉眼就是"冰晶在抖"；1~4 法是柔光团，缩了看不出来。
    // 现在按 lua 走 1:1；要回到旧行为给个环境变量即可对照。
    static const bool useBattleScale = [] {
        const char* p = getenv("GDXY2_FX_BATTLESCALE");
        return p && (p[0] == '1');
    }();
    inst.sc  = useBattleScale ? scale_ : 1.0f;
    active_.push_back(std::move(inst));
    return true;
}

bool MagicEffect::Start(int id, int x, int y)
{
    std::vector<SDL_Point> pts(1);
    pts[0].x = x;
    pts[0].y = y;
    return Start(id, pts);
}

bool MagicEffect::StartCentered(int id, int cx, int cy)
{
    if (id <= 0 || !renderer_) return false;

    Entry* e = Acquire(id, true);
    if (!e || !e->was) return false;

    e->inUse = true;
    Was* w = e->was.get();
    { char tag[64];
      if (id == 1705) snprintf(tag, sizeof(tag), "magic/fullscreen/%04d.tca", id);
      else            snprintf(tag, sizeof(tag), "magic/%04d.tca", id);
      w->SetTag(tag); }
    w->SetFrameTime(AnimRate::kFaShu);                 // lua 捕捉.lua:19 置帧率(1/20)
    w->SetLoop(false);
    w->SetDirection(0);
    w->SetFrame(0);
    // Lua 捕捉.lua:20-21：置中心(-x-50, -y) → 显示(0,0) 后就是「帧内 key 钉在 (x+50,y)」，
    // 和普通特效一样按逐帧 key 定位（不做任何画布级偏移）。
    w->SetAnchor(Was::Anchor::FrameKey);
    w->SetAnchorOffset(0, 0);
    w->Play();

    Instance inst;
    inst.e = e;
    inst.centered = true;
    inst.sc = 1.0f;                                    // 全屏：与战斗背景同尺度，不随站位缩放
    SDL_Point p; p.x = cx; p.y = cy;
    inst.spots.push_back(p);
    active_.push_back(std::move(inst));
    return true;
}

// Lua 法术.lua:60-66（全屏技能）：
//     local tcp = self.动画.资源                 -- tcp 表头 width/height/x/y
//     self.动画:置中心(-tcp.x + w - x, -tcp.y + h - y)
//     显示(0, 0)
// GGE 动画.lua:105-135 里 显示 → 置坐标(x - 中心) → 帧精灵显示(x - 帧key)，
// 两步合起来 = top-left = (x,y) - 表头(w//2,h//2) + (表头key - 帧key)。
// 换成 Was 的写法：Anchor=FrameKey（ax=帧key），再补一个固定偏移
//     offX = 表头Key_X - 表头Width/2,  offY = 表头Key_Y - 表头Height/2
// 这样逐帧尺寸/逐帧 key 再变，画布也钉在原地 —— 5 法全屏不再逐帧跳。
bool MagicEffect::StartCanvasCentered(int id, int cx, int cy, float scale)
{
    if (id <= 0 || !renderer_) return false;

    Entry* e = Acquire(id, true);
    if (!e || !e->was) return false;

    e->inUse = true;
    Was* w = e->was.get();
    { char tag[64];
      if (id == 1705) snprintf(tag, sizeof(tag), "magic/fullscreen/%04d.tca", id);
      else            snprintf(tag, sizeof(tag), "magic/%04d.tca", id);
      w->SetTag(tag); }
    w->SetFrameTime(AnimRate::kFaShu);                 // lua 法术.lua:54 置帧率(1/20)
    w->SetLoop(false);
    w->SetDirection(0);
    w->SetFrame(0);
    w->SetAnchor(Was::Anchor::FrameKey);
    w->SetAnchorOffset(w->GetHeaderKeyX() - w->GetAnimWidth() / 2,
                       w->GetHeaderKeyY() - w->GetAnimHeight() / 2);
    w->Play();

    Instance inst;
    inst.e = e;
    inst.centered = true;
    inst.sc = (scale > 0.1f) ? scale : 1.0f;             // 640x480 素材 → 当前窗口等比（见头注释）
    SDL_Point p; p.x = cx; p.y = cy;
    inst.spots.push_back(p);
    active_.push_back(std::move(inst));
    return true;
}

void MagicEffect::Clear()
{
    for (size_t i = 0; i < active_.size(); ++i)
        if (active_[i].e) active_[i].e->inUse = false;
    active_.clear();
}

// 离开战斗：把已经建好的特效纹理全部还给系统（下一场用到哪个再懒加载哪个）。
//   lua 客户端是整场战斗结束就丢战场层动画；这边原来 pool_ 一直挂到退出游戏，
//   605/601 这种大特效一只就是 6~11MB，十回合下来很容易堆到几十 MB。
void MagicEffect::ReleaseCache()
{
    Clear();
    for (size_t i = 0; i < pool_.size(); ) {
        Entry* e = pool_[i].get();
        if (!e) { pool_.erase(pool_.begin() + i); continue; }
        if (e->inUse || e->state != 1) { ++i; continue; }   // 正在播/确认无资源的条目留着
        pool_.erase(pool_.begin() + i);                    // 连同 Was 一起析构（纹理释放）
    }
    for (size_t i = 0; i < pool_.size(); ) {
        Entry* e = pool_[i].get();
        if (e && e->state == 2 && !e->inUse) pool_.erase(pool_.begin() + i);
        else ++i;
    }
}

void MagicEffect::Update()
{
    for (size_t i = 0; i < active_.size(); ) {
        Was* w = active_[i].e ? active_[i].e->was.get() : nullptr;
        if (!w) { ++i; continue; }

        w->Update();
        if (w->IsFinished() || !w->IsPlaying()) {
            active_[i].e->inUse = false;
            active_.erase(active_.begin() + i);
        } else {
            ++i;
        }
    }
}

void MagicEffect::Draw(SDL_Renderer* r)
{
    if (!r) return;
    for (size_t i = 0; i < active_.size(); ++i) {
        Instance& in = active_[i];
        Was* w = in.e ? in.e->was.get() : nullptr;
        if (!w) continue;
        for (size_t k = 0; k < in.spots.size(); ++k) {
            int x = in.spots[k].x, y = in.spots[k].y;
            if (in.sc > 1.0001f || in.sc < 0.9999f)
                w->RenderEx(r, x, y, in.sc, 255);
            else
                w->Render(r, x, y);                    // 全屏走这里：1:1
        }
    }
}

int MagicEffect::FrameIndex() const
{
    if (active_.empty() || !active_.front().e || !active_.front().e->was) return -1;
    return active_.front().e->was->GetCurrentFrame();
}

int MagicEffect::FrameTotal() const
{
    if (active_.empty() || !active_.front().e || !active_.front().e->was) return 0;
    return active_.front().e->was->GetTotalFrames();
}
