#include "war/BattleLayout.h"
#include "core/MapUtil.hpp"   // LerpPoint
#include "ui/MobileSafeArea.hpp"
#include <cmath>
#include <cstdlib>            // std::getenv（GDXY2_BATTLELAYOUT_MOBILE 自检钩子）

// C1 拆分：原 main.cpp 第 3482~3550 行逐字搬出。
// 布局表是「窗口半宽」档位（320 / 400 / 512 / 683），运行时取最近两档插值。
//
// ★ 2026-12-15 改为「公式生成」：原来每档 20 个坐标全是硬编码固定值，而实际数据是有规律的 ——
//   四档分辨率 × 四个排（敌人物 / 敌召唤 / 我人物 / 我召唤）全部满足：
//     · 同一排的 5 格严格共线、等距；
//     · 沿线【从上到下】的站位号恒为 4 → 2 → 1 → 3 → 5（四档、四排全都一致）；
//   所以每排只需要「最高那一格(k=0) + 每往下一格的步长(dx,dy)」两个数据，5 格现算。
//   20 个硬编码坐标 → 每档 4 条线 × (起点, 步长)。
//
//   800x600 档原来有 4 个点不在这条线上（就是"个别站位无法用公式代替"的根源），已按公式修正：
//     · 敌·人物 pos15 (100,500) → (82,500)：末段水平步长 -27 应为 -45；
//     · 敌·召唤 pos19 (362,170) → (362,160)、pos20 (200,520) → (182,520)：首段竖直步长 80 应为 90；
//     · 我·人物 / 我·召唤 的 pos4 与 pos5 两条记录整条写反（y 顺序成了 5,2,1,3,4）→ 换回来。
//   640x480 / 1024x768 / 1366x768 三档本来就共线，数值一字未动（±1px 取整除外）。

namespace {

// 一条「排」：k=0 是最高一格（站位 4），k 每 +1 往下走一格，k=4 是最低一格（站位 5）
struct Row
{
    float x, y;      // k=0 那一格
    float dx, dy;    // 每往下一格的步长（dx<0 往左、dy>0 往下）
};

struct Tier
{
    float w2;        // 窗口半宽档位
    float designH;   // 这一档是按多高的窗口量出来的（480 / 600 / 768）—— 高度不一致时按比例压 y
    Row   enemyPerson;   // 敌方 11..15
    Row   enemySummon;   // 敌方 16..20
    Row   allyPerson;    // 我方 1..5
    Row   allySummon;    // 我方 6..10
};

static const Tier kTiers[] = {
    // 640x480（半宽 320）：四排同一个步长 (-25,75)
    { 320.0f, 480.0f,
      { 195.0f, 110.0f, -25.0f,  75.0f },
      { 275.0f, 120.0f, -25.0f,  75.0f },
      { 535.0f, 130.0f, -25.0f,  75.0f },
      { 455.0f, 110.0f, -25.0f,  75.0f } },
    // 800x600（半宽 400）
    { 400.0f, 600.0f,
      { 262.0f, 140.0f, -45.0f,  90.0f },
      { 362.0f, 160.0f, -45.0f,  90.0f },
      { 712.0f, 220.0f, -45.5f,  75.0f },
      { 612.0f, 180.0f, -45.5f,  75.0f } },
    // 1024x768（半宽 512）
    { 512.0f, 768.0f,
      { 315.0f, 180.0f, -35.0f, 100.0f },
      { 425.0f, 210.0f, -35.0f, 100.0f },
      { 865.0f, 260.0f, -35.0f, 100.0f },
      { 765.0f, 230.0f, -35.0f, 100.0f } },
    // 1366x768（半宽 683）
    { 683.0f, 768.0f,
      { 415.0f, 180.0f, -35.0f, 100.0f },
      { 525.0f, 210.0f, -35.0f, 100.0f },
      { 965.0f, 260.0f, -35.0f, 100.0f },
      { 865.0f, 230.0f, -35.0f, 100.0f } },
};
constexpr int kTierCount = (int)(sizeof(kTiers) / sizeof(kTiers[0]));

// 沿线【从上到下】的站位号（1 基）—— 四档 × 四排共用的唯一顺序
static const int kSlotOrder[5] = { 4, 2, 1, 3, 5 };

static SDL_Point RowPoint(const Row& r, int k)
{
    return SDL_Point{ (int)std::lround(r.x + r.dx * (float)k),
                      (int)std::lround(r.y + r.dy * (float)k) };
}

static Row LerpRow(const Row& a, const Row& b, float t)
{
    return Row{ a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t,
                a.dx + (b.dx - a.dx) * t, a.dy + (b.dy - a.dy) * t };
}

// 把一档的 4 条线铺成 20 个站位坐标
static void FillRows(const Tier& t, BattleLayout& out)
{
    for (int k = 0; k < 5; ++k)
    {
        const int s = kSlotOrder[k] - 1;                  // 0..4
        out.enemy[s]     = RowPoint(t.enemyPerson, k);     // 11..15
        out.enemy[5 + s] = RowPoint(t.enemySummon, k);     // 16..20
        out.ally[s]      = RowPoint(t.allyPerson,  k);     // 1..5
        out.ally[5 + s]  = RowPoint(t.allySummon,  k);     // 6..10
    }
}

static Tier ScaleTier(Tier t, float s)
{
    Row* rows[4] = { &t.enemyPerson, &t.enemySummon, &t.allyPerson, &t.allySummon };
    for (int i = 0; i < 4; ++i) {
        rows[i]->x  *= s; rows[i]->y  *= s;
        rows[i]->dx *= s; rows[i]->dy *= s;
    }
    t.designH *= s;
    return t;
}

// 高度贴合：档位只按「窗口宽度」选，所以 1024x600 这种宽屏会命中 1024x768 那一档，
//   最深的一格 y=660 直接被屏幕切掉。这里再按 实际高/这一档的设计高 把 30 个 y 等比压一下
//   （4:3 的 640x480 / 800x600 / 1024x768 与 1366x768 比例恰好=1，数值一个都不变）。
static void FitHeight(int screenH, float designH, BattleLayout& out)
{
    if (screenH <= 0 || designH <= 0.0f) return;
    const float sy = (float)screenH / designH;
    if (sy > 0.999f && sy < 1.001f) return;
    for (int i = 0; i < 15; ++i) {
        out.enemy[i].y = (int)std::lround((float)out.enemy[i].y * sy);
        out.ally[i].y  = (int)std::lround((float)out.ally[i].y  * sy);
    }
}
}  // namespace

