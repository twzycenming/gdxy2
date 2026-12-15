#include "ActionPlayer.h"
#include "BattleSfx.h"
#include "BuffFxTable.h"
#include "SkillData.h"
#include "res/AnimRate.h"   // lua 动画帧率总表（默认 1/8=125ms，各动作覆盖值见头文件注释）

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "WdfManager.hpp"
#include "utils.hpp"

#include "Image.h"
#include "RichText.h"
#include "UiDraw.h"

// 战位归边：1..10 我方人物/召唤，11..20 敌方，21..25 我方孩子，26..30 敌方孩子。
//   lua 战斗/对象.lua:64 也是按 位置>=21 单独当"孩子"处理；原来这里只用 pos>=11
//   判敌方，结果我方孩子(21..25)拿到了敌方的朝向 → 孩子背对敌人站着。
static bool IsAllyPos(int p)
{
    return (p >= 1 && p <= 10) || (p >= 21 && p <= 25);
}
static int  SideDir(int p, int allyDir, int enemyDir)
{
    return IsAllyPos(p) ? allyDir : enemyDir;
}

// ---------------------------------------------------------------- 状态特效
// Lua 战斗/基类/状态.lua:278  添加BUFF(id) -> __res:getani('effect/%04d.tca', id)
// WDF 里特效名不带目录前缀，所以两种都试；再退到解包目录。
static bool ReadLooseTca(const char* path, std::vector<uint8_t>& buf)
{
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0) { fclose(f); return false; }
    buf.resize((size_t)n);
    size_t rd = fread(buf.data(), 1, (size_t)n, f);
    fclose(f);
    return rd == (size_t)n;
}

// ------------------------------------------------------------ 动作帧率（置帧率）
// Lua 客户端每个 动作/*.lua 都会显式 自己:置帧率(1/N)，N 就是"每秒帧数"，
// 换算成帧间隔（ms）：
//   物攻（首段）            物攻.lua:57   1/25 → 40ms
//   物攻（连击续段）        物攻.lua:59   1/30 → 33ms
//   物攻（带附法）          物攻.lua:55   1/50 → 20ms
//   附法（附法的施法者动作） 附法.lua:31   1/30 → 33ms
//   法术（施法动作）        法术.lua:52   1/20 → 50ms
//   物伤（受击）            物伤.lua:45   1/20 → 50ms
//   物伤（防御姿态）        物伤.lua:40   1/15 → 67ms
//   法伤（受击）            法伤.lua:24   1/14 → 71ms
//   物反（反击攻击）        物反.lua:36   1/14 → 71ms
//   捕捉                    捕捉.lua:19   1/20 → 50ms
//   BUFF 状态               状态.lua:297  1/帧率（BUFF库 20 或 10）
// 死亡动作 Lua 没设帧率，保持资源默认。
// 数值统一收进 res/AnimRate.h（和 lua 那张对照表放一起，避免各处散落魔法数字）
enum FrameMs
{
    kMsWuGong      = (int)AnimRate::kWuGong,
    kMsWuGongCombo = (int)AnimRate::kWuGongCombo,
    kMsWuGongFuFa  = (int)AnimRate::kWuGongFuFa,
    kMsFuFa        = (int)AnimRate::kFuFa,
    kMsFaShu       = (int)AnimRate::kFaShu,
    kMsWuShang     = (int)AnimRate::kWuShang,
    kMsWuShangDef  = (int)AnimRate::kWuShangDef,
    kMsFaShang     = (int)AnimRate::kFaShang,
    kMsWuFan       = (int)AnimRate::kWuFan,
    kMsBuZhuo      = (int)AnimRate::kBuZhuo
};

static void ApplyFrameMs(HeroAnim* sp, HeroAnim::Action a, int ms)
{
    if (!sp || ms <= 0) return;
    static const char* kActName[(int)HeroAnim::Action::Count] = {
        "stand", "run", "walk", "guard", "attack", "magic", "rush", "hit", "defend", "die"
    };
    char tag[48];
    snprintf(tag, sizeof(tag), "char%04d/%s", sp->CharId(), kActName[(int)a]);
    sp->anims[(int)a].SetTag(tag);
    sp->anims[(int)a].SetFrameTime((uint32_t)ms);
}

// 位移时长 = 距离 / 速度（Lua 控制:更新里 移动速度 * dt 逐帧推进，等价）
static float PairDur(float fx, float fy, float tx, float ty, float speed)
{
    float dx = tx - fx, dy = ty - fy;
    float dist = std::sqrt(dx * dx + dy * dy);
    float sp = (speed > 1.0f) ? speed : 1000.0f;
    float d  = (dist > 1.0f) ? (dist / sp) : 0.02f;
    return (d < 0.02f) ? 0.02f : d;
}

// Lua 界面/战场层.lua:取全屏位置(全屏)：
//     全屏 == 1 -> (235, 320) 敌方；2 -> (595, 345) 我方；其余（含五法的 0）-> (400,300) 正中。
// 这三个点是 800x600 画布上的绝对坐标，窗口不是 800 宽时按 screenW/800 等比。
static void FullscreenCenter(int fs, int screenW, int screenH, int* cx, int* cy)
{
    float s = (screenW > 0) ? (screenW / 800.0f) : 1.0f;
    int dx = 0, dy = 0;
    switch (fs)
    {
    case 1: dx = (int)lround((235 - 400) * s); dy = (int)lround((320 - 300) * s); break;  // 敌方
    case 2: dx = (int)lround((595 - 400) * s); dy = (int)lround((345 - 300) * s); break;  // 我方
    default: dx = 0; dy = 0; break;                                                       // 五法 0：窗口正中
    }
    if (cx) *cx = screenW / 2 + dx;
    if (cy) *cy = screenH / 2 + dy;
}

// 每个目标各 new 一份 Was（Lua 状态.lua:278 添加BUFF 是"每个对象自己 getani 一份"）。
// 原来按 id 只建一份再共用：多目标法术（谗言相加/失心狂乱…）时几个目标共用同一个
// 播放实例，Update 每次被调用都会推进那一份，帧序被 N 倍速打乱，看起来就像"只有一个
// 人身上在转"。这里改成缓存字节、实例各建。
Was* ActionPlayer::GetBuffAnim(int id)
{
    std::vector<uint8_t>* cached = nullptr;
    for (auto& c : buffPool_)
        if (c.id == id) { cached = &c.bytes; break; }

    if (!cached || cached->empty()) {
        char name[64];
        snprintf(name, sizeof(name), "effect/%04d.tca", id);
        std::vector<uint8_t> buf;
        const char* src = "?";
        // 【素材口径 2026-11】lua 客户端只读解包 data 目录（资源\资源.lua getani）。
        // WDF（D:/游戏/大话西游完整端/Data）里有同名的另一份特效（字节数差 3~4 倍，观感不同），
        // 之前 WDF 优先 → 和 lua 不一致。改为「解包优先」，WDF 只做兜底。
        char loose[192];
        snprintf(loose, sizeof(loose), "%s/effect/%04d.tca", ResDataRoot(), id);
        if (ReadLooseTca(loose, buf) && !buf.empty()) {
            src = "解包";
        } else {
            buf.clear();
            if (WdfManager::Instance().GetResourceByName(name, buf) && !buf.empty()) {
                src = "WDF";
            } else {
                char bare[32];
                snprintf(bare, sizeof(bare), "%04d.tca", id);
                buf.clear();
                if (WdfManager::Instance().GetResourceByName(bare, buf) && !buf.empty()) {
                    src = "WDF(裸名)";
                } else {
                    Log("[BUFFFX] 缺状态特效 effect/%04d.tca\n", id);
                    return nullptr;
                }
            }
        }
        // 【素材来源核对】lua __res:getani 读的是解包 data 目录，这里若走 WDF 可能是另一份素材
        Log("[BUFFFX] id=%d 素材来源=%s 字节=%d\n", id, src, (int)buf.size());
        BuffAnim c; c.id = id; c.bytes = std::move(buf);
        buffPool_.push_back(std::move(c));
        cached = &buffPool_.back().bytes;
    }

    std::unique_ptr<Was> w(new Was());
    if (!w->LoadFromMemory(renderer_, cached->data(), (int)cached->size())) return nullptr;
    { char tag[48]; snprintf(tag, sizeof(tag), "effect/%04d.tca", id); w->SetTag(tag); }
    w->SetFrameTime(BuffFxFrameMs(id));   // BUFF库 帧率：20 → 50ms，10 → 100ms（状态.lua:297 置帧率(1/帧率)）
    w->SetLoop(true);
    w->Play();
    if (getenv("GDXY2_RESMEM")) {
        static long long buffTotal = 0;
        buffTotal += w->TextureBytes();
        Log("[FXMEM] BUFF特效 %d 每个目标一份实例 帧=%d 纹理=%.2fMB 实例累计=%.1fMB\n",
            id, w->GetTotalFrames(), (double)w->TextureBytes() / 1048576.0,
            (double)buffTotal / 1048576.0);
    }
    return w.release();                   // 交给 BuffFx 拥有（摘状态时随条目一起释放）
}

#ifdef GDXY2_ENABLE_DEBUG_HOOKS
// 自检：全量比对「解包 effect/<id>.tca」与「WDF 同名资源」字节数，找出素材异版
static long long FxFileSize(const char* p)
{
    FILE* f = fopen(p, "rb");
    if (!f) return -1;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fclose(f);
    return (long long)n;
}

void ActionPlayer::DbgScanBuffFx()
{
    int ids[120];
    int n = BuffFxIds(ids, 76);
    // 12 条 lua 独立 BUFF.id（C++ 原来折叠成 状态 id，这里一并核对素材）
    static const int kExtra[] = { 1001, 1002, 1003, 1004, 1101, 1102, 1103, 1104, 901, 902, 903, 904 };
    for (size_t i = 0; i < sizeof(kExtra) / sizeof(kExtra[0]) && n < 120; ++i) ids[n++] = kExtra[i];

    int diff = 0, looseMiss = 0, same = 0;
    for (int i = 0; i < n; ++i) {
        int id = ids[i];
        char loose[192];
        snprintf(loose, sizeof(loose), "%s/effect/%04d.tca", ResDataRoot(), id);
        long long ls = FxFileSize(loose);

        char rel[64], bare[32];
        snprintf(rel, sizeof(rel), "effect/%04d.tca", id);
        snprintf(bare, sizeof(bare), "%04d.tca", id);
        std::vector<uint8_t> wbuf;
        long long ws = -1;
        const char* wn = "";
        if (WdfManager::Instance().GetResourceByName(rel, wbuf) && !wbuf.empty()) { ws = (long long)wbuf.size(); wn = "effect/"; }
        else { wbuf.clear(); if (WdfManager::Instance().GetResourceByName(bare, wbuf) && !wbuf.empty()) { ws = (long long)wbuf.size(); wn = "裸名"; } }

        if (ls < 0)      { ++looseMiss; Log("[BUFFSCAN] id=%d 解包缺失（WDF=%lld）\n", id, ws); }
        else if (ws < 0) { Log("[BUFFSCAN] id=%d 解包=%lld 字节，WDF 无\n", id, ls); }
        else if (ls != ws) { ++diff; Log("[BUFFSCAN] id=%d 素材不同：解包=%lld 字节 / WDF(%s)=%lld 字节\n", id, ls, wn, ws); }
        else ++same;
    }
    Log("[BUFFSCAN] 合计 %d 条：同字节 %d，字节不同 %d，解包缺失 %d\n", n, same, diff, looseMiss);
}
#endif

