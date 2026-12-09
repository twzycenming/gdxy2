#include "SpeechBubble.h"

#include <cmath>
#include <fstream>
#include <iterator>
#include <vector>

#include "Image.h"
#include "RichText.h"
#include "UiDraw.h"
#include "res/Was.h"
#include "utils.hpp"

namespace
{
// ＧＭ 气泡（assets/9368F59D.was，77x72：黑底 + 金色虚线描边 + 左上/右下红心）
//   底图按 1:1 像素平铺（见 TileGmBg），所以气泡最小就是素材原大 77x72
const int kGmSrcW   = 77;
const int kGmSrcH   = 72;
const int kGmPadX   = 22;   // 文本左右留白（16 边框 + 6 空隙）
const int kGmPadY   = 12;   // 文本上下留白
const int kGmTopY   = 20;   // 用户要求：固定贴屏幕 Y=20
const int kGmFaceW  = 60;   // 气泡左侧小精灵固定槽位宽（4 只素材单帧最宽 60）
const int kGmFaceH  = 60;   // 固定槽位高（单帧最高 60）
const int kGmFaceGap = 6;   // 小精灵右边缘到气泡左边缘的空隙（实测这个间距位置正好）
const int kGmFaceDrop = 0;  // 垂直微调（正数=往下），当前实测正好，留作手感调整

// ＧＭ 气泡队列：单条存活 / 淡出速度
const float kGmHold = 6.0f;     // 一条显示多久后开始淡出（秒）
const int   kGmMaxQueue = 8;    // 队列上限（lua 头顶聊天: #对话>=8 就丢最老的）
// 4 只小精灵：张嘴巴 / 带眼镜 / 红爱心眼 / 默认（都在 assets/data/dbq）
const char* const kGmAnimFiles[] = { "8DF8B757.was", "333A64CB.was", "271991A6.was", "DC43001F.was" };
}   // namespace

SpeechBubble::~SpeechBubble()
{
    if (bg_) { bg_->Release(); bg_ = nullptr; }
    delete gmBg_;  gmBg_ = nullptr;
    for (Was* w : gmAnims_) delete w;
    gmAnims_.clear();
}

// ＧＭ 气泡旁的小精灵：assets/data/dbq 下 4 只随机轮换（lua 头顶聊天.lua 里
//   biaoq = 动画类(资源类:取文件2("gires.wd1",0x271991A6))，注释标了 0x8DF8B757 张嘴巴、
//   0x333A64CB 带眼镜、0xDC43001F 眼睛红爱心，这里把它们做成随机表情）
void SpeechBubble::LoadGmAnim()
{
    if (gmAnimTried_ || !renderer_) return;
    gmAnimTried_ = true;

    for (const char* name : kGmAnimFiles)
    {
        const std::string path = ResDataPath((std::string("dbq/") + name).c_str());
        std::ifstream in(path.c_str(), std::ios::binary);
        if (!in) { Log("[SHOUT] ＧＭ 小精灵缺失 %s\n", path.c_str()); continue; }
        std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        Was* w = new Was();
        if (!w->LoadFromMemory(renderer_, bytes.data(), bytes.size())) {
            delete w;
            Log("[SHOUT] ＧＭ 小精灵解码失败 %s\n", path.c_str());
            continue;
        }
        w->SetLoop(true);
        // 帧率不自己设：lua 头顶聊天.lua 里只写 biaoq:更新()，从不 置帧率，
        //   走引擎默认帧间隔（Was 默认 125ms）。自己设 100/50ms 就会一顿一顿。
        if (const char* e = getenv("GDXY2_GMANIM_MS")) { int v = atoi(e); if (v >= 10 && v <= 1000) w->SetFrameTime((uint32_t)v); }
        // 每帧宽高+key 都在变（如 271991A6：w=56/57/58 ↔ keyX=4/5/6），必须用逐帧 key
        //   定位（Anchor::FrameKey，和 mapani/change_point.tcp 同一口径），
        //   按贴图左上角钉死画会左右蹭 2px。
        w->SetAnchor(Was::Anchor::FrameKey);
        w->Play();
        gmAnims_.push_back(w);

        const WasFrame* f0 = w->GetFrame(0);
        Log("[SHOUT] ＧＭ 小精灵 %s OK %dx%d 帧数=%d 帧间隔=%ums\n",
            name, f0 ? f0->width : 0, f0 ? f0->height : 0, w->GetFrameCount(), (unsigned)w->GetFrameTime());
    }
    Log("[SHOUT] ＧＭ 小精灵共 %d 只（随机表情）\n", (int)gmAnims_.size());
}

