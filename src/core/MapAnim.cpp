// ============================================================================
//  MapAnim.cpp -- 地图特效层（详见 include/core/MapAnim.hpp 头注释）
// ============================================================================
#include "core/MapAnim.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "res/AnimFactory.h"
#include "res/AnimRate.h"
#include "res/Was.h"
#include "core/utils.hpp"

namespace MapAnim
{

const char* EffectFile(int type)
{
    // lua MapAnim.lua 常量表，顺序即索引（不是猜的：见资源\直读\tcp.lua 同款口径）
    static const char* kFiles[kTypeCount] = {
        "mapani/cloud.tcp",    // 0 云
        "mapani/water.tcp",    // 1 水面波光
        "mapani/fire.tcp",     // 2 火焰
        "mapani/sea1.tcp",     // 3 海浪 1
        "mapani/sea2.tcp",     // 4 海浪 2
        "mapani/fall1.tcp",    // 5 瀑布 1
        "mapani/fall2.tcp",    // 6 瀑布 2
        "mapani/fall3.tcp",    // 7 瀑布 3
        "mapani/fire1.tcp",    // 8 火焰 2
        "mapani/pool.tcp",     // 9 水潭
    };
    if (type < 0 || type >= kTypeCount) return nullptr;
    return kFiles[type];
}

Layer::~Layer() { Clear(); }

void Layer::Clear()
{
    spots_.clear();
    wasByType_.clear();   // 释放本图特效纹理
    mapId_ = -1;
    dataFile_.clear();
}

bool Layer::Load(SDL_Renderer* renderer, int mapId)
{
    Clear();
    if (!renderer || mapId <= 0) return false;

    char rel[64];
    snprintf(rel, sizeof(rel), "misc/aninfo/%04d.dat", mapId);
    dataFile_ = rel;

    std::string path = ResDataPathGbk(rel);
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) {
        // 该地图没有 aninfo —— lua 同样是 Canvas:ctor 里不建 MapAnim，不算错误
        Log("[MAPANIM] 地图 %d 无特效坐标文件 %s\n", mapId, rel);
        return false;
    }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    std::vector<unsigned char> buf;
    if (n > 0) {
        buf.resize((size_t)n);
        if (fread(buf.data(), 1, (size_t)n, f) != (size_t)n) buf.clear();
    }
    fclose(f);

    if (buf.size() < 4 || buf[0] != 'S' || buf[1] != 'M') {
        Log("[MAPANIM] %s 头不是 'SM'（%u 字节），跳过\n", rel, (unsigned)buf.size());
        return false;
    }
    const unsigned short count = (unsigned short)(buf[2] | (buf[3] << 8));
    if (buf.size() < 4u + (size_t)count * 6u) {
        Log("[MAPANIM] %s 记录数 %u 与文件长度 %u 不符，跳过\n", rel, count, (unsigned)buf.size());
        return false;
    }

    spots_.reserve(count);
    int skipped = 0;
    for (unsigned short i = 0; i < count; ++i) {
        const unsigned char* p = buf.data() + 4 + (size_t)i * 6;
        Spot s;
        s.type = (unsigned char)(p[0] | (p[1] << 8));
        s.x = (short)(p[2] | (p[3] << 8));   // i16：允许负值（探出地图上沿）
        s.y = (short)(p[4] | (p[5] << 8));
        if (!EffectFile(s.type)) { ++skipped; continue; }
        spots_.push_back(s);
    }