void ActionPlayer::AddBuffFx(int pos, int id)
{    RemoveBuffFx(pos, id);
    Was* w = GetBuffAnim(id);
    if (!w) return;
    BuffFx b; b.pos = pos; b.id = id; b.was = nullptr;
    b.under = (BuffFxLayer(id) == 1);   // 状态层次 1 = _downani（画在人物下面）
    b.was.reset(w);                 // 拥有：每个目标一份独立实例
    buffFx_.push_back(std::move(b));
    Log("[BUFFFX] pos%d 挂状态 %d（%s 层，%dms/帧）\n", pos, id,
        BuffFxLayer(id) == 1 ? "底" : "顶", BuffFxFrameMs(id));

    // Lua 加BF.lua:16-18：id==401（封印/冰封）挂上时 目标:暂停()（当前动作定格在那一帧）
    if (id == 401) {
        HeroAnim* sp = Sprite(pos);
        Was* w = sp ? sp->CurrentWas() : nullptr;
        if (w) { w->Pause(); Log("[BUFFFX] pos%d 封印冻结当前动作帧\n", pos); }
    }
}

void ActionPlayer::RemoveBuffFx(int pos, int id)
{
    for (size_t i = 0; i < buffFx_.size(); ++i) {
        if (buffFx_[i].pos == pos && buffFx_[i].id == id) {
            buffFx_.erase(buffFx_.begin() + i);      // unique_ptr 一起释放这份状态特效
            Log("[BUFFFX] pos%d 卸状态 %d\n", pos, id);
            // Lua 减BF.lua:16-18：id==401 摘掉时 目标:播放()（解冻）
            if (id == 401) {
                HeroAnim* sp = Sprite(pos);
                Was* w = sp ? sp->CurrentWas() : nullptr;
                if (w) { w->Play(); Log("[BUFFFX] pos%d 封印解除，恢复动作\n", pos); }
            }
            return;
        }
    }
}

// 按层次画某个位置的 BUFF（Lua：_downani 在该对象 显示() 内部、精灵之前；
// _topani 在全部对象画完后的 显示顶层() 里）
void ActionPlayer::DrawBuffFx(SDL_Renderer* r, int pos, bool under)
{
    for (size_t i = 0; i < buffFx_.size(); ++i) {
        const BuffFx& b = buffFx_[i];
        if (!b.was || b.pos != pos || b.under != under) continue;
        b.was->Render(r, HomeX(b.pos) + OffsetX(b.pos), HomeY(b.pos) + OffsetY(b.pos));
    }
}

void ActionPlayer::DrawEffects(SDL_Renderer* r)
{
    // 技能特效（战场层.技能）画在所有人之后
    fx_.Draw(r);
    // 顶层 BUFF（显示顶层）：按和精灵相同的深度顺序逐个画
    std::vector<int> order;
    BuildOrder(order);
    for (size_t i = 0; i < order.size(); ++i)
        DrawBuffFx(r, order[i], false);
    DrawAddons(r);
}

// ---------------------------------------------------------------- addon 动画
// Lua 战斗/基类/状态.lua:262  添加动画(v)
//     r = __res:getani('addon/%s.tca', v)  (没有就 addon/%s.tcp)
//     __res:动画音效(v)
//     self._topani[r] = r:播放():置帧率(1 / 20)
// 用在：气血.lua 特效==1 -> 'add_hp'；魔法.lua 特效==1 且数值>0 -> 'add_mp'
//      人物/召唤菜单 点"防御" -> 'defense'
//
// 【实例口径】lua 的 __res:getani() 每次都会 tcp:取动画(1) 造一个**新的动画对象**，
//   所以同一回合人物和召唤兽都点防御时，两只的 defense 是各自独立的进度（各自 1 倍速）；
//   同一只连点两次也是两条独立动画（不会互相加速）。
//   这里照此实现：一个名字下面留若干条 Was 实例，播放时优先挑"当前没在播"的那条。
Was* ActionPlayer::LoadAddonInst(const char* name)
{
    if (!name || !*name || !renderer_) return nullptr;

    std::vector<uint8_t> buf;
    char rel[128];
    bool ok = false;
    for (int pass = 0; pass < 2 && !ok; ++pass) {
        snprintf(rel, sizeof(rel), "addon/%s.%s", name, pass == 0 ? "tca" : "tcp");
        // ① 解包目录
        char loose[256];
        snprintf(loose, sizeof(loose), "%s/%s", ResDataRoot(), rel);
        buf.clear();
        if (ReadLooseTca(loose, buf) && !buf.empty()) { ok = true; break; }
        // ② WDF：带目录 → 纯文件名
        if (WdfManager::Instance().GetResourceByName(rel, buf) && !buf.empty()) { ok = true; break; }
        std::string base(rel);
        size_t p = base.find_last_of('/');
        if (p != std::string::npos) base = base.substr(p + 1);
        buf.clear();
        if (WdfManager::Instance().GetResourceByName(base.c_str(), buf) && !buf.empty()) { ok = true; break; }
    }
    if (!ok) { Log("[ADDON] 缺动画 %s\n", name); return nullptr; }

    std::unique_ptr<Was> w(new Was());
    if (!w->LoadFromMemory(renderer_, buf.data(), (int)buf.size())) {
        Log("[ADDON] 解码失败 %s\n", name);
        return nullptr;
    }
    w->SetTag(rel);                      // addon/<名字>.tca|tcp
    w->SetFrameTime(AnimRate::kAddon);   // 状态.lua:269 置帧率(1/20)
    w->SetLoop(false);
    Was* raw = w.get();

    // 找到该名字的实例池（没有就建一个空池）
    std::vector<std::unique_ptr<Was>>* pool = nullptr;
    for (size_t i = 0; i < addonPool_.size(); ++i)
        if (addonPool_[i].first == name) { pool = &addonPool_[i].second; break; }
    if (!pool) {
        addonPool_.push_back(std::make_pair(std::string(name), std::vector<std::unique_ptr<Was>>()));
        pool = &addonPool_.back().second;
    }
    pool->push_back(std::move(w));

    if (getenv("GDXY2_RESMEM"))
        Log("[FXMEM] addon %s 实例#%d 帧=%d 纹理=%.2fMB\n", name, (int)pool->size(),
            raw->GetTotalFrames(), (double)raw->TextureBytes() / 1048576.0);
    return raw;
}

// 取一条可用的动画实例：优先空闲的，不够就新造（上限 kAddonInstMax）
Was* ActionPlayer::AcquireAddon(const char* name)
{
    if (!name || !*name) return nullptr;

    static const int kAddonInstMax = 4;

    for (size_t i = 0; i < addonMissing_.size(); ++i)
        if (addonMissing_[i] == name) return nullptr;

    std::vector<std::unique_ptr<Was>>* pool = nullptr;
    for (size_t i = 0; i < addonPool_.size(); ++i)
        if (addonPool_[i].first == name) { pool = &addonPool_[i].second; break; }

    if (!pool) return LoadAddonInst(name);   // 第一次播：建池 + 造第 1 条
    if (pool->empty()) return LoadAddonInst(name);

    // ① 有没有没在播的实例（不在 addonActive_ 里）
    for (size_t k = 0; k < pool->size(); ++k) {
        Was* cand = (*pool)[k].get();
        bool busy = false;
        for (size_t a = 0; a < addonActive_.size(); ++a)
            if (addonActive_[a].was == cand) { busy = true; break; }
        if (!busy) return cand;
    }
    // ② 都在播：还有余量就再造一条（lua 每次都是新动画对象）
    if ((int)pool->size() < kAddonInstMax) return LoadAddonInst(name);
    // ③ 到上限：复用第一条（会从头重播，和 lua 新对象一样从头播）
    return (*pool)[0].get();
}

bool ActionPlayer::PlayAddon(int pos, const char* name)
{
    Was* w = AcquireAddon(name);
    if (!w) return false;
    w->SetFrame(0);
    w->Play();
    AddonFx fx;
    fx.pos  = pos;
    fx.name = name ? name : "";
    fx.was  = w;

    fx.t    = 0.0f;
    addonActive_.push_back(fx);
    Log("[ADDON] pos%d 播放 %s（%d 帧）\n", pos, fx.name.c_str(), w->GetTotalFrames());
    return true;
}

void ActionPlayer::DrawAddons(SDL_Renderer* r)
{
    for (size_t i = 0; i < addonActive_.size(); ++i) {
        AddonFx& a = addonActive_[i];
        if (!a.was) continue;
        a.was->Render(r, HomeX(a.pos) + OffsetX(a.pos), HomeY(a.pos) + OffsetY(a.pos));
    }
}

void ActionPlayer::ClearActors()
{
    for (int p = 0; p < 31; ++p) { anim_[p] = nullptr; shouts_[p].clear(); }
}

void ActionPlayer::Reset()
{
    if (sink_) { /* nothing to flush */ }
    for (int p = 0; p < 31; ++p)
    {
        ox_[p] = oy_[p] = 0.0f;
        fullX_[p] = fullY_[p] = 0.0f;
        if (anim_[p]) {
            anim_[p]->SetBattleDir8(SideDir(p, allyDir_, enemyDir_));
            anim_[p]->Play(HeroAnim::Action::Guard);
        }
        barBaseSet_[p] = false;
        barBaseTop_[p] = 0;
        dead_[p] = false;
        hideT_[p] = 0.0f;
        shouts_[p].clear();               // 战斗重开/结束：喊话气泡一起清掉
    }
    steps_.clear();
    texts_.clear();
    fx_.ReleaseCache();                  // 技能特效纹理也随战斗结束释放（下一场懒加载）
    addonActive_.clear();
    buffFx_.clear();                     // 每个 BuffFx 独占自己的 Was，直接清干净
    sink_    = nullptr;
    lastAtk_ = 0;
}

void ActionPlayer::Bind(int pos, HeroAnim* anim)
{
    if (pos < 0 || pos >= 31) return;
    anim_[pos] = anim;
    dead_[pos] = false;
    hideT_[pos] = 0.0f;              // 新绑定单位立即可见：别继承上一只“死亡 2 秒后消失”的隐藏计时
    if (anim) anim->SetBattleDir8(SideDir(pos, allyDir_, enemyDir_));
}