// 给排到队首的那一条挑一只小精灵，并从第 0 帧开始播
void SpeechBubble::StartGmAnim(GmItem& g)
{
    if (gmAnims_.empty()) { g.anim = -1; return; }

    static int lastPick = -1;
    int idx = (int)(rand() % (int)gmAnims_.size());
    if (gmAnims_.size() > 1 && idx == lastPick) idx = (idx + 1) % (int)gmAnims_.size();  // 别连着两次同一只
    lastPick = idx;

    g.anim = idx;
    Was* w = gmAnims_[idx];
    w->SetFrame(0);
    w->Play();
    Log("[SHOUT] ＧＭ 气泡使用小精灵 #%d\n", idx);
}

// 自检：GDXY2_GMANIM_FRAME=N 定格在第 N 帧，用来逐帧量「主体重心」有没有左右位移
static void ApplyGmFrameHook(Was* w)
{
    if (!w) return;
    if (const char* e = getenv("GDXY2_GMANIM_FRAME")) {
        const int n = atoi(e);
        if (n >= 0 && n < w->GetFrameCount()) { w->SetFrame(n); w->Pause(); }
    }
}

void SpeechBubble::LoadGmBg()
{
    if (gmBg_ || !renderer_) return;
    const std::string path = ResDataPath("dbq/9368F59D.was");
    std::ifstream in(path.c_str(), std::ios::binary);
    if (!in) { Log("[SHOUT] ＧＭ 气泡底图缺失 %s\n", path.c_str()); return; }
    std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    Was* w = new Was();
    if (!w->LoadFromMemory(renderer_, bytes.data(), bytes.size())) { delete w; Log("[SHOUT] ＧＭ 气泡底图解码失败 %s\n", path.c_str()); return; }
    gmBg_ = w;
    const WasFrame* f = gmBg_->GetFrame(0);
    Log("[SHOUT] ＧＭ 气泡底图 OK %dx%d 帧数=%d 平铺1:1\n",
        f ? f->width : 0, f ? f->height : 0, gmBg_->GetFrameCount());
}

void SpeechBubble::SayGm(const std::string& markup)
{
    if (!renderer_ || markup.empty()) return;
    LoadGmBg();

    GmItem g;
    g.rt = std::unique_ptr<RichText>(new RichText());
    g.rt->SetRenderer(renderer_);
    g.rt->SetFont(14, false);
    g.rt->SetWidth(440);            // 太长的公告折行，别横出屏幕
    g.rt->SetLineSpacing(1);
    g.rt->SetDefaultColor(0xFFFFFF);
    g.rt->SetText(markup);

    int tw = 0, th = 0;
    g.rt->Measure(&tw, &th);
    if (tw < 8) tw = 8;
    g.tw = tw;
    g.w = tw + kGmPadX * 2;                 // 宽度＝文字宽 + 左右留白（底图横向平铺撑开），小精灵站气泡外面
    g.h = th + kGmPadY * 2;                 // 高度跟着文字，但不小于素材原高
    if (g.w < kGmSrcW) g.w = kGmSrcW;       // 77
    if (g.h < kGmSrcH) g.h = kGmSrcH;       // 72 —— 保证底图上下边框 1:1 不被压
    g.ty = (g.h - th) / 2;                  // 文字在气泡里垂直居中

    // 队列：新消息排到队尾，屏幕上永远只有队首那一条（旧的淡出完才轮到下一条）
    gm_.push_back(std::move(g));
    while ((int)gm_.size() > kGmMaxQueue) gm_.erase(gm_.begin() + 1);   // 丢最老的待显示条，别打断当前

    Log("[SHOUT] ＧＭ 气泡入队: %s（%dx%d，队列 %d 条，居中 Y=%d）\n",
        markup.c_str(), gm_.back().w, gm_.back().h, (int)gm_.size(), kGmTopY);
}