    // 每种类型只建一份动画：lua 每条记录各建一个对象，但所有对象都从第 0 帧、
    // 同一 frametime 起步，帧号始终一致，因此共用一份播放状态视觉上等价，
    // 还能把同一种瀑布几十次摆点的显存/解码成本压到一份。
    int used = 0;
    for (auto& s : spots_) {
        if (wasByType_.count(s.type)) continue;
        const char* file = EffectFile(s.type);
        std::string tcp = ResDataPathGbk(file);
        std::unique_ptr<Was> was = Anim::Create(renderer, tcp.c_str());
        if (!was) {
            Log("[MAPANIM] 特效素材加载失败: %s\n", file);
            wasByType_[s.type] = nullptr;    // 记一个空，避免反复重试
            continue;
        }
        was->SetDirection(0);
        was->SetTag(file);
        // lua: __res:getani('mapani/xxx.tcp'):播放(true)，帧率没覆盖过 → tcp.lua:97 的 1/8
        was->SetFrameTime(AnimRate::kDefault);
        // lua: 动画类:显示(x,y) 把坐标喂给帧动画，tcp:取图像 用帧头 key 当中心
        //      （置中心(info.x, info.y)）→ 逐帧 key 锚点
        was->SetAnchor(Was::Anchor::FrameKey);
        was->SetAnchorOffset(0, 0);
        was->SetLoop(true);
        was->Play();
        wasByType_[s.type] = std::move(was);
        ++used;
    }

    mapId_ = mapId;
    Log("[MAPANIM] 地图 %d 特效坐标 %s：记录 %u 条，启用 %u 个特效位（类型 %d 种%s）\n",
        mapId, rel, count, (unsigned)spots_.size(), used,
        skipped ? "，含未知类型已跳过" : "");

    if (getenv("GDXY2_MAPANINFO")) {
        for (auto& kv : wasByType_) {
            if (!kv.second) continue;
            const char* file = EffectFile(kv.first);
            int spots = 0;
            for (auto& s : spots_) if (s.type == kv.first) ++spots;
            Log("[MAPANIM]   type=%d %-16s 帧=%d 方向=%d 帧间隔=%ums 摆点=%d\n",
                kv.first, file, kv.second->GetTotalFrames(), kv.second->GetDirectionCount(),
                (unsigned)kv.second->GetFrameTime(), spots);
        }
        for (auto& s : spots_)
            Log("[MAPANIM]   spot type=%u (%d,%d)\n", (unsigned)s.type, s.x, s.y);
    }
    return !spots_.empty();
}

void Layer::Update(float dt)
{
    for (auto& kv : wasByType_)
        if (kv.second) kv.second->Update(dt);
}

void Layer::Draw(SDL_Renderer* renderer, int viewX, int viewY)
{
    if (!renderer || spots_.empty()) return;
    for (int i = 0; i < (int)spots_.size(); ++i) DrawSpot(renderer, i, viewX, viewY);
}

// 只画第 i 个摆点：main 的 Y 排序渲染列表按坐标逐点调用
void Layer::DrawSpot(SDL_Renderer* renderer, int i, int viewX, int viewY)
{
    if (!renderer || i < 0 || i >= (int)spots_.size()) return;

    int scrW = 0, scrH = 0;
    if (SDL_GetRendererOutputSize(renderer, &scrW, &scrH) != 0 || scrW <= 0 || scrH <= 0) return;

    {
        const Spot& s = spots_[i];
        auto it = wasByType_.find(s.type);
        if (it == wasByType_.end() || !it->second) return;
        Was* was = it->second.get();

        // 视口裁剪：和 lua 一样 nx = vx - intviewportx，再和 vright/vbottom 比较
        const WasFrame* fr = was->GetFrame(was->GetCurrentFrame());
        const int w = fr ? fr->width : was->GetWidth();
        const int h = fr ? fr->height : was->GetHeight();
        const int kx = fr ? fr->keyX : 0;
        const int ky = fr ? fr->keyY : 0;
        const int sx = s.x - viewX;
        const int sy = s.y - viewY;
        const int margin = 64;   // GT 飞行缩放时比原始框略大，留一点余量
        if (sx - kx > scrW + margin || sx - kx + w < -margin) return;
        if (sy - ky > scrH + margin || sy - ky + h < -margin) return;

        was->Render(renderer, sx, sy);
    }
}
}   // namespace MapAnim