void ActionPlayer::SetFacing(int allyDir, int enemyDir)
{
    allyDir_  = allyDir;
    enemyDir_ = enemyDir;
    for (int p = 0; p < 31; ++p)
        if (anim_[p]) anim_[p]->SetBattleDir8(SideDir(p, allyDir_, enemyDir_));
}

// ---------------------------------------------------------------------------
// Lua 战斗数据:取攻击坐标(对象, 距离)
//   local a = self.战斗坐标:取弧度(txy)          -- 自己 -> 目标 的角
//   local r = self.战斗坐标:取距离(txy)          -- 两者距离
//   return self.战斗坐标:取距离坐标(r - (距离 or 50), a)
// 即：沿同一条射线前进，停在离目标 50 像素处（不是按比例 55%）。
// ---------------------------------------------------------------------------
void ActionPlayer::AttackOffset(int from, int to, float& fx, float& fy, float gap) const
{
    fx = fy = 0.0f;
    if (from < 0 || from >= 31 || to < 0 || to >= 31) return;

    float dx = (float)(home_[to].x - home_[from].x);
    float dy = (float)(home_[to].y - home_[from].y);
    float r  = std::sqrt(dx * dx + dy * dy);
    if (r < 0.001f || r > 4000.0f) return;   // 目标已消失(-9999)等异常位置直接不冲

    float g    = (gap > 0.0f) ? gap : attackGap_;   // 保护用 25（物攻.lua:24），默认 50
    float stop = r - g;
    if (stop < 0.0f) stop = 0.0f;
    float k = stop / r;

    fx = dx * k;
    fy = dy * k;
}

void ActionPlayer::SetHome(int pos, int x, int y)
{
    if (pos < 0 || pos >= 31) return;
    home_[pos].x = x;
    home_[pos].y = y;
}

// ---------------------------------------------------------------------------
//  一次物伤结算（Lua 物伤.lua:20-64 的"数字 → 动作 → 死亡"三步）
//   · 躲避不走这里（kHit 自己处理）
//   · dieNow：保护者那份物伤是攻击起手就播的，没有单独的 kDie 步，所以当场入 die
// ---------------------------------------------------------------------------
void ActionPlayer::ApplyHit(int pos, double value, int tag, bool defend, bool dead,
                            bool vanish, bool magic, int frameMs, bool dieNow)
{
    if (pos < 0 || pos >= 31) return;
    HeroAnim* sp = Sprite(pos);
    BattleSfx::PlayChar(sp ? sp->CharId() : 0, "hit");

    FloatText ft;
    ft.pos   = pos;
    // 物伤.lua:21 添加红数字(t.数值, t.类型) —— 数值 0 也照发（保护时原挨打方显示 0）
    double show;
    if (magic)            show = value;
    else if (tag == 4)    show =  std::fabs(value);
    else if (value == 0.0) show = 0.0;
    else                  show = -std::fabs(value);
    ft.value = show;
    ft.tag   = tag;
    ft.life  = ft.maxLife;
    ft.x = home_[pos].x + (int)ox_[pos];
    ft.y = home_[pos].y + (int)oy_[pos];
    texts_.push_back(ft);

    if (!magic && tag != 4 && value > 0.0 && sink_)
        sink_->OnDamage(pos, value, magic);

    if (dead) {
        // 物伤.lua:58 死亡先 动作_死亡，再判 t.消失
        if (sp) sp->PlayOnceHold(HeroAnim::Action::Die);
        dead_[pos] = true;
        if (sink_) sink_->OnDeath(pos, false);
        if (vanish) {
            if (dieNow) hideT_[pos] = 2.0f;
            Log("[DEAD] pos%d die，2 秒后消失（t.消失）\n", pos);
        } else {
            Log("[DEAD] pos%d 进入 die（之后禁止回位）\n", pos);
        }
        return;                        // 死亡不播 动作_受击
    }
    if (!sp) return;
    const HeroAnim::Action act = defend ? HeroAnim::Action::Defend : HeroAnim::Action::Hit;
    sp->PlayOnce(act, HeroAnim::Action::Guard);
    ApplyFrameMs(sp, act, defend ? kMsWuShangDef : frameMs);
}

HeroAnim* ActionPlayer::Sprite(int pos)
{
    if (pos < 0 || pos >= 31) return nullptr;
    return anim_[pos];
}

void ActionPlayer::DrawSprite(SDL_Renderer* r, int pos)
{
    HeroAnim* sp = Sprite(pos);
    if (!sp) return;
    sp->Render(r, home_[pos].x + (int)ox_[pos], home_[pos].y + (int)oy_[pos]);
}

// ---- 深度排序绘制（严格对齐 Lua 客户端）--------------------------------
// 界面\战场层.lua:更新 -> table.sort(self.list, 取排序点() 比较)
// 战斗\对象.lua:58      取排序点() = self.xy.y   -- 就是单位当前画面 y（含冲位位移）
// 战场层:显示          for ipairs(self.list) do v:显示() end  -- 列表顺序即绘制顺序
// 所以：按当前 y 升序画（y 小 = 远 = 先画），不额外把攻击方置顶。
// 冲位本身停在目标前方 50px（取攻击坐标 r-50），y 关系自然保证攻击方压在前排目标之上。
void ActionPlayer::BuildOrder(std::vector<int>& order) const
{
    order.clear();
    for (int p = 0; p < 31; ++p) {
        if (!anim_[p]) continue;
        if (home_[p].y <= -9000) continue;         // vanish 的单位已经挪到画面外
        order.push_back(p);
    }
    std::sort(order.begin(), order.end(), [this](int a, int b) {
        float ya = (float)home_[a].y + oy_[a];     // = Lua 的 xy.y
        float yb = (float)home_[b].y + oy_[b];
        if (ya < yb) return true;
        if (ya > yb) return false;
        return a < b;                             // 同 y 时用位置号保证稳定
    });
}

void ActionPlayer::DrawSpritesSorted(SDL_Renderer* r)
{
    std::vector<int> order;
    BuildOrder(order);
    for (int p : order) {
        DrawBuffFx(r, p, true);   // _downani：本人的底层状态先画，再画本人（对象:显示）
        DrawSprite(r, p);
    }
}

// 悬停命中（lua 战斗\对象.lua:68 检查透明）：用当前帧像素 alpha 判，不是用格子矩形。
// 从最后绘制的单位往前找，鼠标点在重叠区域时命中的是画在上面的那一只。
int ActionPlayer::HitUnit(int x, int y) const
{
    std::vector<int> order;
    BuildOrder(order);
    for (int i = (int)order.size() - 1; i >= 0; --i) {
        int p = order[i];
        HeroAnim* sp = anim_[p];
        if (!sp) continue;
        // 与 DrawSprite 同一个锚点：战斗锚点 + 冲位位移
        const int ax = home_[p].x + (int)ox_[p];
        const int ay = home_[p].y + (int)oy_[p];
        if (sp->HitTest(ax, ay, x, y)) return p;
    }
    return 0;
}

// 自检：返回当前帧原始宽高与 WAS 锚点（keyX/keyY），确认"是不是被缩放了"
bool ActionPlayer::FrameInfo(int pos, int* w, int* h, int* kx, int* ky)
{
    if (pos < 0 || pos >= 31) return false;
    HeroAnim* sp = anim_[pos];
    if (!sp) return false;
    Was* was = sp->CurrentWas();
    if (!was) return false;
    const WasFrame* f = was->GetFrame(was->GetCurrentFrame());
    if (!f) return false;
    if (w)  *w  = f->width;
    if (h)  *h  = f->height;
    if (kx) *kx = f->keyX;
    if (ky) *ky = f->keyY;
    return true;
}

bool ActionPlayer::SpriteBounds(int pos, int* cx, int* top, int* contentTop)
{
    if (pos < 0 || pos >= 31) return false;
    HeroAnim* sp = anim_[pos];
    if (!sp) return false;
    Was* w = sp->CurrentWas();
    if (!w) return false;
    const WasFrame* f = w->GetFrame(w->GetCurrentFrame());
    if (!f) return false;

    // Was::Render  dst.x = x - keyX, dst.y = y - keyY（1:1，无缩放）
    // Lua `_状态条:置中心(30, ...)`：条以“绘制点 x”为中心，不按帧宽居中（帧宽含武器/披风会偏）
    if (cx)  *cx  = home_[pos].x + (int)ox_[pos];

    // 竖向基准只在"站立（guard）帧"取一次（不含位移偏移），此后固定，
    // 否则动画逐帧 keyY 不同，血条会上下跳
    if (barBaseSet_[pos]) {
        if (contentTop) *contentTop = 0;
        if (top) *top = barBaseTop_[pos] + (int)oy_[pos];   // 跟随冲位位移，但不随逐帧 keyY 跳
    } else {
        if (sp->current == HeroAnim::Action::Guard) {
            barBaseTop_[pos] = home_[pos].y - f->keyY;
            barBaseSet_[pos]  = true;
        }
        if (top) *top = (barBaseSet_[pos] ? barBaseTop_[pos]
                                          : home_[pos].y - f->keyY) + (int)oy_[pos];
        if (contentTop) *contentTop = f->contentTop;
    }
    return true;
}