void SpeechBubble::Say(long long key, int feetX, int feetY, int height, const std::string& markup)
{
    if (!renderer_ || markup.empty()) return;

    feet_[key] = Anchor{ feetX, feetY };

    Item b;
    b.rt = std::unique_ptr<RichText>(new RichText());
    b.rt->SetRenderer(renderer_);
    b.rt->SetFont(14, false);       // 与战斗喊话/聊天气泡同一字号
    b.rt->SetWidth(100);            // lua GGE.文本(100, 200)
    b.rt->SetLineSpacing(1);
    b.rt->SetText(markup);

    int tw = 0, th = 0;
    b.rt->Measure(&tw, &th);
    if (tw > 100) tw = 100;
    b.w   = tw + 10;                // lua self.w = w + 10
    b.h   = th + 10;                // lua self.h = h + 10
    b.hgt = (height > 0) ? height : 60;

    auto& list = list_[key];
    list.push_back(std::move(b));
    Layout(key);

    Log("[SHOUT] map key=%lld 喊话: %s（气泡 %dx%d，脚底 %d,%d 高度 %d）\n",
        key, markup.c_str(), list.back().w, list.back().h, feetX, feetY, height);
}

void SpeechBubble::SetFeet(long long key, int feetX, int feetY)
{
    feet_[key] = Anchor{ feetX, feetY };
}

void SpeechBubble::Forget(long long key)
{
    list_.erase(key);
    feet_.erase(key);
}

void SpeechBubble::Clear()
{
    list_.clear();
    feet_.clear();
}

// lua 喊话精灵:添加 —— 最新贴底(offT=0)，越旧越往上
void SpeechBubble::Layout(long long key)
{
    auto it = list_.find(key);
    if (it == list_.end()) return;

    auto& list = it->second;
    float cursor = 0.0f;
    for (int i = (int)list.size() - 1; i >= 0; --i)
    {
        Item& v = list[i];
        v.offT = cursor;
        cursor += (float)v.h;
        if (cursor > 300.0f) v.dt = 9.0f;     // lua: if h > 300 then v.dt = 9 end
    }
}