// lua 战斗\位置.lua:
//   t[5] = t[4] + (40,-30)  —— 我方孩子 21..25，跟 1..5 同序
//   t[6] = t[1] + (-40,-30)，但取的是 t[1] 的 [3,2,4,5,1] 序
//   屏幕 800×600 时上面的 40 / 30 就是像素；其他宽度按 screenW/800 等比。
static void FillChildAnchors(BattleLayout& out, int screenW)
{
    const float s = (screenW > 0) ? (screenW / 800.0f) : 1.0f;
    const int dx = (int)std::lround(40.0f * s);
    const int dy = (int)std::lround(30.0f * s);
    for (int i = 0; i < 5; ++i) {
        out.ally[10 + i]  = { out.ally[i].x + dx, out.ally[i].y - dy };
    }
    // 26..30 = t[6][3,2,4,5,1]，对应 t[1] 的 0,2,1,3,4 号（t[1] 自身是 3,4,2,5,1 序）
    static const int kEnemyMap[5] = { 0, 2, 1, 3, 4 };
    for (int i = 0; i < 5; ++i) {
        const SDL_Point& b = out.enemy[kEnemyMap[i]];
        out.enemy[10 + i] = { b.x - dx, b.y - dy };
    }
}

void ComputeBattleLayout(int screenW, int screenH, BattleLayout& out)
{
    float w2 = screenW / 2.0f;
    out.scale = w2 / 683.0f;

    // 比最小档还窄：整档等比缩小
    if (w2 <= kTiers[0].w2) {
        const Tier t0 = ScaleTier(kTiers[0], w2 / kTiers[0].w2);
        FillRows(t0, out);
        FillChildAnchors(out, screenW);
        FitHeight(screenH, t0.designH, out);
        return;
    }
    // 比最大档还宽：整档等比放大
    if (w2 >= kTiers[kTierCount - 1].w2) {
        const Tier tN = ScaleTier(kTiers[kTierCount - 1], w2 / kTiers[kTierCount - 1].w2);
        FillRows(tN, out);
        FillChildAnchors(out, screenW);
        FitHeight(screenH, tN.designH, out);
        return;
    }
    // 相邻两档之间：把 4 条线的(起点, 步长)插值，再铺 5 格
    for (int k = 0; k < kTierCount - 1; ++k) {
        if (w2 >= kTiers[k].w2 && w2 <= kTiers[k + 1].w2) {
            const float t = (w2 - kTiers[k].w2) / (kTiers[k + 1].w2 - kTiers[k].w2);
            Tier mix;
            mix.w2          = w2;
            mix.designH     = kTiers[k].designH + (kTiers[k + 1].designH - kTiers[k].designH) * t;
            mix.enemyPerson = LerpRow(kTiers[k].enemyPerson, kTiers[k + 1].enemyPerson, t);
            mix.enemySummon = LerpRow(kTiers[k].enemySummon, kTiers[k + 1].enemySummon, t);
            mix.allyPerson  = LerpRow(kTiers[k].allyPerson,  kTiers[k + 1].allyPerson,  t);
            mix.allySummon  = LerpRow(kTiers[k].allySummon,  kTiers[k + 1].allySummon,  t);
            FillRows(mix, out);
            FillChildAnchors(out, screenW);
            FitHeight(screenH, mix.designH, out);
            return;
        }
    }
}