void ActionPlayer::Play(const std::vector<Action>& acts, IBattleSink* sink)
{
    sink_     = sink;
    lastAtk_  = 0;

    for (size_t i = 0; i < acts.size(); ++i)
    {
        const Action& a = acts[i];

        // ★ 战斗文字（左下聊天面板实时播报）：动作里带了 text 就先排一个"念一句"的零时长步，
        //   轮到它才播报，和 lua 回合数据按顺序回放同口径。
        //   喊话(HanHua) 的 text 是气泡内容，由它自己的 kShout 步处理，这里跳过。
        if (a.kind != ActKind::HanHua && !a.text.empty()) {
            Step t;
            t.kind = kSay;
            t.pos  = a.pos;
            t.text = a.text;
            t.dur  = 0.20f;      // 一条条往外冒，别在同一帧刷满
            steps_.push_back(t);
        }

        switch (a.kind)
        {
        case ActKind::WuGong:
        {
            // Lua 物攻.lua 的连击是 goto 连击：同一动画重播、不再位移，
            // 所以同一条链的后续段直接原地开打，命中节奏才跟得上 Lua
            const bool sameChain = (a.pos == lastAtk_ && a.target == lastTgt_);
            lastAtk_ = a.pos;
            lastTgt_ = a.target;
            Step s;
            if (sameChain) {
                // 连击续段：Lua 物攻.lua 在 ::连击:: 重播 动作_物理攻击 之前，
                //   要等 `自己.模型 == 'guard'`（上一下攻击动作播完）。
                //   我们这边 kPlay 0.7 就出队，动作其实还在播；此时再 PlayOnce(Attack)
                //   会被 HeroAnim 的 `current == a && oneShot` 直接忽略 → 只看到一次挥砍。
                //   所以续段先插一个"等动作播完回 guard"的步。
                Step f;
                f.kind = kPlayFinish; f.pos = a.pos; f.dur = 0.0f;
                steps_.push_back(f);
            }
            if (a.protector > 0 && !sameChain) {
                // 物攻.lua:20-29 —— 保护者 动作_快速移动(自己:取攻击坐标(对象, 25)) 和
                // 攻击方 动作_快速移动(取攻击坐标(对象)) 是【同时】开始的：
                //   保护者 移动速度 = 500，攻击方 = 1000
                s.kind   = kMovePair;
                s.pos    = a.pos;
                s.target = a.target;
                s.speed  = 1000.0f;
                s.pos2   = a.protector;
                s.speed2 = 500.0f;
                s.gap2   = 25.0f;
            } else {
                s.kind   = kMoveIn;
                s.pos    = a.pos;
                s.target = a.target;
                s.speed  = 1000.0f;             // 物攻.lua:28 自己.移动速度 = 1000
                s.dur    = sameChain ? 0.02f : 0.25f;
            }
            steps_.push_back(s);

            // Lua 物攻.lua：动作_物理攻击()，帧事件 a/b >= 0.7 才播放掉血
            // 帧率三档（物攻.lua:54-60）：带附法 20ms / 首段 40ms / 连击续段 33ms
            bool hasFuFa = false;
            for (size_t j = i + 1; j < acts.size() && j <= i + 4; ++j) {
                ActKind k = acts[j].kind;
                // 受击/反震/隔山/收尾都不算"下一条独立动作"，继续往前看
                if (k == ActKind::WuShang || k == ActKind::WuFan ||
                    k == ActKind::WuGongEnd || k == ActKind::FaShang) continue;
                if (k == ActKind::FuFa) hasFuFa = true;
                break;                          // 遇到别的主动作就停止往前看
            }
            Step p;
            p.kind = kPlay; p.pos = a.pos; p.target = a.target;
            p.anim = HeroAnim::Action::Attack; p.until = 0.7f;
            p.frameMs = hasFuFa ? kMsWuGongFuFa : (sameChain ? kMsWuGongCombo : kMsWuGong);
            // 物攻.lua:62-69 —— 攻击动作一开始就把保护者的那份物伤播掉（不等 0.7 帧事件）
            if (a.protector > 0) {
                p.sidePos    = a.protector;
                p.sideValue  = a.protectValue;
                p.sideTag    = a.protectTag;
                p.sideDefend = a.protectDefend;
                p.sideDead   = a.protectDead;
                p.sideVanish = a.protectVanish;
                Log("[GUARD] pos%d 攻击起手 → 保护者 pos%d 出物伤 %.0f\n",
                    a.pos, a.protector, a.protectValue);
            }
            steps_.push_back(p);
            break;
        }

        case ActKind::WuShang:
        {
            Step h;
            h.kind = kHit; h.pos = a.target; h.target = lastAtk_;
            h.value = a.value; h.tag = a.dodge ? -1 : a.tag;
            h.dodge = a.dodge; h.dur = 0.10f;
            h.dead  = a.dead;
            h.defend = a.defend;             // 物伤.lua:37 挨打方指令=防御 → 动作_防御
            h.frameMs = a.defend ? kMsWuShangDef : kMsWuShang;   // 物伤.lua 1/20；防御 1/15
            steps_.push_back(h);

            if (a.dead)
            {
                Step d;
                d.kind = kDie; d.pos = a.target; d.dur = 0.30f;
                d.vanish = a.vanish;         // 物伤.lua:60 t.消失 → 2 秒后删除
                steps_.push_back(d);
            }

            // 注意：这里不归位。Lua 物攻.lua 要等整条链（反击/附法/隔山）播完
            // 才 动作_快速移动(战斗坐标)，回位交给后面的 WuGongEnd。
            break;
        }

        case ActKind::WuFan:
        {
            // 反击（Lua 物反.lua）：站原地播 动作_物理攻击，0.7 帧出伤害，**不冲过去**
            //   物反.lua 里没有 动作_快速移动，攻击方这时还没回位，两个人挨在一起
            lastAtk_ = a.pos;
            // Lua 物反.lua:21-32 每 10ms 检查，等反击者的受击动作真正回到 guard；
            // 固定等 180ms 会让不同帧数的模型提前/延后反击，肉眼就是反击帧率不对。
            Step w;
            w.kind = kPlayFinish; w.pos = a.pos; w.dur = 0.0f;
            steps_.push_back(w);

            Step p;
            p.kind = kPlay; p.pos = a.pos; p.target = a.target;
            p.anim = HeroAnim::Action::Attack; p.until = 0.7f;
            p.frameMs = kMsWuFan;            // 物反.lua:36 置帧率(1/14)
            steps_.push_back(p);
            break;
        }

        case ActKind::WuGongEnd:
        {
            // 物攻收尾（Lua 物攻.lua 末尾）：等自己模型回到 guard，再快速移动回战斗坐标
            // 但 Lua 是 if not 自己.是否死亡 then …——阵亡者不回位，保持 die/墓碑帧
            if (IsDead(a.pos)) {
                // 攻击方阵亡：自己不回位，但替挡过的保护者已经站出去了，仍要跑回战斗坐标
                if (a.protector > 0 && !IsDead(a.protector)) {
                    Step r;
                    r.kind = kMoveOut; r.pos = a.protector; r.speed = 500.0f;
                    steps_.push_back(r);
                    Log("[GUARD] 攻击方已阵亡，保护者 pos%d 单独回位（速度 500）\n", a.protector);
                }
                break;
            }
            Step f;
            f.kind = kPlayFinish; f.pos = a.pos; f.dur = 0.08f;
            steps_.push_back(f);

            Step o;
            if (a.protector > 0) {
                // 物攻.lua:131-140 —— 有保护时【两个人一起】快速移动回各自的战斗坐标：
                //   自己.移动速度 = 1000，保护者沿用抢位时的 500
                o.kind = kMovePair;
                o.pos  = a.pos;
                o.speed = 1000.0f;
                o.pos2 = a.protector;
                o.speed2 = 500.0f;
                o.pairHome = true;
                Log("[GUARD] pos%d 与保护者 pos%d 一起回位（1000 / 500）\n", a.pos, a.protector);
            } else {
                o.kind = kMoveOut; o.pos = a.pos; o.target = a.target;
                o.speed = 1000.0f;               // 物攻.lua:134 自己.移动速度 = 1000
            }
            steps_.push_back(o);
            break;
        }

        case ActKind::FaShu:
        {
            lastAtk_ = a.pos;
            Step p;
            p.kind = kPlay; p.pos = a.pos; p.target = a.target;
            p.anim = HeroAnim::Action::Magic;
            p.magic = true;                 // 法术：等特效播完再出伤害
            p.effectId = a.id;              // 801 -> magic\0801.tca
            p.sfxId    = a.id;              // Lua 技能音效(技能.特效)：音效编号不随开关变化
            // 全屏 / 逐目标：Lua 法术.lua 先看 技能.全屏，再看 自己.目标 整张表
            p.fullscreen = SkillFullscreen(a.id);
            // 「全屏法术开关 = 关」只换【五法特效】的第二套素材（特效+10001，逐目标播）。
            // Lua 法术.lua:31-38 是 for 五法特效 表里逐个比对；1~4 法（0801/0802…）
            // 不在表里，套 +10001 会去找根本不存在的 magic/10801.tca → 特效直接没得播。
            if (!fullscreenMagic_ && IsWuFaMagicFx(a.id)) {
                p.effectId = a.id + 10001;    // 五法第二套逐目标素材
                p.fullscreen = -1;
            }
            p.targets    = a.targets;       // 空则 kPlay 退回 target 单点
            if (p.targets.empty() && a.target >= 0 && a.target < 31)
                p.targets.push_back(a.target);
            p.frameMs = kMsFaShu;           // 法术.lua:52 置帧率(1/20)
            steps_.push_back(p);

            Step w;
            w.kind = kWait; w.pos = a.pos; w.dur = 0.25f;
            steps_.push_back(w);
            break;
        }

        case ActKind::FaShang:
        {
            Step h;
            h.kind = kHit; h.pos = a.target; h.target = lastAtk_;
            h.value = a.value; h.tag = a.tag;
            h.magic = true; h.dur = 0.10f;
            h.frameMs = kMsFaShang;          // 法伤.lua:24 置帧率(1/14)
            steps_.push_back(h);

            if (a.dead)
            {
                Step d;
                d.kind = kDie; d.pos = a.target; d.dur = 0.30f;
                d.vanish = a.vanish;         // 法伤.lua:19 t.消失 → 2 秒后删除
                steps_.push_back(d);
            }
            break;
        }

        // 附法（内丹：祝融取火/大海无量/霹雳流星/乘风破浪/浩然正气）
        // 服务端 物理攻击 命中后直接打出一次物理法术，表现按法术走
        case ActKind::FuFa:
        {
            // 附法（Lua 附法.lua）：自己仍做 动作_物理攻击（帧率放慢），
            // 技能 tca 特效挂在目标坐标上播，特效/攻击到 70% 帧才出伤害。
            lastAtk_ = a.pos;
            Step p;
            p.kind = kPlay; p.pos = a.pos; p.target = a.target;
            p.anim = HeroAnim::Action::Attack;
            p.until = 0.7f;
            p.magic = true;          // 等特效播完再落伤害
            p.effectId = a.id;
            p.frameMs = kMsFuFa;     // 附法.lua:31 自己:置帧率(1/30)
            steps_.push_back(p);
            break;
        }

        // 蓝伤（服务端 对象.lua:1412 被法术攻击 的 蓝伤 分支）：
        //   分光化影 / 小楼夜哭 打的是目标的【魔法】，不是气血，
        //   Lua 走 可视减少魔法 → 蓝色数字、不扣血、不判死亡。
        //   魔法.lua 里目标没有任何动作 → noAnim。
        case ActKind::MoFa:
        {
            Step h;
            h.kind = kHit; h.pos = a.target ? a.target : a.pos;
            h.target = lastAtk_;
            h.value = a.value;          // 已是负数（-扣掉的魔法）
            h.tag   = 3;                // 3 = 蓝色魔法数字
            h.mp    = true;
            h.magic = true; h.dur = 0.10f;
            h.noAnim = true;
            h.fx     = a.fx;            // 特效 2（双加的那条魔法）不播 add_mp
            steps_.push_back(h);
            // add_mp 同样挪到命中步里开（与蓝色数字同一时刻，见 kHit 分支）
            break;
        }

        // 气血（服务端 对象.lua 可视增加/减少气血 → 客户端 动作\气血.lua）：
        //   · 数值 >= 0 绿字，< 0 红字
        //   · 目标没有动作（Lua 只改数字和血条）
        //   · 特效==1 时 添加动画('add_hp')
        case ActKind::QiXue:
        {
            int pos = a.target ? a.target : a.pos;
            Step h;
            h.kind = kHit; h.pos = pos; h.target = a.target ? lastAtk_ : a.pos;
            h.value = a.value;                          // 正 = 回血，负 = 扣血
            h.tag   = (a.value >= 0.0) ? 4 : 0;         // 4 = 绿字回血（Lua 0x02020202）
            h.magic = false;
            h.noAnim = true;                            // 不播受击动作/音效
            h.fx     = a.fx;                            // 特效 1=add_hp、2=add_hpmp（双加）
            h.dur   = 0.10f;
            steps_.push_back(h);
            // ★ addon 光效不在这里开：Lua 气血.lua 是"出数字的同时 添加动画('add_hp')"，
            //   提前在 Play() 里开会导致动画在整批动作一开始就播完、数字却要等后面才出来。
            //   改成在命中步（kHit）真正落地时才 PlayAddon，见下面 kHit 分支。
            break;
        }

        // 复活（Lua 动作\复活.lua:动作_复活 = 置模型 'guard'、是否死亡 = false）
        case ActKind::FuHuo:
        {
            Step r;
            r.kind = kRevive;
            r.pos  = a.target ? a.target : a.pos;
            r.dur  = 0.05f;
            steps_.push_back(r);
            break;
        }

        case ActKind::FaShuHou:
        {
            Step w;
            w.kind = kWait; w.pos = a.pos; w.dur = 0.12f;
            steps_.push_back(w);
            break;
        }

        case ActKind::SiWang:
        {
            Step d;
            d.kind = kDie; d.pos = a.pos; d.dur = 0.30f;
            d.vanish = a.vanish;
            steps_.push_back(d);
            break;
        }

        // 挂/摘 BUFF 环绕特效：不能在建步阶段就做（那时整批动作才刚开始，
        //   施法动画还没播到目标身上 → 环绕会提前盖上去）。
        //   Lua 战斗\动作\加BF.lua / 减BF.lua 是【独立动作】，排在前一个动作之后播放，
        //   所以在步序列里占一个 kBuffAdd / kBuffDel 步，轮到时才真正 添加BUFF/删除BUFF。
        case ActKind::JiaBF:
        {
            Step b;
            b.kind   = kBuffAdd;
            b.pos    = a.target ? a.target : a.pos;
            b.target = a.target ? a.target : a.pos;
            b.buffId = a.id;
            b.dur    = 0.0f;
            steps_.push_back(b);
            break;
        }

        case ActKind::JianBF:
        {
            Step b;
            b.kind   = kBuffDel;
            b.pos    = a.target ? a.target : a.pos;
            b.target = a.target ? a.target : a.pos;
            b.buffId = a.id;
            b.dur    = 0.0f;
            steps_.push_back(b);
            break;
        }

        // 保护（旧独立动作）：现在由 WuGong 的 protector 字段一并承担
        //   —— 一起抢位、攻击起手出保护者的物伤、最后一起回位。
        //   若还有调用方走这里，只做抢位（500，停在 25px），不摆 Defend：
        //   Lua 保护者并没有"动作_防御"，它播的是自己那份 物伤（物攻.lua:66）。
        case ActKind::BaoHu:
        {
            Step m;
            m.kind = kMoveIn; m.pos = a.pos; m.target = a.target;
            m.speed = 500.0f;               // 物攻.lua:23 保护.移动速度 = 500
            m.gap   = 25.0f;                // 物攻.lua:24 取攻击坐标(对象, 25)
            steps_.push_back(m);
            break;
        }

        // 道具（对象.lua:970-1004 物品[self.选择]:使用 / 客户端 战斗\动作\道具.lua:11-20）：
        //   Lua 的 道具 动作 显示(x,y) 是空函数 —— 出手方不做任何动作，
        //   表现全部落在"每个目标"身上：服务端 被使用道具 → 道具:使用(目标) →
        //   数据:气血/魔法(值, 1) → 客户端 气血.lua/魔法.lua：绿(蓝)数字 + 添加动画(add_hp/add_mp)
        //   所以这里只留一个极短的停顿，让同一批动作里的目标侧表现立刻播出来。
        case ActKind::DaoJu:
        {
            Step w;
            w.kind = kWait; w.pos = a.pos; w.dur = 0.10f;
            steps_.push_back(w);
            break;
        }

        // 召唤（对象.lua:1014-1029）：主人结印，召唤兽由战场 SetUnitPresent 放进场上
        case ActKind::ZhaoHuan:
        {
            Step p;
            p.kind = kPlay; p.pos = a.pos; p.target = a.pos;
            p.anim = HeroAnim::Action::Magic; p.until = 0.7f;
            steps_.push_back(p);

            Step w;
            w.kind = kWait; w.pos = a.pos; w.dur = 0.20f;
            steps_.push_back(w);
            break;
        }

        // 召还（对象.lua:1031-1035 退出(位置+5)）：同上，召唤兽消失由 SetUnitPresent 的 JianBF 收尾
        case ActKind::ZhaoHuanBack:
        {
            Step p;
            p.kind = kPlay; p.pos = a.pos; p.target = a.target;
            p.anim = HeroAnim::Action::Magic; p.until = 0.7f;
            steps_.push_back(p);
            break;
        }

        // 捕捉（Lua 战斗\动作\捕捉.lua:12-43）：
        //   在 取全屏位置(0) 上放"收妖索"法宝特效 magic/1207.tca（置帧率 1/20），
        //   中心再右移 50px（捕捉.lua:20-21 置中心(-x-50, -y)），播完才处理结果：
        //   成功 → 战场层:删除对象(t.目标)（捕捉.lua:38-40），失败 → 目标原样留着
        case ActKind::BuZhuo:
        {
            Step f;
            f.kind       = kMagic;
            f.pos        = a.pos;
            f.target     = a.target;
            f.effectId   = 1207;              // magic/1207.tca（525x455，37 帧）
            f.fullscreen = 0;                 // 取全屏位置(0) = 画布中心
            f.fullX1     = 50.0f;             // 再往右 50px
            f.fullY1     = 0.0f;
            f.dur        = 1.85f;             // 37 帧 × 50ms
            f.value      = a.value;           // >0.5 = 捕捉成功
            steps_.push_back(f);
            break;
        }

        // 逃跑（Lua 战斗\动作\逃跑.lua:13-28）：
        //   在逃跑对象身上 添加动画(结果 and 'esc_ok' or 'esc_fail')，等它播完；
        //   成功则 战场层:删除对象(自己.位置) 与 (自己.位置+5)
        case ActKind::TaoPao:
        {
            Step f;
            f.kind     = kAddon;
            f.pos      = a.pos;                     // 动画挂在逃跑者自己身上
            f.value    = a.value;                   // >0.5 = 逃跑成功
            f.effectId = (a.value > 0.5) ? 1 : 2;    // 1=esc_ok 2=esc_fail
            f.dur      = 0.75f;                     // esc_*.tca 15 帧 × 50ms（置帧率 1/20）
            steps_.push_back(f);
            break;
        }

        // 战斗文字（提示/播报）：只是往聊天面板写一行，没有任何动画
        case ActKind::TiShi:
        {
            if (a.text.empty()) break;
            Step s;
            s.kind = kSay;
            s.pos  = a.pos;
            s.text = a.text;
            s.dur  = 0.20f;
            steps_.push_back(s);
            break;
        }

        // 喊话（lua 战斗\回合数据.lua:83 战斗数据:喊话 → 动作='喊话'，
        //   播放时 战斗\动作\喊话.lua:10-15 自己:添加喊话(t.内容)）
        //   在动作序列里占一个"零时长"步：轮到这句才冒泡，和 lua 的排队顺序一致。
        case ActKind::HanHua:
        {
            Step s;
            s.kind = kShout;
            s.pos  = a.pos;
            s.text = a.text;
            s.dur  = 0.0f;
            steps_.push_back(s);
            break;
        }

        default:
            break;
        }
    }
}