void SpeechBubble::Update(float dt)
{
    if (dt <= 0.0f) return;

    // ＧＭ 顶部气泡：队列显示，只有队首那一条活着 + 在画；
    //   它的 6 秒计时结束、淡出到 0 之后才会轮到下一条（不会同时出现多个气泡）
    if (!gm_.empty())
    {
        GmItem& g = gm_.front();
        if (g.rt) g.rt->Update(dt);
        g.dt += dt;
        if (g.dt > kGmHold && g.a > 0.0f)
        {
            g.a -= (float)std::floor(dt * 300.0f);
            if (g.a < 0.0f) g.a = 0.0f;
        }
        if (g.a <= 0.0f)
        {
            Log("[SHOUT] ＧＭ 气泡显示完毕出队（t=%ums dt=%.2f，剩 %d 条）\n",
                (unsigned)SDL_GetTicks(), g.dt, (int)gm_.size() - 1);
            gm_.erase(gm_.begin());
        }
    }

    for (auto& kv : list_)
    {
        auto& list = kv.second;
        if (list.empty()) continue;

        for (auto& b : list)
        {
            if (b.rt) b.rt->Update(dt);

            b.dt += dt;
            if (b.dt > 9.0f && b.a > 0.0f)
            {
                b.a -= (float)std::floor(dt * 300.0f);    // lua a = a - floor(dt*300)
                if (b.a < 0.0f) b.a = 0.0f;
            }

            // 60px/秒 向 offT 上浮（lua 冒泡精灵:更新 的 ty > y）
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

        // lua 只在 shout[1].a == 0 时摘队首（一次一条）
        if (!list.empty() && list.front().a <= 0.0f)
            list.erase(list.begin());
    }
}

// ＧＭ 频道气泡底图：1:1 像素拼接（不缩放）
//   9368F59D.was 是 77x72，四角 16x16（红心 + 圆角）原样贴，
//   上下横带 / 左右竖带 / 中间块都用「原尺寸平铺」把气泡撑到目标宽高。
//   这样金色虚线、红心的像素永远和素材一模一样，只有重复次数变化。
//   （用九宫拉伸的话，中段会被插值放大 5 倍以上，看着就是"被缩放"）
static void TileGmBg(SDL_Renderer* r, SDL_Texture* tex, int srcW, int srcH,
                     int bx, int by, int w, int h)
{
    const int B = 16;                                   // 四角边长
    const int cw = srcW - B * 2;                        // 中段源宽（77-32=45）
    const int ch = srcH - B * 2;                        // 中段源高（72-32=40）
    if (cw <= 0 || ch <= 0) return;

    SDL_Rect oldClip;
    SDL_RenderGetClipRect(r, &oldClip);
    const bool hadClip = SDL_RenderIsClipEnabled(r) == SDL_TRUE;

    // 把一个源矩形按原尺寸平铺进 dst 区域（超出部分靠裁剪矩形切掉）
    auto tile = [&](int sx, int sy, int sw, int sh, int dx, int dy, int dw, int dh)
    {
        if (sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) return;
        SDL_Rect clip = { dx, dy, dw, dh };
        SDL_RenderSetClipRect(r, &clip);
        for (int y = dy; y < dy + dh; y += sh)
            for (int x = dx; x < dx + dw; x += sw)
            {
                SDL_Rect src = { sx, sy, sw, sh };
                SDL_Rect dst = { x, y, sw, sh };
                SDL_RenderCopy(r, tex, &src, &dst);
            }
    };

    // 四角
    auto blob = [&](int sx, int sy, int dx, int dy)
    {
        SDL_Rect src = { sx, sy, B, B };
        SDL_Rect dst = { dx, dy, B, B };
        SDL_RenderCopy(r, tex, &src, &dst);
    };
    blob(0, 0, bx, by);                                  // 左上（红心）
    blob(srcW - B, 0, bx + w - B, by);                   // 右上
    blob(0, srcH - B, bx, by + h - B);                   // 左下
    blob(srcW - B, srcH - B, bx + w - B, by + h - B);    // 右下（红心）

    // 上/下横带、左/右竖带、中间块
    tile(B, 0, cw, B, bx + B, by, w - B * 2, B);
    tile(B, srcH - B, cw, B, bx + B, by + h - B, w - B * 2, B);
    tile(0, B, B, ch, bx, by + B, B, h - B * 2);
    tile(srcW - B, B, B, ch, bx + w - B, by + B, B, h - B * 2);
    tile(B, B, cw, ch, bx + B, by + B, w - B * 2, h - B * 2);

    if (hadClip) SDL_RenderSetClipRect(r, &oldClip);
    else         SDL_RenderSetClipRect(r, nullptr);
}

// ＧＭ 频道气泡：屏幕固定（水平居中、顶边 Y=20），底图 1:1 平铺；队列只画队首一条
void SpeechBubble::DrawGm(SDL_Renderer* r)
{
    if (gm_.empty()) return;
    LoadGmBg();
    LoadGmAnim();

    GmItem& g = gm_.front();
    if (g.anim < 0 || g.anim >= (int)gmAnims_.size()) {
        StartGmAnim(g);
        if (!gmAnims_.empty()) ApplyGmFrameHook(gmAnims_[g.anim]);
    }
    Was* anim = (g.anim >= 0 && g.anim < (int)gmAnims_.size()) ? gmAnims_[g.anim] : nullptr;
    // 与 lua 头顶聊天.lua:显示() 一致：每帧画之前先 biaoq:更新()（内部时钟），
    // 不依赖外部 Update 调用频率，节奏才不会被渲染节奏带歪。
    if (anim) anim->Update();

    int outW = 800, outH = 600;
    if (SDL_GetRendererOutputSize(r, &outW, &outH) != 0 || outW <= 0) outW = 800;

    const WasFrame* f = gmBg_ ? gmBg_->GetFrame(0) : nullptr;
    SDL_Texture* tex = (f && f->tex) ? f->tex : nullptr;

    const int y = kGmTopY;
    {
        if (g.a <= 0.0f) return;
        // 气泡右移半个「小精灵+空隙」，让 头像+气泡 整体在屏幕水平居中
        int bx = (outW - g.w) / 2 + (kGmFaceW + kGmFaceGap) / 2;
        if (bx < kGmFaceW + kGmFaceGap + 2) bx = kGmFaceW + kGmFaceGap + 2;  // 太长时别把头像顶出屏幕
        const Uint8 a = (Uint8)(g.a < 0 ? 0 : (g.a > 255 ? 255 : g.a));

        if (tex)
        {
            SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
            SDL_SetTextureScaleMode(tex, SDL_ScaleModeNearest);   // 1:1，不要插值
            SDL_SetTextureAlphaMod(tex, a);
            TileGmBg(r, tex, f->width, f->height, bx, y, g.w, g.h);
            SDL_SetTextureAlphaMod(tex, 255);
        }

        // 气泡左侧的小精灵：1:1 原像素，站在 9368F59D.was 左边（不压底图、不压文字）
        //   定位交给 Was 的逐帧 key（Anchor::FrameKey，与 lua 动画:显示 一致）：
        //   这里只给一个固定锚点，帧宽 56/57/58 怎么变都由各自 key 还原，不会再左右蹭。
        if (anim && anim->GetFrame(0))
        {
            const WasFrame* kf = anim->GetFrame(0);
            static const int ddx = [] { const char* e = getenv("GDXY2_GMANIM_DX"); return e ? atoi(e) : 0; }();
            static const int ddy = [] { const char* e = getenv("GDXY2_GMANIM_DY"); return e ? atoi(e) : 0; }();
            const int left = bx - kGmFaceGap - kf->width + ddx;                 // 贴图左边（帧0口径）
            const int top  = y + (g.h - kGmFaceH) / 2 + kGmFaceDrop + ddy;      // 贴图上边
            anim->RenderEx(r, left + kf->keyX, top + kf->keyY, 1.0f, a);
        }

        if (g.rt)
        {
            g.rt->SetAlpha((int)a);
            g.rt->Draw(r, bx + (g.w - g.tw) / 2, y + g.ty);
        }
    }
}

void SpeechBubble::Draw(SDL_Renderer* r, int camX, int camY)
{
    if (!r) return;

    DrawGm(r);      // ＧＭ 顶部气泡：屏幕坐标，与地图无关，先画在地图气泡下层

    if (!bg_) bg_ = Image::CreateFromFile(ResDataPath("ui/hhk.png").c_str());
    SDL_Texture* bgTex = bg_ ? bg_->AcquireTexture(r) : nullptr;

    for (auto& kv : list_)
    {
        const long long key = kv.first;
        auto& list = kv.second;
        if (list.empty()) continue;

        auto fit = feet_.find(key);
        if (fit == feet_.end()) continue;

        const int feetX = fit->second.x - camX;         // 与 npc/hero 的 sx 同一套
        const int feetY = fit->second.y - camY;

        for (auto& b : list)
        {
            if (b.a <= 0.0f) continue;

            const int w  = b.w;
            const int h  = b.h;
            const int bx = feetX - w / 2;                             // 置中心(w//2, 0)
            const int by = feetY - b.hgt - (int)std::lround(b.off) - h;  // 底边 = 脚底 - 高度 - 叠放偏移

            Uint8 a = (Uint8)(b.a < 0 ? 0 : (b.a > 255 ? 255 : b.a));

            if (bgTex)
            {
                SDL_SetTextureBlendMode(bgTex, SDL_BLENDMODE_BLEND);
                SDL_SetTextureAlphaMod(bgTex, a);
                UiDraw::NineSlice(r, bgTex, bg_->GetWidth(), bg_->GetHeight(),
                                  bx, by, w, h, 5);          // 资源.lua: ui/hhk.png p1..p4 = 5
                SDL_SetTextureAlphaMod(bgTex, 255);
            }

            if (b.rt)
            {
                b.rt->SetAlpha((int)a);
                b.rt->Draw(r, bx + 5, by + 5);                    // 文本 置中心((w-10)//2, -5)
            }
        }
    }
}