// ==================== 移动端（iOS / 安卓）：四条斜线现算 ====================
// 2026-12-15 用户要求「站位微调」整体重构，几何 1:1 迁自 无调用资源\站位微调程序.py：
//   一张 1600x300 的参考画布上画四条斜线（敌我各两条），每条线 5 个点 = 一排 5 个站位：
//     0 = 敌方人物 11..15   锚 (185.357508, 255)
//     1 = 敌方召唤兽 16..20 锚 (295.357508, 285)
//     2 = 我方人物 1..5     锚 (1015.357508, 285)
//     3 = 我方召唤兽 6..10  锚 (915.357508, 255)
//   第 5 点固定在锚点上（不动），其余按 STEPS=(2,3,1,4,0) 沿「斜线角度」向上排开，
//   每节长度 = step；左右两组按「中间水平间距 gap」对称靠拢（锚点原始间距 620）。
//   ★ 关键不变量：第 5 点 = 锚点。改角度 / 改节长时锚点一格都不挪，只有 1~4 号位绕它转；
//     会平移锚点的只有 gap（左右两组对称推）和整体偏移 ox/oy —— 和工具的计算完全一致。
//   参考画布「水平居中 + 底边贴屏幕底」，再按 screenW/1600 等比缩放（x/y 同一个 k，
//   所以角度不会被屏幕比例拉变形）。孩子两排工具里没有，沿用 lua 位置.lua 的口径：
//   t[5]=t[4]+(sx,-30) / t[6]=t[1]+(-sx,-30)，这里 sx 取一节的水平分量。
//   PC 不读微调值，仍走上面 4 档采样表。
namespace {
constexpr float kRefW      = 1600.0f;   // 参考画布宽（工具默认画布宽度，已从界面排除）
constexpr float kRefH      = 300.0f;    // 参考画布高（同上）
constexpr float kRefGap    = 620.0f;    // 工具 ORIGINAL_GAP = 915.357508 - 295.357508
constexpr float kChildDy   = -30.0f;    // 孩子排相对自己人物排的竖直偏移（lua 的 -30）
constexpr float kPi        = 3.14159265358979323846f;

// 工具 BASE_BOTTOM：四条线「第 5 点」的锚点（顺序见上面注释）
const SDL_FPoint kRefAnchor[4] = {
    { 185.357508f, 255.0f },
    { 295.357508f, 285.0f },
    { 1015.357508f, 285.0f },
    { 915.357508f, 255.0f },
};
// 工具 STEPS：1..5 号位离第 5 点各有几节
const int kSlotSteps[5] = { 2, 3, 1, 4, 0 };
}  // namespace

BattleLayoutAdj& BattleLayoutAdjust()
{
    static BattleLayoutAdj adj;
    return adj;
}