void ActionPlayer::Update(float dt)
{
    for (auto& b : buffFx_)
        if (b.was) b.was->Update();

    UpdateShouts(dt);

    // 伤害数字上浮 + 淡出
    for (auto& ft : texts_) ft.life -= dt;
    texts_.erase(std::remove_if(texts_.begin(), texts_.end(),
                                [](const FloatText& f) { return f.life <= 0.0f; }),
                 texts_.end());

    fx_.Update();

    // addon 动画（add_hp/add_mp/defense）：一次性播完即摘掉
    for (size_t i = 0; i < addonActive_.size(); ) {
        AddonFx& a = addonActive_[i];
        a.t += dt;
        if (a.was) a.was->Update();          // Was 按自己的帧间隔推进（否则定格在第 0 帧）
        if (!a.was || a.was->IsFinished() || (!a.was->IsPlaying() && a.t > 0.05f)) {
            if (a.was)
                Log("[ADDON] pos%d %s 播完 %.2fs（%d 帧）\n", a.pos, a.name.c_str(), a.t,
                    a.was->GetTotalFrames());
            addonActive_.erase(addonActive_.begin() + i);
        }
        else
            ++i;
    }

    // 死亡后 2 秒消失（Lua 自己.是否删除 = os.time()+2，战场层 更新 到点就摘掉对象）
    for (int p = 0; p < 31; ++p) {
        if (hideT_[p] <= 0.0f) continue;
        hideT_[p] -= dt;
        if (hideT_[p] <= 0.0f) {
            hideT_[p] = 0.0f;
            if (sink_) sink_->OnVanish(p);
            Log("[CLEAN] pos%d 消失（死亡后 2 秒）\n", p);
        }
    }

    if (steps_.empty()) return;

    Step& s = steps_.front();
    s.t += dt;

    // 自检（GDXY2_STEPLOG=1）：某一步超过 8 秒还没出队 = 播放链卡住，打印现场定位
    if (!s.stuckLogged && s.t > 8.0f && getenv("GDXY2_STEPLOG")) {
        s.stuckLogged = true;
        HeroAnim* sp = Sprite(s.pos);
        int fw = 0, fh = 0, kx = 0, ky = 0;
        FrameInfo(s.pos, &fw, &fh, &kx, &ky);
        Log("[STUCK] 卡住 kind=%d pos=%d target=%d t=%.2f dur=%.2f started=%d "
            "sprite=%d oneShot=%d anim=%d fxBusy=%d fxFrame=%d/%d frame=%dx%d until=%.2f\n",
            (int)s.kind, s.pos, s.target, (double)s.t, (double)s.dur,
            s.started ? 1 : 0, sp ? 1 : 0, (sp && sp->IsPlayingOnce()) ? 1 : 0,
            (int)s.anim, fx_.Busy() ? 1 : 0, fx_.FrameIndex(), fx_.FrameTotal(), fw, fh,
            (double)s.until);
    }

    switch (s.kind)
    {
    case kWait:
        if (s.t >= s.dur) Pop();
        break;

    // 喊话：轮到这一步才冒泡，冒完立刻出队（零时长，不占回合节奏）
    case kShout:
    {
        if (!s.started) {
            s.started = true;
            AddShout(s.pos, s.text);
        }
        if (s.t >= s.dur) Pop();
        break;
    }

    // BUFF 环绕特效：轮到这一步才真正挂上/摘掉
    //   （建步阶段就挂会让环绕在施法动画播完之前出现）
    case kBuffAdd:
    {
        if (!s.started) {
            s.started = true;
            AddBuffFx(s.target ? s.target : s.pos, s.buffId);
        }
        if (s.t >= s.dur) Pop();
        break;
    }
    case kBuffDel:
    {
        if (!s.started) {
            s.started = true;
            RemoveBuffFx(s.target ? s.target : s.pos, s.buffId);
        }
        if (s.t >= s.dur) Pop();
        break;
    }

    // 战斗文字：轮到这一步时往聊天面板写一行（main 通过 SetSayHandler 接到 ChatBox）
    case kSay:
    {
        if (!s.started) {
            s.started = true;
            if (onSay_ && !s.text.empty()) onSay_(s.text);
        }
        if (s.t >= s.dur) Pop();
        break;
    }

    // 只播一个 addon 动画并等它播完（Lua 逃跑.lua 就是 添加动画 + 等 是否播放）
    case kAddon:
    {
        if (!s.started) {
            s.started = true;
            const char* nm = (s.effectId == 2) ? "esc_fail" : "esc_ok";
            if (PlayAddon(s.pos, nm))
                BattleSfx::PlayAddon(nm);          // 添加动画 里自带 __res:动画音效(v)（只在动画存在时播）
            Log("[FLEE] pos%d 添加动画 %s（%d ms）\n", s.pos, nm, (int)(s.dur * 1000.0f));
        }
        if (s.t >= s.dur) {
            const int fp = s.pos;
            const bool ok = (s.value > 0.5);
            if (ok) {
                // 逃跑成功 = 这个单位已经从战场"退出"（服务端 指令_逃跑 成功即结束战斗）。
                //   逃跑.lua:26-27 删除对象(自己.位置)/(位置+5)，其余人本回合【不再出手】。
                steps_.clear();
                if (sink_) {
                    sink_->OnVanish(fp);
                    sink_->OnVanish(fp + 5);
                    sink_->OnFleeEnd();
                }
                Log("[FLEE] pos%d 与 pos%d 逃离战场，本回合剩余动作全部取消\n", fp, fp + 5);
            } else {
                Pop();
            }
        }
        break;
    }

    // 单独一段"技能特效"（不放施法者动作）：Lua 捕捉.lua 就是 添加技能 + 等 是否播放
    case kMagic:
    {
        if (!s.started) {
            s.started = true;
            if (s.effectId > 0) {
                if (s.fullscreen >= 0) {
                    int cx = 0, cy = 0;
                    FullscreenCenter(s.fullscreen, screenW_, screenH_, &cx, &cy);
                    cx += (int)s.fullX1;
                    cy += (int)s.fullY1;
                    fx_.StartCentered(s.effectId, cx, cy);
                    Log("[FX] 全屏特效 %d 落点 %d,%d\n", s.effectId, cx, cy);
                } else {
                    std::vector<SDL_Point> pts;
                    SDL_Point q;
                    q.x = home_[s.target].x;
                    q.y = home_[s.target].y;
                    pts.push_back(q);
                    fx_.Start(s.effectId, pts);
                    Log("[FX] 特效 %d 落在目标 %d\n", s.effectId, s.target);
                }
                BattleSfx::PlayMagic(s.effectId);     // 技能音效 sound/magic/<id>.wav
            }
        }
        if (s.t >= s.dur) {
            if (s.value > 0.5 && s.target > 0 && sink_) {
                sink_->OnVanish(s.target);           // 捕捉.lua:40 战场层:删除对象(t.目标)
                Log("[CATCH] 捕捉成功，pos%d 从场上删除\n", s.target);
            }
            Pop();
        }
        break;
    }

    case kMoveIn:
    {
        if (IsDead(s.pos)) { Pop(); break; }
        if (!s.started) {
            s.started = true;
            if (s.pos >= 0 && s.pos < 31) {
                // 连击/追击时人已经在目标旁边，位移从"当前偏移"接着走，别再回弹一次
                s.fromX = ox_[s.pos];
                s.fromY = oy_[s.pos];
                AttackOffset(s.pos, s.target, fullX_[s.pos], fullY_[s.pos], s.gap);
                // Lua 控制:动作_快速移动 —— 置模型 'rush'，按 移动速度(px/秒) 往目标走，
                // 到了之后 _next = 'guard'。保护者 500、攻击方 1000（物攻.lua:23 自己/保护）
                float dx = fullX_[s.pos] - s.fromX;
                float dy = fullY_[s.pos] - s.fromY;
                float dist = (float)std::sqrt((double)dx * dx + (double)dy * dy);
                float sp   = (s.speed > 1.0f) ? s.speed : 1000.0f;
                s.dur = (dist > 1.0f) ? (dist / sp) : 0.02f;
                if (s.dur < 0.02f) s.dur = 0.02f;
                if (s.dur > 0.02f && anim_[s.pos])
                    anim_[s.pos]->Play(HeroAnim::Action::Rush);   // 跑动循环
            }
        }
        float k = (s.dur > 0.0f) ? (s.t / s.dur) : 1.0f;
        if (k > 1.0f) k = 1.0f;
        if (s.pos >= 0 && s.pos < 31) {
            ox_[s.pos] = s.fromX + (fullX_[s.pos] - s.fromX) * k;
            oy_[s.pos] = s.fromY + (fullY_[s.pos] - s.fromY) * k;
        }
        if (s.t >= s.dur) {
            if (s.pos >= 0 && s.pos < 31 && anim_[s.pos])
                anim_[s.pos]->Play(HeroAnim::Action::Guard);      // _next = 'guard'
            Pop();
        }
        break;
    }

    // ---- 两人同时移动（Lua 保护：攻击方 1000 / 保护者 500 同时 动作_快速移动）----
    case kMovePair:
    {
        const bool aDead  = IsDead(s.pos);
        const bool bDead  = (s.pos2 <= 0) || IsDead(s.pos2);
        if (aDead && bDead) { Pop(); break; }
        if (!s.started) {
            s.started = true;
            // A（攻击方）
            float durA = 0.02f, durB = 0.02f;
            if (!aDead && s.pos >= 0 && s.pos < 31) {
                s.fromX = ox_[s.pos];
                s.fromY = oy_[s.pos];
                if (s.pairHome) {
                    s.fullX1 = 0.0f; s.fullY1 = 0.0f;
                } else {
                    AttackOffset(s.pos, s.target, fullX_[s.pos], fullY_[s.pos], s.gap);
                    s.fullX1 = fullX_[s.pos]; s.fullY1 = fullY_[s.pos];
                }
                durA = PairDur(s.fromX, s.fromY, s.fullX1, s.fullY1, s.speed);
                if (durA > 0.02f && anim_[s.pos]) anim_[s.pos]->Play(HeroAnim::Action::Rush);
            }
            // B（保护者）：抢位时目标点是"攻击方战斗坐标 → 被保护者"这条线上距被保护者 25px
            if (!bDead && s.pos2 >= 0 && s.pos2 < 31) {
                s.from2X = ox_[s.pos2];
                s.from2Y = oy_[s.pos2];
                if (s.pairHome) {
                    s.full2X = 0.0f; s.full2Y = 0.0f;
                } else {
                    float tx = 0.0f, ty = 0.0f;
                    AttackOffset(s.pos, s.target, tx, ty, s.gap2);   // 以攻击方为原点
                    s.full2X = (float)home_[s.pos].x + tx - (float)home_[s.pos2].x;
                    s.full2Y = (float)home_[s.pos].y + ty - (float)home_[s.pos2].y;
                }
                durB = PairDur(s.from2X, s.from2Y, s.full2X, s.full2Y, s.speed2);
                if (durB > 0.02f && anim_[s.pos2]) anim_[s.pos2]->Play(HeroAnim::Action::Rush);
            }
            s.dur = (durA > durB) ? durA : durB;   // 两个都到了才继续（Lua 等两人 是否移动 false）
        }
        if (s.t >= s.dur || s.dur <= 0.0f) {
            // 收尾：两人各自回到终点并切 guard（Lua _next = 'guard'）
            if (!aDead && s.pos >= 0 && s.pos < 31) {
                ox_[s.pos] = s.fullX1; oy_[s.pos] = s.fullY1;
                if (anim_[s.pos]) {
                    // 回位时恢复战斗方向（物攻.lua:145-152 两人都 置方向(战斗方向)）
                    if (s.pairHome) anim_[s.pos]->SetDirection(SideDir(s.pos, allyDir_, enemyDir_));
                    anim_[s.pos]->Play(HeroAnim::Action::Guard);
                }
            }
            if (!bDead && s.pos2 >= 0 && s.pos2 < 31) {
                ox_[s.pos2] = s.full2X; oy_[s.pos2] = s.full2Y;
                if (anim_[s.pos2]) {
                    // 物攻.lua:34-40 到位后 保护:置方向(保护.战斗方向)
                    anim_[s.pos2]->SetDirection(SideDir(s.pos2, allyDir_, enemyDir_));
                    anim_[s.pos2]->Play(HeroAnim::Action::Guard);
                }
            }
            Pop();
            break;
        }
        // 各自按自己的速度走，先到的先停
        if (!aDead && s.pos >= 0 && s.pos < 31) {
            float durA = PairDur(s.fromX, s.fromY, s.fullX1, s.fullY1, s.speed);
            float k = (durA > 0.0f) ? (s.t / durA) : 1.0f;
            if (k > 1.0f) k = 1.0f;
            ox_[s.pos] = s.fromX + (s.fullX1 - s.fromX) * k;
            oy_[s.pos] = s.fromY + (s.fullY1 - s.fromY) * k;
        }
        if (!bDead && s.pos2 >= 0 && s.pos2 < 31) {
            float durB = PairDur(s.from2X, s.from2Y, s.full2X, s.full2Y, s.speed2);
            float k = (durB > 0.0f) ? (s.t / durB) : 1.0f;
            if (k > 1.0f) k = 1.0f;
            ox_[s.pos2] = s.from2X + (s.full2X - s.from2X) * k;
            oy_[s.pos2] = s.from2Y + (s.full2Y - s.from2Y) * k;
        }
        break;
    }

    case kMoveOut:
    {
        // 阵亡者不回位、不切 standing（Lua 物攻.lua: elseif not 自己.是否死亡 then）
        if (IsDead(s.pos)) { Pop(); break; }
        if (!s.started) {
            s.started = true;
            // 跑回战斗坐标：从当前偏移走回 0，速度同上（保护者 500 / 攻击方 1000）
            if (s.pos >= 0 && s.pos < 31) {
                float dx = -ox_[s.pos];
                float dy = -oy_[s.pos];
                float dist = (float)std::sqrt((double)dx * dx + (double)dy * dy);
                float sp   = (s.speed > 1.0f) ? s.speed : 1000.0f;
                s.dur = (dist > 1.0f) ? (dist / sp) : 0.05f;
                if (s.dur < 0.05f) s.dur = 0.05f;
                s.fromX = ox_[s.pos];
                s.fromY = oy_[s.pos];
                if (anim_[s.pos]) anim_[s.pos]->Play(HeroAnim::Action::Rush);
            }
        }
        float k = (s.dur > 0.0f) ? (s.t / s.dur) : 1.0f;
        if (k > 1.0f) k = 1.0f;
        if (s.pos >= 0 && s.pos < 31) {
            ox_[s.pos] = s.fromX * (1.0f - k);
            oy_[s.pos] = s.fromY * (1.0f - k);
        }
        if (s.t >= s.dur) {
            if (s.pos >= 0 && s.pos < 31) {
                ox_[s.pos] = 0.0f;
                oy_[s.pos] = 0.0f;
                if (anim_[s.pos]) {
                    anim_[s.pos]->SetDirection(SideDir(s.pos, allyDir_, enemyDir_));
                    anim_[s.pos]->Play(HeroAnim::Action::Guard);
                }
            }
            Pop();
        }
        break;
    }

    case kPlay:
    {
        HeroAnim* sp = Sprite(s.pos);
        if (!sp) { Pop(); break; }
        if (IsDead(s.pos)) { Pop(); break; }   // 死者不再播攻击/法术

        if (!s.started) {
            s.started = true;
            sp->PlayOnce(s.anim, HeroAnim::Action::Guard);
            // Lua 每个 动作.lua 的 置帧率(1/N)：这里按动作类型设帧间隔
            ApplyFrameMs(sp, s.anim, s.frameMs);
            // 动作音效（Lua 控制:动作_物理攻击/法术攻击 起手就放 sound/char/<原形>/<act>.wav）
            if (s.anim == HeroAnim::Action::Attack)
                BattleSfx::PlayChar(sp->CharId(), "attack");
            else if (s.anim == HeroAnim::Action::Magic) {
                BattleSfx::PlayChar(sp->CharId(), "magic");
                BattleSfx::PlayMagic(s.sfxId > 0 ? s.sfxId : s.effectId);    // 技能音效（Lua 技能音效 -> sound/magic）
            }
            // Lua 法术.lua：施法一开始就把特效挂到目标坐标上。
            //   · 普通法术：for v in 目标 do 动画:显示(v.x,v.y) —— 每个目标各画一份（同一动画）
            //   · 全屏技能（技能.全屏）：取全屏位置 + 置中心 + 显示(0,0) —— 只画一份并居中
            if (s.magic && s.effectId > 0) {
                if (s.fullscreen >= 0) {
                    int cx = 0, cy = 0;
                    FullscreenCenter(s.fullscreen, screenW_, screenH_, &cx, &cy);
                    // Lua 法术.lua:60-66：置中心(-tcp.x + w - x, -tcp.y + h - y) 用的是
                    // tcp【表头】的 width/height/x/y，等价于「表头画布中心钉在 (x,y)」。
                    // 不能拿逐帧尺寸/逐帧 key 当锚点：5 法全屏逐帧 259x85 → 640x479，
                    // 逐帧居中会让整幅画面一帧一跳（全屏 5 法抖动的根因）。
                    // 640x480 的素材画布 → 按窗口等比铺满（取宽/高比例的小者，防 1024x600 这类
                    // 非 4:3 窗口竖向溢出）：800x600 时 1.25 倍刚好铺满整屏。
                    float fxScale = 1.0f;
                    if (screenW_ > 0 && screenH_ > 0) {
                        float sw = screenW_ / 640.0f;
                        float sh = screenH_ / 480.0f;
                        fxScale = (sw < sh) ? sw : sh;
                    }
                    fx_.StartCanvasCentered(s.effectId, cx, cy, fxScale);
                    Log("[FX] 全屏特效 %d（档位 %d）画布中心 %d,%d 缩放 %.2f\n",
                        s.effectId, s.fullscreen, cx, cy, (double)fxScale);
                } else {
                    std::vector<SDL_Point> pts;
                    if (!s.targets.empty()) {
                        for (size_t i = 0; i < s.targets.size(); ++i) {
                            int p = s.targets[i];
                            if (p < 0 || p >= 31) continue;
                            if (IsDead(p) && home_[p].y <= -9000) continue;
                            SDL_Point q; q.x = home_[p].x; q.y = home_[p].y;
                            pts.push_back(q);
                        }
                    }
                    if (pts.empty()) {                       // 没有目标表 / 全被过滤 → 单点兜底
                        SDL_Point q;
                        q.x = home_[s.target].x;
                        q.y = home_[s.target].y;
                        pts.push_back(q);
                    }
                    fx_.Start(s.effectId, pts);
                    Log("[FX] 特效 %d 逐目标绘制 %d 份\n", s.effectId, (int)pts.size());
                }
            }
            // 物攻.lua:62-69 —— 攻击动作一开播，保护者的那份物伤立刻播
            //   （物伤.lua 是独立协程，和攻击动作并行，不等 0.7 帧事件）
            if (s.sidePos > 0) {
                ApplyHit(s.sidePos, s.sideValue, s.sideTag, s.sideDefend,
                         s.sideDead, s.sideVanish, false, kMsWuShang, true);
                Log("[GUARD] 保护者 pos%d 起手吃下 %.0f（%s）\n",
                    s.sidePos, s.sideValue, s.sideDefend ? "防御" : "受击");
            }
        }

        // 进度 = 当前帧 / 总帧（Lua 用 置帧事件(dh,a,b) 的 a/b）
        float prog = 1.0f;
        Was* w = sp->CurrentWas();
        if (w && w->GetFrameCount() > 0)
            prog = (float)w->GetCurrentFrame() / (float)w->GetFrameCount();

        bool done = !sp->IsPlayingOnce();
        // 法术：Lua 是先播特效、特效结束才播放法伤，所以这里等特效播完
        bool fxDone = (!s.magic) || (!s.effectId) || (!fx_.Busy());
        if (s.t >= 0.18f && fxDone && (done || prog >= s.until)) {
            if (done) sp->Play(HeroAnim::Action::Guard);
            Pop();
        }
        break;
    }

    case kPlayFinish:
    {
        HeroAnim* sp = Sprite(s.pos);
        if (!sp) { Pop(); break; }
        // 等攻击动作自己播完回到 guard，再归位（Lua: if 自己.模型 == 'guard'）
        if (!sp->IsPlayingOnce() && s.t >= s.dur) {
            if (IsDead(s.pos)) { Pop(); break; }   // 死者保持 die/墓碑帧
            sp->Play(HeroAnim::Action::Guard);
            Pop();
        }
        // 兜底：该外形缺这一组动作（tca 里没有 attack 方向组）时 PlayOnce 永远不会
        //   自己结束，oneShot 一直是 true，这一步会永久卡住 → 内核 viewBusy 常真 → 整场卡死。
        //   给 1.5 秒上限，到点强制回 guard 出队，宁可少播一次归位也不让战斗停下来。
        else if (s.t > 1.5f) {
            Log("[ANIM] pos%d 动作 %.2fs 未自行结束（oneShot=1），兜底回 guard 出队\n",
                s.pos, (double)s.t);
            if (!IsDead(s.pos)) sp->Play(HeroAnim::Action::Guard);
            Pop();
        }
        break;
    }

    case kHit:
    {
        HeroAnim* sp = Sprite(s.pos);
        if (!s.started) {
            s.started = true;
            // 气血/魔法（noAnim）：Lua 的 气血.lua / 魔法.lua 都没有"动作_"，
            // 目标不播受击、也不出声，只是数字/条变化。
            if (!s.dodge && !s.noAnim) BattleSfx::PlayChar(sp ? sp->CharId() : 0, "hit");

            if (s.dodge) {
                // Lua 物伤.lua:17 —— 躲开的一瞬间就 自己:置坐标(自己:取后退坐标(来源, 50))
                // 取后退坐标(对象,距离) = self.xy 沿 "来源→自己" 方向再退 50px
                if (s.pos >= 0 && s.pos < 31) {
                    int ax = home_[s.target].x + (int)ox_[s.target];   // 来源当前画面点
                    int ay = home_[s.target].y + (int)oy_[s.target];
                    float vx = (float)(home_[s.pos].x - ax);
                    float vy = (float)(home_[s.pos].y - ay);
                    float len = std::sqrt(vx * vx + vy * vy);
                    if (len < 1.0f) { vx = 0.0f; vy = 1.0f; len = 1.0f; }
                    ox_[s.pos] = vx / len * 50.0f;
                    oy_[s.pos] = vy / len * 50.0f;
                    Log("[DODGE] pos%d 后撤 50px（%.0f,%.0f），等来源回 guard 再归位\n",
                        s.pos, ox_[s.pos], oy_[s.pos]);
                }
            } else {
                FloatText ft;
                ft.pos   = s.pos;
                // 气血掉血：-v（红）；气血回血：+v（绿，tag 4）；魔法：已是负数（蓝，tag 3）
                double show;
                if (s.mp)            show = s.value;
                else if (s.tag == 4) show =  std::fabs(s.value);   // 回血 +v
                else if (s.value == 0.0) show = 0.0;               // 保护：原挨打方显示 0
                else                 show = -std::fabs(s.value);
                ft.value = show;
                ft.tag   = s.tag;
                ft.life  = ft.maxLife;
                if (s.pos >= 0 && s.pos < 31) {
                    ft.x = home_[s.pos].x + (int)ox_[s.pos];
                    ft.y = home_[s.pos].y + (int)oy_[s.pos];
                }
                texts_.push_back(ft);

                // Lua 气血.lua:20-24 / 魔法.lua:16-20 —— 数字和 addon 光效是同一时刻的：
                //   气血 特效==1 → 添加动画('add_hp')；特效==2 → 添加动画('add_hpmp')
                //   魔法 特效==1 且 数值>0 → 添加动画('add_mp')；特效==2 → 不加动画
                // 放在这里（命中步真正落地），动画和绿/蓝数字才会同时出现在目标身上。
                if (s.noAnim && !s.dodge) {
                    // 添加动画 自带 __res:动画音效(v)（状态.lua:262-269），所以这里也补一声
                    if (s.mp) {
                        if (s.fx != 2 && s.value > 0.0 && PlayAddon(s.pos, "add_mp"))
                            BattleSfx::PlayAddon("add_mp");
                    } else if (s.fx == 2) {
                        // 双加（战斗/对象/事件.lua:592-603 战斗对象:双加 → 增加气血(a,2)）
                        if (PlayAddon(s.pos, "add_hpmp")) BattleSfx::PlayAddon("add_hpmp");
                    } else if (PlayAddon(s.pos, "add_hp")) {   // 气血.lua：特效==1 就够了，不分数值正负
                        BattleSfx::PlayAddon("add_hp");
                    }
                }

                // 蓝伤只动魔法（内核已经扣过），不走 OnDamage。
                // 气血（tag 4 回血 / 负值失血）：内核在生成 QiXue 时已经把 unit.hp
                // 改完了（BattleField 里 t.hp += v），这里再走 OnDamage 会重复扣一次。
                if (!s.mp && s.tag != 4 && s.value > 0.0 && sink_)
                    sink_->OnDamage(s.pos, s.value, s.magic);
                // Lua 物伤.lua：死亡走 动作_死亡，不再播 动作_受击；
                //   防御 → 动作_防御 + 置帧率(1/15)；否则 → 动作_受击 + 置帧率(1/20)
                if (sp && !s.dead && !s.noAnim) {
                    if (s.defend) {
                        sp->PlayOnce(HeroAnim::Action::Defend, HeroAnim::Action::Guard);
                        ApplyFrameMs(sp, HeroAnim::Action::Defend, kMsWuShangDef);
                    } else {
                        sp->PlayOnce(HeroAnim::Action::Hit, HeroAnim::Action::Guard);
                        // 物伤 1/20、法伤 1/14（受击动作用的是目标自己的 hit 动画对象）
                        ApplyFrameMs(sp, HeroAnim::Action::Hit, s.frameMs);
                    }
                }
            }
        }
        if (s.dodge) {
            // Lua 物伤.lua:24-36 —— 定时 10ms 轮询 来源.模型 == 'guard'，
            // 攻击动作播完才 自己:置坐标(自己.战斗坐标)
            HeroAnim* atk = Sprite(s.target);
            const bool atkDone = IsDead(s.target) || !(atk && atk->IsPlayingOnce());
            if (s.t >= s.dur && atkDone) {
                if (s.pos >= 0 && s.pos < 31) {
                    ox_[s.pos] = 0.0f;
                    oy_[s.pos] = 0.0f;
                    Log("[DODGE] pos%d 归位到战斗坐标\n", s.pos);
                }
                Pop();
            }
        } else if (s.t >= s.dur) {
            Pop();
        }
        break;
    }

    // 复活（Lua 动作\复活.lua：动作_复活() = 置模型 'guard'，是否死亡 = false）
    case kRevive:
    {
        HeroAnim* sp = Sprite(s.pos);
        if (!sp) { Pop(); break; }
        if (!s.started) {
            s.started = true;
            dead_[s.pos] = false;                 // 先解除死亡锁，否则 Play 会被 IsDead 拦
            ox_[s.pos] = oy_[s.pos] = 0.0f;
            sp->SetBattleDir8(SideDir(s.pos, allyDir_, enemyDir_));
            sp->Play(HeroAnim::Action::Guard);
            Log("[REVIVE] pos%d 复活回 guard\n", s.pos);
        }
        if (s.t >= s.dur) Pop();
        break;
    }

    case kDie:
    {
        HeroAnim* sp = Sprite(s.pos);
        if (!s.started) {
            s.started = true;
            if (sink_) sink_->OnDeath(s.pos, false);
            // 死亡后停在 die 那一帧（Lua 动作_死亡 没有回 guard 的停止事件）
            BattleSfx::PlayChar(sp ? sp->CharId() : 0, "die");
            dead_[s.pos] = true;     // 后面任何 回位/换站立帧 都要跳过
            // Lua 物伤.lua:60 / 法伤.lua:19 —— if t.消失 then 自己.是否删除 = os.time()+2
            // 怪物/召唤兽 死后 2 秒整个消失；玩家留墓碑
            if (s.vanish) {
                hideT_[s.pos] = 2.0f;
                Log("[DEAD] pos%d die，2 秒后消失（t.消失）\n", s.pos);
            } else {
                Log("[DEAD] pos%d 进入 die（之后禁止回位）\n", s.pos);
            }
            if (sp) sp->PlayOnceHold(HeroAnim::Action::Die);
        }
        if (s.t >= s.dur) Pop();
        break;
    }
    }
}

