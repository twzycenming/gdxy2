// ============================================================================
//  SceneAni.cpp -- 详见 include/map/SceneAni.hpp 头注释
// ============================================================================
#include "map/SceneAni.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_set>

#include "core/utils.hpp"
#include "res/AnimRate.h"
#include "res/DdsDecode.h"
#include "res/NpkReader.h"

namespace SceneAni
{
namespace
{
// plist 没有任何帧率字段；本作客户端的动画默认帧率是 tcp.lua:97 的 1/8 秒/帧
// （AnimRate::kDefault = 125ms，旧地图 mapani 特效用的也是它）。之前这里按 cocos 默认
// 1/12 秒走，比客户端快 50%，看上去就是"缺帧、在跳"。GDXY2_SCENEANI_FPS 可覆盖。
float g_frameSeconds = AnimRate::kDefault / 1000.0f;
bool  g_fpsInit = false;
// 图集纹理上限：512×512 RGBA ≈ 1MB/张，256 张 ≈ 256MB
constexpr int   kMaxAtlas = 256;
// 每帧最多新建的纹理数（把首次进图的解码开销摊到若干帧，避免一帧卡死）
constexpr int   kNewPerFrame = 8;
// rotated 帧的还原角度（TexturePacker 顺时针 90° 存入 → 逆时针转回来）
constexpr double kRotateDeg = -90.0;
// 本作 plist 的 rotated 是可信的：标 rotated 的帧在图集里横向存放，实际占 (h,w) 而不是
// (w,h)。必须先把 src 宽高对调再 -90° 画回来。GDXY2_SCENEANI_ROT=0 可关掉旋转做对照。
bool g_doRotate = true;
bool g_rotInit = false;

const std::string kAniPrefix = "res2d\\resource\\ani\\";
static const bool g_keyDbg = []() { const char* v = getenv("GDXY2_SCENEANI_KEYDBG"); return v && *v && *v != '0'; }();
NpkSet g_packs;
bool g_packsInit = false;
bool g_packsOk = false;

// base 名（不含目录、不含扩展名）→ 包内 "组\名"（不含扩展名）
std::unordered_map<std::string, std::vector<std::string>> g_byBase;
bool g_indexBuilt = false;

// base 名 → 包内完整 ruc 名。ruc 里存的是这个资源的"参考点"（key_info）：
//   "pu_bu_09_pu_tuo_1548": [ [0, 21, 10, 28, 81, 21, 10] ]
//   = [帧号, keyX, keyY, 源宽, 源高, 同keyX, 同keyY]
// 表里的 (x,y) 摆的是这个参考点，不是图中心 —— 按中心画会整体偏半个图高。
std::unordered_map<std::string, std::string> g_rucByBase;

// 取路径最后一段（"shui/pu_bu/xxx" → "xxx"）
std::string BaseName(const std::string& p)
{
    const size_t s = p.find_last_of("/\\");
    return (s == std::string::npos) ? p : p.substr(s + 1);
}

// 资源名尾部的 4 位地图号："pu_bu_03_hua_guo_shan_1913" → 1913，"xxx_2032_" → 2032
// 语义：该资源首次出处的图号，不代表本图；同名资源会被多张图共用。
int PathMapSuffix(const std::string& path)
{
    size_t e = path.size();
    while (e > 0 && (path[e - 1] == '_' )) --e;
    size_t b = e;
    while (b > 0 && path[b - 1] >= '0' && path[b - 1] <= '9') --b;
    if (e - b != 4) return 0;
    if (b == 0 || path[b - 1] != '_') return 0;
    return (path[b] - '0') * 1000 + (path[b + 1] - '0') * 100
         + (path[b + 2] - '0') * 10 + (path[b + 3] - '0');
}

// 从 ruc 文本里取第一组 key，成功 true
bool ParseRucKey(const std::vector<uint8_t>& buf, int& kx, int& ky)
{
    const std::string s(buf.begin(), buf.end());
    if (s.find("key_info") == std::string::npos) return false;
    std::vector<int> nums;
    int v = 0; bool inNum = false; bool neg = false;
    for (size_t i = 0; i < s.size(); ++i)
    {
        const char c = s[i];
        if (c >= '0' && c <= '9') { v = v * 10 + (c - '0'); inNum = true; }
        else if (c == '-' && !inNum) { neg = true; }
        else if (inNum) { nums.push_back(neg ? -v : v); v = 0; inNum = false; neg = false; }
    }
    if (inNum) nums.push_back(neg ? -v : v);
    if (nums.size() < 7) return false;
    kx = nums[1];
    ky = nums[2];
    return true;
}

bool EnsurePacks()
{
    if (g_packsInit) return g_packsOk;
    g_packsInit = true;
    const std::string a = ResAssetsPath("data/npk/resource.npk");
    const std::string b = ResAssetsPath("data/npk/resource_1.npk");
    g_packsOk = g_packs.Open(a, b);
    Log("[SCENEANI] npk: %s %s | %s %s | 包数 %d\n",
        a.c_str(), g_packs.PackCount() >= 1 ? "OK" : "FAIL",
        b.c_str(), g_packs.PackCount() >= 2 ? "OK" : "FAIL",
        g_packs.PackCount());
    return g_packsOk;
}

void BuildIndex()
{
    if (g_indexBuilt) return;
    g_indexBuilt = true;
    if (!EnsurePacks()) return;

    std::vector<std::string> plists;
    g_packs.NamesMatching(kAniPrefix, ".plist", plists);

    g_byBase.reserve(plists.size() * 2);
    for (size_t i = 0; i < plists.size(); ++i)
    {
        const std::string& n = plists[i];
        if (n.size() <= kAniPrefix.size() + 6) continue;
        const std::string key = n.substr(kAniPrefix.size(), n.size() - kAniPrefix.size() - 6);
        const size_t slash = key.rfind('\\');
        const std::string base = (slash == std::string::npos) ? key : key.substr(slash + 1);
        g_byBase[base].push_back(key);
    }
    Log("[SCENEANI] 图集索引：plist %u 个，base 名 %u 种\n",
        (unsigned)plists.size(), (unsigned)g_byBase.size());

    // 参考点配置（.ruc）：名字不带图集的变体后缀（plist 是 xxx0.plist，ruc 是 xxx.ruc）
    std::vector<std::string> rucs;
    g_packs.NamesMatching(kAniPrefix, ".ruc", rucs);
    for (size_t i = 0; i < rucs.size(); ++i)
    {
        const std::string& n = rucs[i];
        if (n.size() <= kAniPrefix.size() + 4) continue;
        const std::string key = n.substr(kAniPrefix.size(), n.size() - kAniPrefix.size() - 4);
        const size_t slash = key.rfind('\\');
        const std::string base = (slash == std::string::npos) ? key : key.substr(slash + 1);
        g_rucByBase[base] = n;
    }
    Log("[SCENEANI] 参考点索引：ruc %u 个，base 名 %u 种\n",
        (unsigned)rucs.size(), (unsigned)g_rucByBase.size());
}

// 逻辑名 → 包内 "组\名"（不含扩展名）；成功返回 true
bool ResolveAtlas(const std::string& path, std::string& out)
{
    BuildIndex();

    // 逻辑名的最后一段是资源名，前面全都是目录（如 "shui/pu_bu/xxx" → 目录 shui\pu_bu）
    const size_t slash = path.rfind('/');
    const std::string base  = (slash == std::string::npos) ? path : path.substr(slash + 1);
    std::string dir = (slash == std::string::npos) ? std::string() : path.substr(0, slash);
    for (size_t i = 0; i < dir.size(); ++i) if (dir[i] == '/') dir[i] = '\\';
    const std::string grp = dir.empty() ? std::string() :
                            (dir.find('\\') == std::string::npos ? dir : dir.substr(0, dir.find('\\')));

    std::string tries[3];
    tries[0] = base;
    tries[1] = base + "0";
    tries[2] = base + "_0";

    std::vector<std::string> cand;

    // 第一优先：完整目录前缀（shui\pu_bu\…），避免同名资源跨子目录误配
    if (dir.find('\\') != std::string::npos)
    {
        const std::string pre = dir + "\\";
        for (int t = 0; t < 3; ++t)
        {
            auto it = g_byBase.find(tries[t]);
            if (it == g_byBase.end()) continue;
            for (size_t k = 0; k < it->second.size(); ++k)
                if (it->second[k].compare(0, pre.size(), pre) == 0)
                    cand.push_back(it->second[k]);
        }
    }
    // 第二优先：只用一级目录（资源可能被放在同组其它子目录下）
    if (cand.empty() && !grp.empty())
    {
        const std::string pre = grp + "\\";
        for (int t = 0; t < 3; ++t)
        {
            auto it = g_byBase.find(tries[t]);
            if (it == g_byBase.end()) continue;
            for (size_t k = 0; k < it->second.size(); ++k)
                if (it->second[k].compare(0, pre.size(), pre) == 0)
                    cand.push_back(it->second[k]);
        }
    }
    // 第三优先：不限目录（地图专属目录如 xin_chang_an_cheng\other 之外的兜底）
    if (cand.empty())
    {
        for (int t = 0; t < 3; ++t)
        {
            auto it = g_byBase.find(tries[t]);
            if (it == g_byBase.end()) continue;
            for (size_t k = 0; k < it->second.size(); ++k)
                cand.push_back(it->second[k]);
        }
    }
    if (cand.empty()) return false;

    // 先排除夜景 / 低画质
    std::vector<std::string> day;
    for (size_t i = 0; i < cand.size(); ++i)
    {
        const std::string bn = cand[i].substr(cand[i].rfind('\\') + 1);
        if (bn.find("night") == std::string::npos && bn.find("_low") == std::string::npos)
            day.push_back(cand[i]);
    }
    if (!day.empty()) cand.swap(day);

    // 同义多件时取最短名（变体后缀最少，通常是主版本）
    size_t best = 0;
    for (size_t i = 1; i < cand.size(); ++i)
        if (cand[i].size() < cand[best].size()) best = i;

    out.swap(cand[best]);
    return true;
}
}   // namespace

Layer::~Layer() { Clear(); }

void Layer::Clear()
{
    for (auto& kv : atlases_)
        if (kv.second.tex) SDL_DestroyTexture(kv.second.tex);
    atlases_.clear();
    insts_.clear();
    sel_ = -1;
    calib_ = false;
    hits_.clear();
    origX_.clear();
    origY_.clear();
    missing_ = 0;
    pending_ = 0;
    filtered_ = 0;
    time_ = 0.0f;
    mapId_ = -1;
    dataFile_.clear();
}

namespace
{
// 这个 bin 里有没有这张图的记录（只扫 mapId，不解析路径）
bool FileHasMap(const char* rel, int mapId)
{
    std::vector<uint8_t> buf = ReadFile(ResAssetsPath(rel).c_str());
    if (buf.size() < 8 || memcmp(buf.data(), "SAI1", 4) != 0) return false;
    const uint32_t n = *(const uint32_t*)(buf.data() + 4);
    size_t p = 8;
    for (uint32_t i = 0; i < n; ++i)
    {
        if (p + 29 > buf.size()) break;
        const uint32_t mid = *(const uint32_t*)(buf.data() + p); p += 4;
        p += 8;      // y, x
        p += 16;     // key
        const uint8_t plen = buf[p]; ++p;
        if (p + plen > buf.size()) break;
        if ((int)mid == mapId) return true;
        p += plen;
    }
    return false;
}
}   // namespace

bool Layer::Load(SDL_Renderer* renderer, int mapId)
{
    Clear();    if (!renderer || mapId <= 0) return false;
    // 对照实验开关：GDXY2_SCENEANI_OFF=1 时不加载装饰层（用来拍"纯背景"做 diff）
    if (const char* off = getenv("GDXY2_SCENEANI_OFF")) { if (*off && *off != '0') return false; }
    if (!EnsurePacks()) return false;

    // v3：只取"基础表"（data_<地图号>.nxs / old_data_ / scene_ / architecture__data_），
    // 排除 data_<地图号>_te_shu_te_xiao、_huadeng_、_zhounianq、_2026spring 这类
    // 活动/子场景专用的覆盖表 —— 那些坐标是在别的场景坐标系里，混进来就会"别的地图/周年庆
    // 才有的特效"落到本图上。v2（含特殊表）留作回退对照。
    // 默认：全量表（scene_ani_v3_full493.bin，493 条 / 去重后 413 实例），
    // 坐标与 1464_493条_字节码真值.csv 的 x(像素)/y(像素) 完全同源。
    // GDXY2_SCENEANI_BASE=1 时改为只加载 27 条"坐标写全"的基线表，仅作对照。
    std::string rel = "data/npk/scene_ani_v3_full493.bin";
    {
        static const int kBase = [] {
            const char* v = getenv("GDXY2_SCENEANI_BASE"); return (v && *v && *v != '0') ? 1 : 0; }();
        if (kBase) rel = "data/npk/scene_ani_v3.bin";
    }
    // full493 只含 1464。其它地图（F12 地图跳转下来验证用）改读全量表 scene_ani_all.bin，
    // 里面是 script.npk 导出的全部 239 张新格式地图、8212 条装饰。
    if (!FileHasMap(rel.c_str(), mapId) && FileHasMap("data/npk/scene_ani_all.bin", mapId))
        rel = "data/npk/scene_ani_all.bin";
    std::vector<uint8_t> buf = ReadFile(ResAssetsPath(rel.c_str()).c_str());
    if (buf.size() < 8 || memcmp(buf.data(), "SAI1", 4) != 0)
    {
        rel = "data/npk/scene_ani_v2.bin";
        buf = ReadFile(ResAssetsPath(rel.c_str()).c_str());
    }
    if (buf.size() < 8 || memcmp(buf.data(), "SAI1", 4) != 0)
    {
        rel = "data/npk/scene_ani_default.bin";   // 回退
        buf = ReadFile(ResAssetsPath(rel.c_str()).c_str());
    }
    dataFile_ = rel;
    if (buf.size() < 8 || memcmp(buf.data(), "SAI1", 4) != 0)
    {
        Log("[SCENEANI] %s 读取失败或头不是 SAI1（%u 字节）\n", rel.c_str(), (unsigned)buf.size());
        return false;
    }

    const uint32_t count = *(const uint32_t*)(buf.data() + 4);
    size_t p = 8;
    uint32_t total = 0;
    std::unordered_map<std::string, std::string> resCache;   // 逻辑名 → 包内 "组\名"
    std::unordered_set<std::string> seen;                    // 实际资源 + 坐标 去重
    int seq = 0;                                             // 通过过滤的实例序号（1 起，与核对表同序）

    // 真·原值基线：同目录的 .orig（第一次标定前留的纯原件）按"资源名 + 第几次出现"对齐。
    // bin 一旦写入标定值，就不能再拿 bin 自己当原值，否则累计偏移会越算越小。
    std::unordered_map<std::string, std::vector<std::pair<int, int>>> baseMap;
    {
        std::string baseRel = rel + ".orig";     // 备份文件名是 xxx.bin.orig（patch_cal.py 生成）
        std::vector<uint8_t> bbuf = ReadFile(ResAssetsPath(baseRel.c_str()).c_str());
        if (bbuf.size() > 8 && memcmp(bbuf.data(), "SAI1", 4) == 0)
        {
            const uint32_t bn = *(const uint32_t*)(bbuf.data() + 4);
            size_t q = 8;
            for (uint32_t i = 0; i < bn; ++i)
            {
                if (q + 29 > bbuf.size()) break;
                const uint32_t bmid = *(const uint32_t*)(bbuf.data() + q); q += 4;
                const int32_t  by   = *(const int32_t*)(bbuf.data() + q); q += 4;
                const int32_t  bx   = *(const int32_t*)(bbuf.data() + q); q += 4;
                q += 16;
                const uint8_t blen = bbuf[q]; ++q;
                if (q + blen > bbuf.size()) break;
                if (blen == 0) continue;
                const std::string bpath((const char*)bbuf.data() + q, blen);
                q += blen;
                if ((int)bmid != mapId) continue;
                baseMap[bpath].push_back(std::make_pair((int)by, (int)bx));
            }
            Log("[SCENEANI] 原值基线 %s：%u 个资源名\n", baseRel.c_str(), (unsigned)baseMap.size());
        }
    }
    std::unordered_map<std::string, size_t> baseUsed;   // 每个资源名已经用到第几个

    for (uint32_t i = 0; i < count; ++i)
    {
        if (p + 4 + 4 + 4 + 16 + 1 > buf.size()) break;
        const uint32_t mid = *(const uint32_t*)(buf.data() + p); p += 4;
        const int32_t  y   = *(const int32_t*)(buf.data() + p); p += 4;
        const int32_t  x   = *(const int32_t*)(buf.data() + p); p += 4;
        p += 16;                                   // key[16]（资源标识，当前未用）
        const uint8_t plen = buf[p]; ++p;
        if (p + plen > buf.size()) break;
        if (plen == 0) continue;
        const std::string path((const char*)buf.data() + p, plen);
        p += plen;

        ++total;
        if ((int)mid != mapId) continue;

        // ── 只显示本图原生资源（默认关） ──────────────────────────────
        // GDXY2_SCENEANI_NATIVE=1  只留原生（无 _<图号> 后缀，或后缀就是本图）
        // GDXY2_SCENEANI_NATIVE=2  反过来，只留"外来资源"，用来对照
        // GDXY2_SCENEANI_SKIPSUF="2032,1320"  额外按图号黑名单屏蔽
        const int suf = PathMapSuffix(path);
        {
            static const int  kNativeOnly = [] {
                const char* v = getenv("GDXY2_SCENEANI_NATIVE"); return (v && *v) ? atoi(v) : 0; }();
            static std::vector<int> kSkip = [] {
                std::vector<int> o;
                const char* v = getenv("GDXY2_SCENEANI_SKIPSUF");
                if (!v) return o;
                const std::string s = v; size_t p = 0;
                while (p <= s.size())
                {
                    const size_t c = s.find_first_of(",;", p);
                    const std::string t = s.substr(p, c == std::string::npos ? std::string::npos : c - p);
                    if (!t.empty()) o.push_back(atoi(t.c_str()));
                    if (c == std::string::npos) break;
                    p = c + 1;
                }
                return o;
            }();
            const bool foreign = (suf != 0 && suf != (int)mapId);
            if (kNativeOnly == 1 && foreign) { ++filtered_; continue; }
            if (kNativeOnly == 2 && !foreign) { ++filtered_; continue; }
            bool skipped = false;
            for (size_t si = 0; si < kSkip.size(); ++si)
                if (suf == kSkip[si]) { skipped = true; break; }
            if (skipped) { ++filtered_; continue; }
        }
        const int myNo = ++seq;          // 编号在这里定，后面的去重/缺资源不会让它错位

        std::string real;
        auto rc = resCache.find(path);
        if (rc != resCache.end())
        {
            real = rc->second;
        }
        else
        {
            if (ResolveAtlas(path, real)) resCache[path] = real;
            else { resCache[path] = std::string(); ++missing_;
                   Log("[SCENEANI] 未解析: %s (%d,%d)\n", path.c_str(), (int)y, (int)x); continue; }
        }
        if (real.empty()) continue;

        // 同一坐标 + 同一实际资源只画一次（防止不同活动变体叠在同一处）
        char kb[512];
        snprintf(kb, sizeof(kb), "%s|%d|%d", real.c_str(), (int)x, (int)y);
        if (!seen.insert(std::string(kb)).second) continue;

        Instance in;
        in.y = (int)y;
        in.x = (int)x;
        in.path = real;
        in.logic = path;
        in.no = myNo;
        in.rec = (int)i;      // 所在 bin 记录下标（Alt+S 落表按它回写）
        // 相位默认 0：一片瀑布是由几十条 28px 竖条拼起来的，各条必须同相才像"水在流"；
        // 给每条随机相位会让整片水像噪点一样闪（用户反馈的"所有特效都在闪、像缺帧"）。
        // GDXY2_SCENEANI_PHASE=1 才按坐标哈希错开（原版 randomframe 字段还没解出来）。
        static const bool kRandomPhase = [] {
            const char* v = getenv("GDXY2_SCENEANI_PHASE");
            return v && *v && *v != '0';
        }();
        in.phase = 0;
        if (kRandomPhase)
        {
            unsigned h = (unsigned)(x * 73856093) ^ (unsigned)(y * 19349663);
            for (size_t ci = 0; ci < real.size(); ++ci) h = h * 131u + (unsigned char)real[ci];
            in.phase = (unsigned char)(h % 48u);
        }
        insts_.push_back(in);
    }

    // 调试注入：GDXY2_SCENEANI_EXTRA="y,x,资源/路径"（分号分隔多条），用来标定锚点/坐标口径
    if (const char* ex = getenv("GDXY2_SCENEANI_EXTRA"))
    {
        std::string all = ex;
        size_t pos = 0;
        while (pos < all.size())
        {
            size_t sem = all.find(';', pos);
            std::string item = all.substr(pos, sem == std::string::npos ? std::string::npos : sem - pos);
            pos = (sem == std::string::npos) ? all.size() : sem + 1;
            int ey = 0, exx = 0, off = 0;
            if (sscanf(item.c_str(), "%d,%d,%n", &ey, &exx, &off) >= 2 && off > 0)
            {
                Instance in;
                in.y = ey; in.x = exx;
                in.path = item.substr(off);
                in.logic = in.path;
                in.phase = 0;
                insts_.push_back(in);
                Log("[SCENEANI] 注入调试实例 (%d,%d) %s\n", ey, exx, in.path.c_str());
            }
        }
    }

    // y 升序 = 正确的遮挡顺序（后排先画）
    std::sort(insts_.begin(), insts_.end(),
              [](const Instance& a, const Instance& b) { return a.y < b.y; });

    // 原值基线只在"这个资源名在本图里唯一"时才套用：同名多条（一片水波/一串灯笼）
    // 靠"第几次出现"对不齐（去重、缺资源都会让序号错位），错的原值比没有原值更容易误导。
    {
        std::unordered_map<std::string, int> cnt;
        for (const Instance& in : insts_) ++cnt[in.logic];
        int matched = 0;
        for (Instance& in : insts_)
        {
            auto b = baseMap.find(in.logic);
            if (b == baseMap.end() || b->second.size() != 1 || cnt[in.logic] != 1) continue;
            in.baseY = b->second[0].first;
            in.baseX = b->second[0].second;
            in.hasBase = true;
            ++matched;
        }
        if (!baseMap.empty())
            Log("[SCENEANI] 原值基线匹配 %d 条（同名多条的不套用）\n", matched);
    }

    // 原始坐标快照：优先用 .orig 里的"真·原值"，没有才退回当前值
    origX_.resize(insts_.size());
    origY_.resize(insts_.size());
    for (size_t i = 0; i < insts_.size(); ++i)
    {
        origX_[i] = insts_[i].hasBase ? insts_[i].baseX : insts_[i].x;
        origY_[i] = insts_[i].hasBase ? insts_[i].baseY : insts_[i].y;
    }
    sel_ = -1;

    mapId_ = mapId;
    // 对齐口径 / 调试标记（每次进图重读，方便不重编就切模式）
    anchorY_ = 0;
    if (const char* a = getenv("GDXY2_SCENEANI_ANCHOR"))
    {
        const std::string s = a;
        if (s == "center" || s == "0")      anchorY_ = 0;
        else if (s == "bottom" || s == "1") anchorY_ = 1;
        else if (s == "top" || s == "2")    anchorY_ = 2;
    }
    mark_ = false;
    if (const char* m = getenv("GDXY2_SCENEANI_MARK")) mark_ = (*m && *m != '0');
    // GDXY2_SCENEANI_INDEX=1 进图就打开编号白框（截图核对用；平时用 F12 GM 面板「地图特效调试」复选框）
    if (const char* v = getenv("GDXY2_SCENEANI_INDEX")) indexOverlay_ = (*v && *v != '0');
    Log("[SCENEANI] 地图 %d 装饰实例 %u 条（表内共 %u 条，过滤 %d 条）%s\n",
        mapId, (unsigned)insts_.size(), (unsigned)total, filtered_,
        insts_.empty() ? "—— 该图无新格式装饰" : "");
    return !insts_.empty();
}

// 5x7 点阵数字（只用 0-9，避免依赖字体文件）
static const unsigned char kDigit[10][7] = {
    {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, // 0
    {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}, // 1
    {0x0E,0x11,0x01,0x02,0x04,0x08,0x1F}, // 2
    {0x1F,0x02,0x04,0x02,0x01,0x11,0x0E}, // 3
    {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, // 4
    {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E}, // 5
    {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, // 6
    {0x1F,0x01,0x02,0x04,0x08,0x08,0x08}, // 7
    {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, // 8
    {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C}, // 9
};

// 黑底白字，sc=2 时每个数字 10x14
static void DrawIndexNum(SDL_Renderer* r, int px, int py, int value, int sc)
{
    char buf[16];
    const int L = snprintf(buf, sizeof(buf), "%d", value);
    if (L <= 0) return;
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(r, 0, 0, 0, 180);
    SDL_Rect bg = { px - 2, py - 2, L * 6 * sc + 2, 7 * sc + 4 };
    SDL_RenderFillRect(r, &bg);
    SDL_SetRenderDrawColor(r, 255, 255, 255, 255);
    for (int i = 0; i < L; ++i)
    {
        const int d = buf[i] - '0';
        if (d < 0 || d > 9) continue;
        const int ox = px + i * 6 * sc;
        for (int row = 0; row < 7; ++row)
        {
            const unsigned char bits = kDigit[d][row];
            for (int col = 0; col < 5; ++col)
            {
                if (!(bits & (1 << (4 - col)))) continue;
                SDL_Rect q = { ox + col * sc, py + row * sc, sc, sc };
                SDL_RenderFillRect(r, &q);
            }
        }
    }
    SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_NONE);
}

void Layer::ToggleIndexOverlay()
{
    indexOverlay_ = !indexOverlay_;
    Log("[SCENEANI] 编号白框 = %s（当前 %u 条）\n",
        indexOverlay_ ? "ON" : "OFF", (unsigned)insts_.size());
}

void Layer::Update(float dt)
{
    if (dt > 0.0f) time_ += dt;
}

SceneAni::Layer::AtlasTex* Layer::GetAtlas(SDL_Renderer* renderer, const std::string& path,
                                           const std::string& logicalPath)
{
    auto it = atlases_.find(path);
    if (it != atlases_.end())
        return it->second.failed ? nullptr : &it->second;

    if ((int)atlases_.size() >= kMaxAtlas || pending_ >= kNewPerFrame)
        return nullptr;          // 本帧配额用完，下一帧再建

    AtlasTex& a = atlases_[path];
    ++pending_;

    // path 已是包内 "组\名"（Load 时已解析过）
    std::vector<uint8_t> dds, plist;
    if (!g_packs.Get(kAniPrefix + path + ".dds", dds) || !g_packs.Get(kAniPrefix + path + ".plist", plist))
    {
        a.failed = true;
        ++missing_;
        Log("[SCENEANI] 资源缺失: %s\n", (kAniPrefix + path).c_str());
        return nullptr;
    }

    const std::string xml((const char*)plist.data(), plist.size());
    if (!::Atlas::Parse(xml, a.frames))
    {
        a.failed = true;
        ++missing_;
        Log("[SCENEANI] plist 解析失败: %s\n", path.c_str());
        return nullptr;
    }

    // 整个动画的统一源画布尺寸（取各帧 sourceSize 的最大值）。逐帧 sourceSize 会因裁剪
    // 差 1~4px，用它算锚点等于让图逐帧平移，蝴蝶/花草/鱼群这类每帧大小不同的图就会抖。
    for (const auto& fr : a.frames)
    {
        if (fr.srcW > a.baseW) a.baseW = fr.srcW;
        if (fr.srcH > a.baseH) a.baseH = fr.srcH;
    }
    if (a.baseW <= 0) a.baseW = a.frames[0].dispW;
    if (a.baseH <= 0) a.baseH = a.frames[0].dispH;

    // 参考点：表里的 (x,y) 摆的是资源的"参考点"，不是图中心。
    //   优先 <逻辑名>.ruc 的 key_info，没有 ruc 再退 <组\名>.key
    //   （.key 内容就一行 "0,kx,ky,srcW,srcH,kx,ky"，和 ruc 里那条数组同构）。
    //   招牌/幡布这类资源只有 .key、没有 .ruc，之前漏了它就只能按中心摆，整体偏几十像素。
    a.keys.assign(a.frames.size(), KeyPt{});
    static const bool kUseKey = []() {
        const char* v = getenv("GDXY2_SCENEANI_KEY");
        return !(v && *v == '0');           // GDXY2_SCENEANI_KEY=0 关掉参考点，退回 anchorY_ 口径（对照实验用）
    }();
    if (kUseKey)
    {
        const std::string lb = BaseName(logicalPath);
        int kx = 0, ky = 0;
        bool got = false;

        auto rit = g_rucByBase.find(lb);
        if (rit != g_rucByBase.end())
        {
            std::vector<uint8_t> ruc;
            if (g_packs.Get(rit->second, ruc)) got = ParseRucKey(ruc, kx, ky);
        }
        if (!got)
        {
            // path 是 plist 名去掉扩展名，末尾还带着图集变体号（…bu_pi_yi0），
            // 而 .key 是按基础名存的（…bu_pi_yi.key），所以要把末尾数字剥掉再试。
            std::vector<uint8_t> key;
            bool have = false;
            std::string kp = path;
            for (int t = 0; t < 3; ++t)
            {
                if (g_packs.Get(kAniPrefix + kp + ".key", key)) { have = true; break; }
                if (!kp.empty() && kp.back() >= '0' && kp.back() <= '9') kp.pop_back();
                else break;
            }
            if (have && !key.empty())
            {
                const std::string s((const char*)key.data(), key.size());
                int n0 = 0, n3 = 0, n4 = 0;
                if (sscanf(s.c_str(), "%d,%d,%d,%d,%d", &n0, &kx, &ky, &n3, &n4) >= 3) got = true;
            }
            if (g_keyDbg) Log("[SCENEANI] key %s -> have=%d text='%s' got=%d kx=%d ky=%d\n",
                              kp.c_str(), (int)have, have ? std::string((const char*)key.data(), key.size()).c_str() : "", (int)got, kx, ky);
        }
        if (got)
        {
            for (size_t i = 0; i < a.keys.size(); ++i) { a.keys[i].x = kx; a.keys[i].y = ky; a.keys[i].valid = true; }
        }
    }

    a.tex = Dds::CreateTextureFromDds(renderer, dds.data(), dds.size());
    if (!a.tex)
    {
        a.failed = true;
        ++missing_;
        Log("[SCENEANI] dds 解码失败: %s\n", path.c_str());
        return nullptr;
    }
    return &a;
}

// 每帧一次：重置帧内状态（原来写在 Draw 开头；拆成逐条画之后仍需每帧只跑一次）
void Layer::BeginFrame(SDL_Renderer* renderer, int viewX, int viewY)
{
    pending_ = 0;                       // 每帧重置新建配额
    lastViewX_ = viewX; lastViewY_ = viewY;
    hits_.clear();                      // 本帧可点击的实例框（微调模式下用鼠标点选）
    int scrW = 0, scrH = 0;
    if (renderer && SDL_GetRendererOutputSize(renderer, &scrW, &scrH) == 0 && scrW > 0 && scrH > 0)
    {
        scrW_ = scrW; scrH_ = scrH;
    }
    if (!g_rotInit)
    {
        g_rotInit = true;
        if (const char* r = getenv("GDXY2_SCENEANI_ROT")) g_doRotate = (*r && *r != '0');
    }
}

// 微调模式：整屏描一圈品红边（一眼确认"现在是不是微调状态"），放在所有世界层画完之后
void Layer::DrawCalibBorder(SDL_Renderer* renderer)
{
    if (!renderer || !calib_ || scrW_ <= 0 || scrH_ <= 0) return;
    SDL_SetRenderDrawColor(renderer, 255, 0, 255, 255);
    for (int k = 0; k < 2; ++k)
    {
        SDL_Rect edge = { k, k, scrW_ - k * 2, scrH_ - k * 2 };
        SDL_RenderDrawRect(renderer, &edge);
    }
}

void Layer::Draw(SDL_Renderer* renderer, int viewX, int viewY)
{
    if (!renderer || insts_.empty()) return;
    BeginFrame(renderer, viewX, viewY);
    if (scrW_ <= 0 || scrH_ <= 0) return;

    for (int i = 0; i < (int)insts_.size(); ++i) DrawOne(renderer, i, viewX, viewY);

    DrawCalibBorder(renderer);
}

// 只画第 idx 条实例：main 的 Y 排序列表按坐标逐条调用（调用前本帧已跑过 BeginFrame）
void Layer::DrawOne(SDL_Renderer* renderer, int idx, int viewX, int viewY)
{
    if (!renderer || idx < 0 || idx >= (int)insts_.size()) return;
    const int scrW = scrW_, scrH = scrH_;
    if (scrW <= 0 || scrH <= 0) return;

    const int margin = 128;

    // 只看某一类资源（GDXY2_SCENEANI_ONLY=zhao_pai），其余不画，方便单个实例对位
    static const std::string kOnly = [] {
        const char* v = getenv("GDXY2_SCENEANI_ONLY");
        return v ? std::string(v) : std::string();
    }();

    {
        const int i = idx;
        const Instance& in = insts_[idx];
        if (!kOnly.empty() && in.path.find(kOnly) == std::string::npos && in.logic.find(kOnly) == std::string::npos) return;
        // 有地图尺寸就裁掉图外点（数据里 1464 有 51/452 点 y>=3300，属脏值或天空层）
        if (mapW_ > 0 && mapH_ > 0)
        {
            if (in.x < 0 || in.x >= mapW_ || in.y < 0 || in.y >= mapH_) return;
        }
        const int sx = in.x - viewX;
        const int sy = in.y - viewY;
        static const bool kDump = [] { const char* v = getenv("GDXY2_SCENEANI_DUMP"); return v && *v && *v != '0'; }();
        if (kDump)
            Log("[SCENEANI] 候选 no=%d y=%d x=%d -> sx=%d sy=%d view=%d,%d map=%dx%d\n",
                in.no, in.y, in.x, sx, sy, viewX, viewY, mapW_, mapH_);
        if (sx < -margin || sx > scrW + margin) return;
        if (sy < -margin || sy > scrH + margin) return;

        AtlasTex* a = GetAtlas(renderer, in.path, in.logic);
        if (!a || a->frames.empty()) return;
        if (kDump)
            Log("[SCENEANI] 实际绘制 no=%d %s 帧=%u\n", in.no, in.path.c_str(), (unsigned)a->frames.size());
        if (!g_fpsInit)
        {
            g_fpsInit = true;
            if (const char* fp = getenv("GDXY2_SCENEANI_FPS"))
            {
                const float v = (float)atof(fp);
                if (v > 0.5f && v < 60.0f) g_frameSeconds = 1.0f / v;
            }
        }

        const int frameIdx = (int)(time_ / g_frameSeconds);
        // 加本实例的固定偏移：不同实例不同步，避免整片水花一起闪（原版靠 randomframe/speed 错开）
        const size_t fi = ((size_t)frameIdx + in.phase) % a->frames.size();
        const ::Atlas::Frame& f = a->frames[fi];

        // cocos 口径（TexturePacker format 2）：
        //   plist 的 offset 不是"帧在源图里的左上角"，它是**从源图中心指向裁剪后内容中心的向量，
        //   y 轴朝上**。所以帧内容在源图里的位置是：
        //       x_from_left = (srcW - dispW)/2 + offX
        //       y_from_top  = (srcH - dispH)/2 - offY
        //   用 deng_long(23x55,帧21x49,offset(0,3)) 的 sourceColorRect{{1,0},{21,49}} 可验证：
        //   x=(23-21)/2+0=1 ✓、y=(55-49)/2-3=0 ✓；yu_qun_02(216x215,72x53,offset(-2,-27))
        //   → x=70 ✓、y=108 ✓。以前直接 top+offY，凡是裁剪过的帧都会整体偏，灯笼这类
        //   几乎满画布的帧才看不出问题（这正是不裁剪的资源看起来对、其余全错位的原因）。
        const int srcW = a->baseW > 0 ? a->baseW : (f.srcW > 0 ? f.srcW : f.dispW);
        const int srcH = a->baseH > 0 ? a->baseH : (f.srcH > 0 ? f.srcH : f.dispH);
        int topX = sx - srcW / 2;                 // 源图左上角（屏幕）
        int topY;
        if (anchorY_ == 1)      topY = sy - srcH; // 底边对齐
        else if (anchorY_ == 2) topY = sy;        // 顶边对齐
        else                    topY = sy - srcH / 2;

        // 有 .ruc 参考点时，改用它：源图左上角 = 实例坐标 - key
        if (fi < a->keys.size() && a->keys[fi].valid)
        {
            topX = sx - a->keys[fi].x;
            topY = sy - a->keys[fi].y;
        }

        SDL_Rect dst;
        dst.x = topX + (srcW - f.dispW) / 2 + f.offX;
        dst.y = topY + (srcH - f.dispH) / 2 - f.offY;
        dst.w = f.dispW;
        dst.h = f.dispH;

        if (f.rotated && g_doRotate)
        {
            // Atlas::Parse 里已经把 rotated 帧的 src 换成 h×w（图集里横着存）。
            // SDL_RenderCopyEx 绕 dst 中心旋转，且 dst 是旋转前的贴图框；这里按"这一帧
            // 内容在源画布里的中心"摆，逐帧 dispW/dispH 变化也不会让图平移。
            SDL_Rect rd;
            rd.w = f.dispH;
            rd.h = f.dispW;
            rd.x = topX + (srcW - f.dispW) / 2 + f.offX + (f.dispW - f.dispH) / 2;
            rd.y = topY + (srcH - f.dispH) / 2 - f.offY + (f.dispH - f.dispW) / 2;
            SDL_RenderCopyEx(renderer, a->tex, &f.src, &rd, kRotateDeg, nullptr, SDL_FLIP_NONE);
        }
        else
            SDL_RenderCopy(renderer, a->tex, &f.src, &dst);

        // 供鼠标点选：本帧所有画出来的实例框（微调模式下点哪条选哪条）
        hits_.push_back(Hit{ (int)i, dst });

        if (indexOverlay_)
        {
            // 白色双线框（外扩 1px 再画一圈，保证压在亮背景上也看得见）+ 左上角编号
            SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
            SDL_Rect box = dst;
            for (int k = 0; k < 2; ++k)
            {
                SDL_RenderDrawRect(renderer, &box);
                box.x -= 1; box.y -= 1; box.w += 2; box.h += 2;
            }
            if (in.no > 0) DrawIndexNum(renderer, dst.x + 2, dst.y + 2, in.no, 2);
        }

        if (mark_)
        {
            // 锚点十字（红）+ 源图矩形（青）+ 帧矩形（绿）
            SDL_SetRenderDrawColor(renderer, 255, 0, 0, 255);
            SDL_RenderDrawLine(renderer, sx - 6, sy, sx + 6, sy);
            SDL_RenderDrawLine(renderer, sx, sy - 6, sx, sy + 6);
            SDL_SetRenderDrawColor(renderer, 0, 255, 255, 255);
            SDL_Rect sbox = { topX, topY, srcW, srcH };
            SDL_RenderDrawRect(renderer, &sbox);
            SDL_SetRenderDrawColor(renderer, 0, 255, 0, 255);
            SDL_Rect box = dst;
            for (int k = 0; k < 2; ++k) {
                SDL_RenderDrawRect(renderer, &box);
                box.x += 1; box.y += 1; box.w -= 2; box.h -= 2;
            }
        }

        // 微调模式：选中的那条画品红双框 + 锚点十字，其余不动
        if (calib_ && (int)i == sel_)
        {
            SDL_SetRenderDrawColor(renderer, 255, 0, 255, 255);
            SDL_Rect b = dst;
            for (int k = 0; k < 2; ++k)
            {
                SDL_RenderDrawRect(renderer, &b);
                b.x -= 1; b.y -= 1; b.w += 2; b.h += 2;
            }
            SDL_SetRenderDrawColor(renderer, 255, 0, 255, 255);
            SDL_RenderDrawLine(renderer, sx - 8, sy, sx + 8, sy);
            SDL_RenderDrawLine(renderer, sx, sy - 8, sx, sy + 8);
            DrawIndexNum(renderer, sx + 10, sy - 14, in.no, 2);
        }
    }
}

// ── 微调模式 ─────────────────────────────────────────────────────────────────
namespace
{
// 只统计"当前会画出来"的实例：与 Draw 里的 ONLY / 地图边界过滤保持一致
bool CalibVisible(const Instance& in, const char* only, int mapW, int mapH)
{
    if (only && *only && in.path.find(only) == std::string::npos &&
        in.logic.find(only) == std::string::npos) return false;
    if (mapW > 0 && mapH > 0 && (in.x < 0 || in.x >= mapW || in.y < 0 || in.y >= mapH)) return false;
    return true;
}
}

void Layer::SetCalib(bool on)
{
    if (calib_ == on) return;
    calib_ = on;
    if (!on)
    {
        Log("[SCENEANI-CAL] 地图特效编辑 OFF\n");
        return;
    }
    // 开启时默认选中「屏幕上看得见、且离屏幕中心最近」的那条实例：
    // 一开就能看到品红框；之后由鼠标左键点选切换、按住拖动
    const char* only = getenv("GDXY2_SCENEANI_ONLY");
    const int cx = lastViewX_ + scrW_ / 2;
    const int cy = lastViewY_ + scrH_ / 2;
    bool keep = (sel_ >= 0 && sel_ < (int)insts_.size() &&
                 CalibVisible(insts_[sel_], only, mapW_, mapH_));
    if (keep)
    {
        const int sx = insts_[sel_].x - lastViewX_;
        const int sy = insts_[sel_].y - lastViewY_;
        keep = (sx >= -64 && sx <= scrW_ + 64 && sy >= -64 && sy <= scrH_ + 64);
    }
    if (!keep)
    {
        sel_ = -1;
        long best = -1;
        for (size_t i = 0; i < insts_.size(); ++i)
        {
            if (!CalibVisible(insts_[i], only, mapW_, mapH_)) continue;
            const int sx = insts_[i].x - lastViewX_;
            const int sy = insts_[i].y - lastViewY_;
            if (sx < -64 || sx > scrW_ + 64 || sy < -64 || sy > scrH_ + 64) continue;
            const long dx = insts_[i].x - cx, dy = insts_[i].y - cy;
            const long d = dx * dx + dy * dy;
            if (best < 0 || d < best) { best = d; sel_ = (int)i; }
        }
    }
    if (sel_ >= 0)
        Log("[SCENEANI-CAL] 地图特效编辑 ON  选中 no=%d x=%d y=%d %s（左键点选/按住拖动；右键取消；Alt+S 保存到配置表）\n",
            insts_[sel_].no, insts_[sel_].x, insts_[sel_].y, insts_[sel_].logic.c_str());
    else
        Log("[SCENEANI-CAL] 地图特效编辑 ON  当前屏幕没有可编辑实例（检查是否有装饰表 / GDXY2_SCENEANI_ONLY）\n");
}

bool Layer::PickAt(int sx, int sy)
{
    int best = -1;
    long bestArea = -1;
    for (const Hit& h : hits_)
    {
        if (sx < h.r.x || sx >= h.r.x + h.r.w) continue;
        if (sy < h.r.y || sy >= h.r.y + h.r.h) continue;
        const long area = (long)h.r.w * h.r.h;
        if (best < 0 || area < bestArea) { best = h.idx; bestArea = area; }
    }
    if (best < 0)
    {
        Log("[SCENEANI-CAL] 点选未命中 (%d,%d)，本帧可点实例 %u 条\n", sx, sy, (unsigned)hits_.size());
        return false;
    }
    sel_ = best;
    return true;
}

std::string Layer::SelStatus() const
{
    if (sel_ < 0 || sel_ >= (int)insts_.size()) return "no=-- x=-- y=--";
    const Instance& in = insts_[sel_];
    const int ox = (sel_ < (int)origX_.size()) ? origX_[sel_] : in.x;
    const int oy = (sel_ < (int)origY_.size()) ? origY_[sel_] : in.y;
    char buf[512];
    snprintf(buf, sizeof buf, "%s  no=%d  x=%d y=%d  dx=%+d dy=%+d",
             in.logic.c_str(), in.no, in.x, in.y, in.x - ox, in.y - oy);
    return buf;
}

void Layer::MoveSelectedTo(int x, int y)
{
    if (sel_ < 0 || sel_ >= (int)insts_.size()) return;
    insts_[sel_].x = x;
    insts_[sel_].y = y;
}

// Alt+S 落表：把选中实例的 (x, y) 写回它来源的 scene_ani_*.bin 配置表原文件（只改那条记录的 8 字节坐标）。
//   · 用 Instance::rec（Load 时记下的 bin 记录下标）定位，并校验地图号 + 资源名与载入时一致；
//   · 先写 <文件>.tmp 再替换，写失败不动原文件；
//   · 写成功后本会话的基线同步成新值（后续 dx/dy 从新值重新累计）。
bool Layer::SaveCalib(std::string* err)
{
    if (sel_ < 0 || sel_ >= (int)insts_.size()) { if (err) *err = "没有选中装饰特效"; return false; }
    Instance& in = insts_[sel_];
    if (in.rec < 0) { if (err) *err = "调试注入的实例不在配置表里，无法保存"; return false; }
    if (dataFile_.empty()) { if (err) *err = "没有已加载的装饰配置表"; return false; }
    const std::string path = ResAssetsPath(dataFile_.c_str());

    std::vector<uint8_t> buf;
    {
        FILE* f = fopen(path.c_str(), "rb");
        if (!f) { if (err) *err = "打开配置表失败: " + dataFile_; return false; }
        fseek(f, 0, SEEK_END);
        long sz = ftell(f);
        fseek(f, 0, SEEK_SET);
        if (sz <= 8) { fclose(f); if (err) *err = "配置表为空或损坏: " + dataFile_; return false; }
        buf.resize((size_t)sz);
        const size_t got = fread(buf.data(), 1, (size_t)sz, f);
        fclose(f);
        if (got != (size_t)sz) { if (err) *err = "读取配置表不完整: " + dataFile_; return false; }
    }
    if (memcmp(buf.data(), "SAI1", 4) != 0) { if (err) *err = "配置表头不是 SAI1: " + dataFile_; return false; }
    const uint32_t count = *(const uint32_t*)(buf.data() + 4);
    if ((uint32_t)in.rec >= count) { if (err) *err = "记录下标越界"; return false; }

    size_t p = 8;
    for (uint32_t i = 0; i < count; ++i)
    {
        if (p + 4 + 4 + 4 + 16 + 1 > buf.size()) { if (err) *err = "配置表记录截断"; return false; }
        const size_t recOff = p;
        const uint32_t mid = *(const uint32_t*)(buf.data() + p); p += 4;
        p += 8;                                  // y, x
        p += 16;                                 // key[16]
        const uint8_t plen = buf[p]; ++p;
        if (p + plen > buf.size()) { if (err) *err = "配置表路径截断"; return false; }
        if ((int)i == in.rec)
        {
            const std::string pth((const char*)buf.data() + p, plen);
            if ((int)mid != mapId_ || pth != in.logic)
            {
                if (err) *err = "配置表记录与载入时不一致（地图号或资源名对不上），未写入";
                return false;
            }
            const int32_t ny = (int32_t)in.y;
            const int32_t nx = (int32_t)in.x;
            memcpy(buf.data() + recOff + 4, &ny, 4);
            memcpy(buf.data() + recOff + 8, &nx, 4);
            const std::string tmp = path + ".tmp";
            FILE* wf = fopen(tmp.c_str(), "wb");
            if (!wf) { if (err) *err = "写临时文件失败: " + tmp; return false; }
            const size_t put = fwrite(buf.data(), 1, buf.size(), wf);
            const bool ok = (put == buf.size()) && (fflush(wf) == 0) && !ferror(wf);
            fclose(wf);
            if (!ok) { remove(tmp.c_str()); if (err) *err = "写入临时文件失败"; return false; }
            remove(path.c_str());
            if (rename(tmp.c_str(), path.c_str()) != 0)
            {
                remove(tmp.c_str());
                if (err) *err = "替换配置表失败（文件可能被占用）: " + dataFile_;
                return false;
            }
            if (sel_ < (int)origX_.size()) origX_[sel_] = in.x;
            if (sel_ < (int)origY_.size()) origY_[sel_] = in.y;
            in.baseX = in.x; in.baseY = in.y; in.hasBase = true;
            Log("[SCENEANI-CAL] 落表 %s：地图%d 记录#%d no=%d %s -> x=%d y=%d\n",
                dataFile_.c_str(), mapId_, in.rec, in.no, in.logic.c_str(), in.x, in.y);
            return true;
        }
        p += plen;
    }
    if (err) *err = "配置表里找不到记录下标 " + std::to_string(in.rec);
    return false;
}
// ── 给 F12 面板用的离线索引（只读 bin，不依赖当前进入的地图）────────────────
namespace
{
// 扫一遍装饰表，回调每条记录（mapId, y, x, 逻辑名）
template <typename Fn>
void ForEachRecord(const char* rel, Fn&& fn)
{
    std::vector<uint8_t> buf = ReadFile(ResAssetsPath(rel).c_str());
    if (buf.size() < 8 || memcmp(buf.data(), "SAI1", 4) != 0) return;
    const uint32_t count = *(const uint32_t*)(buf.data() + 4);
    size_t p = 8;
    for (uint32_t i = 0; i < count; ++i)
    {
        if (p + 29 > buf.size()) break;
        const uint32_t mid = *(const uint32_t*)(buf.data() + p); p += 4;
        const int32_t  y   = *(const int32_t*)(buf.data() + p); p += 4;
        const int32_t  x   = *(const int32_t*)(buf.data() + p); p += 4;
        p += 16;
        const uint8_t plen = buf[p]; ++p;
        if (p + plen > buf.size()) break;
        if (plen) fn((int)mid, (int)y, (int)x, std::string((const char*)buf.data() + p, plen));
        p += plen;
    }
}
}

void ListMaps(std::vector<std::pair<int, int>>& out)
{
    out.clear();
    std::unordered_map<int, int> cnt;
    int total = 0;
    ForEachRecord("data/npk/scene_ani_all.bin",
                  [&](int mid, int, int, const std::string&) { ++cnt[mid]; ++total; });

    // 1464 用的是手工校过坐标的 full493 表，条数以它为准（覆盖全量表里的 134 条）
    int n493 = 0, mid493 = 0;
    ForEachRecord("data/npk/scene_ani_v3_full493.bin",
                  [&](int mid, int, int, const std::string&) { ++n493; mid493 = mid; });
    if (n493 > 0 && mid493 > 0) cnt[mid493] = n493;

    Log("[SCENEANI] ListMaps：全量表 %d 条 / %u 张图（%d 用校过坐标的 %d 条）\n",
        total, (unsigned)cnt.size(), mid493, n493);
    for (const auto& kv : cnt) out.push_back(kv);
    std::sort(out.begin(), out.end(),
              [](const std::pair<int, int>& a, const std::pair<int, int>& b) { return a.first < b.first; });
}

bool FirstInstance(int mapId, int* px, int* py, std::string* name)
{
    bool found = false;
    // 先查 1464 的校过坐标表，再查全量表
    const char* files[2] = { "data/npk/scene_ani_v3_full493.bin",
                             "data/npk/scene_ani_all.bin" };
    for (int fi = 0; fi < 2 && !found; ++fi)
    {
        ForEachRecord(files[fi], [&](int mid, int y, int x, const std::string& path) {
            if (found || mid != mapId) return;
            if (px) *px = x;
            if (py) *py = y;
            if (name) *name = path;
            found = true;
        });
    }
    return found;
}
}   // namespace SceneAni