void ComputeBattleLayoutMobile(int screenW, int screenH, BattleLayout& out)
{
    const BattleLayoutAdj& a = BattleLayoutAdjust();
    if (screenW <= 0 || screenH <= 0) { return; }

    // 位置缩放：参考画布宽 → 屏幕宽（唯一倍率；界面上没有"缩放"控件，和工具一致）
    const float k = (float)screenW / kRefW;

    // 精灵/特效/攻击间距**不跟着缩**：实测单位精灵不吃这个 scale（只影响法术特效大小和
    //   攻击推进距离），跟着缩会让特效比人物小一半。站位用 k，其余保持 1:1 不变。
    out.scale = 1.0f;

    // 一节 = (vx, vy)；Y 轴向下，所以角度向上时 vy 为负
    const float ang = (float)a.angleTenths * 0.1f * kPi / 180.0f;
    const float vx  = (float)a.step * std::cos(ang);
    const float vy  = -(float)a.step * std::sin(ang);

    // 中间水平间距：两组内锚点从 620 收到 gap，各让一半
    const float halfShift = (kRefGap - (float)a.gap) * 0.5f;

    // 参考画布 → 屏幕：(800,300) = 屏幕「水平中心 + 底边」，再按 k 缩放 + 整体偏移
    auto toScreen = [&](float x, float y) -> SDL_Point {
        const float sx = (x - kRefW * 0.5f + (float)a.ox) * k + (float)screenW * 0.5f;
        const float sy = (y - kRefH + (float)a.oy) * k + (float)screenH;
        return SDL_Point{ (int)std::lround(sx), (int)std::lround(sy) };
    };

    SDL_Point line[4][5];
    for (int gi = 0; gi < 4; ++gi)
    {
        // 左两线（敌方）往右让、右两线（我方）往左让 —— 和工具的 half_shift 一致
        const float shift = (gi < 2) ? halfShift : -halfShift;
        // 内部排距：人物排（外侧）固定，召唤兽排（内侧）整体移动。
        //   左侧召唤兽排向右为正、右侧召唤兽排向左为正 —— 同一个值、左右镜像对称。
        const float innerAdj = (gi == 1) ?  (float)a.rowSpacing
                             : (gi == 3) ? -(float)a.rowSpacing : 0.0f;
        const float ax = kRefAnchor[gi].x + shift + innerAdj;
        const float ay = kRefAnchor[gi].y;
        for (int s = 0; s < 5; ++s)
        {
            const int n = kSlotSteps[s];
            line[gi][s] = toScreen(ax + n * vx, ay + n * vy);
        }
    }

    for (int s = 0; s < 5; ++s)
    {
        out.ally[s]      = line[2][s];        // 我方 1..5   人物排
        out.ally[5 + s]  = line[3][s];        // 我方 6..10  召唤兽排
        out.enemy[s]     = line[0][s];        // 敌方 11..15 人物排
        out.enemy[5 + s] = line[1][s];        // 敌方 16..20 召唤兽排
    }

    // 孩子两排：各自人物排整体平移（一起乘 k，角度无关）
    const int cdx = (int)std::lround(vx * k);
    const int cdy = (int)std::lround(kChildDy * k);
    for (int s = 0; s < 5; ++s)
    {
        out.ally[10 + s]  = SDL_Point{ out.ally[s].x + cdx, out.ally[s].y + cdy };
        out.enemy[10 + s] = SDL_Point{ out.enemy[s].x - cdx, out.enemy[s].y + cdy };
    }
}

void ComputeBattleLayoutAuto(int screenW, int screenH, BattleLayout& out)
{
#if defined(GDXY2_ANDROID)   // 移动端（iOS 也定义了它，见 ios/CMakeLists.txt 注释）
    ComputeBattleLayoutMobile(screenW, screenH, out);
#else
    // 自检钩子（默认关，不影响正式 PC 版）：GDXY2_BATTLELAYOUT_MOBILE=1 时 PC 也走
    //   移动端那套「四条斜线」，方便在 Windows 上直接看几何效果，不用真机也能比对。
    static const bool forceMobile = (std::getenv("GDXY2_BATTLELAYOUT_MOBILE") != nullptr);
    if (forceMobile) { ComputeBattleLayoutMobile(screenW, screenH, out); return; }
    (void)screenH;                 // PC 保持原来的 4 档采样表，行为完全不变
    ComputeBattleLayout(screenW, screenH, out);
#endif
}