// ============================================================================
//  战斗喊话气泡（lua 对象\基类\状态.lua:176 添加喊话 + 辅助\精灵_喊话.lua）
//
//  冒泡精灵:初始化(str)
//      self.w = 文本宽 + 10 ; self.h = 文本高 + 10
//      self.y = dh(对象高度) ; self.ty = 0 ; self.dt = 0 ; self.a = 255
//  冒泡精灵:更新(dt)
//      if self.dt > 9 then self.a = self.a - floor(dt*300) end
//      self.dt = self.dt + dt
//      if self.ty > self.y then ... 60px/秒 上浮
//  冒泡精灵:显示(x,y)
//      精灵(ui/hhk.png 九宫拉伸 w,h):置中心(w//2, 0) 显示在 (x, y - self.y - self.h)
//      文本:置中心((w-10)//2, -5)                       显示在 (x, y - self.y - self.h)
//      => 气泡【底边】= y - self.y，self.y 初值 = 对象高度 ⇒ 底边贴精灵顶
//  喊话精灵:添加(v,id)
//      local h = self.h(对象高度)
//      for i = #shout, 1, -1 do  v.ty = h ; h = h + v.h  end
//      if h > 300 then v.dt = 9 end          -- 旧的提前淡出
//  喊话精灵:更新(dt)
//      if shout[1].a == 0 then table.remove(shout, 1) end
// ============================================================================
ActionPlayer::~ActionPlayer()
{
    if (shoutBg_) { shoutBg_->Release(); shoutBg_ = nullptr; }
}

void ActionPlayer::AddShout(int pos, const std::string& markup)
{
    if (pos < 0 || pos >= 31 || markup.empty()) return;
    if (!renderer_) return;

    ShoutBubble b;
    b.rt = std::unique_ptr<RichText>(new RichText());
    b.rt->SetRenderer(renderer_);
    b.rt->SetFont(14, false);        // 和聊天气泡同一个字号，九宫 5px 边距下正好
    b.rt->SetWidth(100);             // lua GGE.文本(100, 200)：折行宽 100
    b.rt->SetLineSpacing(1);
    b.rt->SetText(markup);

    int tw = 0, th = 0;
    b.rt->Measure(&tw, &th);
    if (tw > 100) tw = 100;
    b.w = tw + 10;                   // lua self.w = w + 10
    b.h = th + 10;                   // lua self.h = h + 10

    auto& list = shouts_[pos];
    list.push_back(std::move(b));
    LayoutShouts(pos);

    Log("[SHOUT] pos%d 喊话: %s（气泡 %dx%d，共 %d 条）\n",
        pos, markup.c_str(), list.back().w, list.back().h, (int)list.size());
}

// lua 喊话精灵:添加 —— 从最新往旧排：最新贴底(offT=0)，越旧越往上
void ActionPlayer::LayoutShouts(int pos)
{
    auto& list = shouts_[pos];
    float cursor = 0.0f;
    for (int i = (int)list.size() - 1; i >= 0; --i)
    {
        ShoutBubble& v = list[i];
        v.offT = cursor;
        cursor += (float)v.h;
        if (cursor > 300.0f) v.dt = 9.0f;   // lua: if h > 300 then v.dt = 9 end
    }
}

void ActionPlayer::UpdateShouts(float dt)
{
    if (dt <= 0.0f) dt = 0.0f;

    for (int pos = 0; pos < 31; ++pos)
    {
        auto& list = shouts_[pos];
        if (list.empty()) continue;

        for (auto& b : list)
        {
            if (b.rt) b.rt->Update(dt);

            b.dt += dt;
            if (b.dt > 9.0f && b.a > 0.0f)
            {
                b.a -= (float)std::floor(dt * 300.0f);      // lua a = a - floor(dt*300)
                if (b.a < 0.0f) b.a = 0.0f;
            }

            // 60px/秒 向 offT 上浮（lua 冒泡精灵:更新 里的 ty > y）
            if (b.offT > b.off)
            {
                b.up += dt * 60.0f;
                int step = (int)std::floor(b.up);
                if (step > 0)
                {
                    b.up -= (float)step;
                    b.off += (float)step;
                    if (b.off > b.offT) b.off = b.offT;
                }
            }
        }

        // lua 只在 shout[1].a == 0 时摘掉队首（一次一条）
        if (!list.empty() && list.front().a <= 0.0f)
            list.erase(list.begin());
    }
}

void ActionPlayer::DrawShouts(SDL_Renderer* r)
{
    if (!r) return;

    for (int pos = 0; pos < 31; ++pos)
    {
        auto& list = shouts_[pos];
        if (list.empty()) continue;

        int cx = 0, top = 0, ctop = 0;
        if (!SpriteBounds(pos, &cx, &top, &ctop)) continue;

        for (auto& b : list)
        {
            if (b.a <= 0.0f) continue;

            const int w  = b.w;
            const int h  = b.h;
            const int bx = cx - w / 2;                       // 置中心(w//2, 0)
            const int by = top - (int)std::lround(b.off) - h; // 底边 = 精灵顶 - 叠放偏移

            Uint8 a = (Uint8)(b.a < 0 ? 0 : (b.a > 255 ? 255 : b.a));

            if (!shoutBg_)
                shoutBg_ = Image::CreateFromFile(ResDataPath("ui/hhk.png").c_str());
            if (shoutBg_)
            {
                SDL_Texture* tex = shoutBg_->AcquireTexture(r);
                if (tex)
                {
                    SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
                    SDL_SetTextureAlphaMod(tex, a);
                    UiDraw::NineSlice(r, tex, shoutBg_->GetWidth(), shoutBg_->GetHeight(),
                                      bx, by, w, h, 5);       // 资源.lua: ui/hhk.png p1..p4 = 5
                    SDL_SetTextureAlphaMod(tex, 255);
                }
            }

            if (b.rt)
            {
                b.rt->SetAlpha((int)a);
                // lua 文本 置中心((w-10)//2, -5)：左上角 = (气泡x + 5, 气泡顶 + 5)
                b.rt->Draw(r, bx + 5, by + 5);
            }
        }
    }
}
