#include "war/BattleLayout.h"
#include "core/MapUtil.hpp"   // LerpPoint
#include "ui/MobileSafeArea.hpp"
#include <cmath>

// C1 拆分：原 main.cpp 第 3482~3550 行逐字搬出。
// 布局表是「窗口半宽」档位（320 / 400 / 512 / 683），运行时取最近两档插值。

namespace {

static const BattleLayout LAY320 = {{
    {145,260},{170,185},{120,335},{195,110},{ 95,410},
    {225,270},{250,195},{200,345},{275,120},{175,420} },{
    {485,280},{510,205},{460,355},{535,130},{435,430},
    {405,260},{430,185},{380,335},{455,110},{355,410} }};

static const BattleLayout LAY400 = {{
    {172,320},{217,230},{127,410},{262,140},{100,500},
    {272,340},{317,250},{227,430},{362,170},{200,520} },{
    {621,370},{666,295},{577,445},{530,520},{712,220},
    {521,330},{566,255},{477,405},{430,480},{612,180} }};

static const BattleLayout LAY512 = {{
    {245,380},{280,280},{210,480},{315,180},{175,580},
    {355,410},{390,310},{320,510},{425,210},{285,610} },{
    {795,460},{830,360},{760,560},{865,260},{725,660},
    {695,430},{730,330},{660,530},{765,230},{625,630} }};

static const BattleLayout LAY683 = {{
    {345,380},{380,280},{310,480},{415,180},{275,580},
    {455,410},{490,310},{420,510},{525,210},{385,610} },{
    {895,460},{930,360},{860,560},{965,260},{825,660},
    {795,430},{830,330},{760,530},{865,230},{725,630} }};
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

void ComputeBattleLayout(int screenW, BattleLayout& out)
{    float w2 = screenW / 2.0f;
    out.scale = w2 / 683.0f;
    struct Anchor { float w2; const BattleLayout* lay; };
    static const Anchor anchors[] = {
        { 320.0f, &LAY320 },
        { 400.0f, &LAY400 },
        { 512.0f, &LAY512 },
        { 683.0f, &LAY683 },
    };
    constexpr int N = 4;
    if (w2 <= anchors[0].w2) {
        float s = w2 / anchors[0].w2;
        for (int i = 0; i < 10; ++i) {
            out.enemy[i] = { (int)(LAY320.enemy[i].x * s), (int)(LAY320.enemy[i].y * s) };
            out.ally [i] = { (int)(LAY320.ally [i].x * s), (int)(LAY320.ally [i].y * s) };
        }
        FillChildAnchors(out, screenW);
        return;
    }
    if (w2 >= anchors[N - 1].w2) {
        float s = w2 / anchors[N - 1].w2;
        for (int i = 0; i < 10; ++i) {
            out.enemy[i] = { (int)(LAY683.enemy[i].x * s), (int)(LAY683.enemy[i].y * s) };
            out.ally [i] = { (int)(LAY683.ally [i].x * s), (int)(LAY683.ally [i].y * s) };
        }
        FillChildAnchors(out, screenW);
        return;
    }
    for (int k = 0; k < N - 1; ++k) {
        if (w2 >= anchors[k].w2 && w2 <= anchors[k + 1].w2) {
            float t = (w2 - anchors[k].w2) / (anchors[k + 1].w2 - anchors[k].w2);
            for (int i = 0; i < 10; ++i) {
                out.enemy[i] = LerpPoint(anchors[k].lay->enemy[i], anchors[k + 1].lay->enemy[i], t);
                out.ally [i] = LerpPoint(anchors[k].lay->ally [i], anchors[k + 1].lay->ally [i], t);
            }
            FillChildAnchors(out, screenW);
            return;
        }
    }
}

// ==================== 移动端（iOS / 安卓）：照 lua 现算 ====================
// lua 战斗\位置.lua：6 排各自的起点（相对屏幕中心，就是 800×600 下的原始像素），
//   每排 5 格，逐格 (+40, -80)；t[5]/t[6] 是双方孩子排，由 t[4]/t[1] 各平移 (40,-30)/(-40,-30)。
namespace {
constexpr int kLuaRowX[6] = { -295, -195, 70, 170, 210, -335 };  // t[1] t[2] t[3] t[4] t[5] t[6]
constexpr int kLuaRowY[6] = {  160,  205, 185, 230, 200,  130 };
constexpr int kLuaStepX  = 40;
constexpr int kLuaStepY  = -80;

SDL_Point LuaSlot(int row, int col)   // col = 0..4
{
    return SDL_Point{ kLuaRowX[row] + col * kLuaStepX,
                      kLuaRowY[row] + col * kLuaStepY };
}
}  // namespace

void ComputeBattleLayoutMobile(int screenW, int screenH, BattleLayout& out)
{
    // 2026-12-13 真机反馈 + 梦幻/大话手游战斗截图核对：官方手游不是 PC lua 的
    //   "固定 80px 大斜步"，而是把人物排/宠物排按屏幕可用高度上下摊开
    //   （排距≈一个精灵高），排内小斜步、列宽均分。旧版线性压缩把两排 interleaved
    //   挤进 178px 窄带（排距仅 ~35）→ 真机太密集。现按行分配：
    //     人物排脚锚点贴带上缘、宠物排贴下缘，孩子排跟在人物排上方一点；
    //     排内斜步 = 带高*6%，列在各自半屏内均分。
    //   精灵仍 1:1（渲染链无缩放钩子），靠排距≥精灵高消除排间重叠。
    //   PC 走 ComputeBattleLayout 采样表，不受影响。
    const int kSpriteH   = 110;  // 站立精灵最大高度（Was::Render 1:1 无缩放）
    const int kTopHud    = 60;   // 战斗左上信息栏 / 右上头像面板高度
    const int kBottomBar = 45;   // 底栏 / 输入框预留
    const int kMenuW     = 100;  // 右侧指令面板 60 + lua 右边距 40
    const int kCenterGap = 60;   // 中线两侧留空（倒计时/特效区）
    const int kPetShift  = 30;   // 宠物排相对人物排向中线收（lua t2=t1+100x 的手游缩减）

    const int x0 = ui::SafeLeft();
    const int x1 = screenW - ui::SafeRight() - kMenuW;
    const int y0 = kTopHud + kSpriteH;
    const int y1 = screenH - kBottomBar;
    const int cx = screenW / 2;

    const float bandH = (float)((y1 > y0) ? (y1 - y0) : 1);
    const float stepY = bandH * 0.06f;          // 排内小斜步（393 高≈11px）
    const float childDy = bandH * 0.16f;        // 孩子排在人物排上方（≈28px）
    out.scale = bandH / 420.0f;

    // 行：0=敌人物 t1 / 1=敌宠 t2 / 2=我宠 t3 / 3=我人物 t4 / 4=我孩子 t5 / 5=敌孩子 t6
    const float ex0 = (float)x0,        ex1 = (float)(cx - kCenterGap);
    const float ax0 = (float)(cx + kCenterGap), ax1 = (float)x1;
    auto put = [&](SDL_Point& dst, int row, int col) {
        const float t = col / 4.0f;
        float x = 0, y = 0;
        switch (row) {
        case 0: x = ex0 + (ex1 - ex0) * t;             y = y0 + (4 - col) * stepY; break;
        case 1: x = ex0 + (ex1 - ex0) * t + kPetShift; y = y1 - col * stepY; break;
        case 2: x = ax0 + (ax1 - ax0) * t - kPetShift; y = y1 - col * stepY; break;
        case 3: x = ax0 + (ax1 - ax0) * t;             y = y0 + (4 - col) * stepY; break;
        case 4: x = ax0 + (ax1 - ax0) * t - 25;        y = y0 + (4 - col) * stepY - childDy; break;
        default:x = ex0 + (ex1 - ex0) * t + 25;        y = y0 + (4 - col) * stepY - childDy; break;
        }
        if (x < x0) x = (float)x0;
        if (x > x1) x = (float)x1;
        dst.x = (int)std::lround(x);
        dst.y = (int)std::lround(y);
    };

    // 我方 1..10 = t[4] 的 3,2,4,1,5 → t[3] 同序（和 lua 的 r 数组一字不差）
    static const int kAllyCol[5] = { 2, 1, 3, 0, 4 };
    // 敌方 11..20 = t[1] 的 3,4,2,5,1 → t[2] 同序
    static const int kEnemyCol[5] = { 2, 3, 1, 4, 0 };
    for (int i = 0; i < 5; ++i) {
        put(out.ally[i],     3, kAllyCol[i]);     // 1..5   英雄/召唤兽
        put(out.ally[5 + i], 2, kAllyCol[i]);     // 6..10  召唤兽
        put(out.enemy[i],    0, kEnemyCol[i]);    // 11..15 敌方人物
        put(out.enemy[5 + i], 1, kEnemyCol[i]);   // 16..20 敌方召唤兽
    }
    // 孩子：我方 21..25 = t[5] 的 3,2,4,1,5；敌方 26..30 = t[6] 的 3,2,4,5,1
    static const int kEnemyChildCol[5] = { 2, 1, 3, 4, 0 };
    for (int i = 0; i < 5; ++i) {
        put(out.ally[10 + i], 4, kAllyCol[i]);
        put(out.enemy[10 + i], 5, kEnemyChildCol[i]);
    }
}

void ComputeBattleLayoutAuto(int screenW, int screenH, BattleLayout& out)
{
#if defined(GDXY2_ANDROID)   // 移动端（iOS 也定义了它，见 ios/CMakeLists.txt 注释）
    ComputeBattleLayoutMobile(screenW, screenH, out);
#else
    (void)screenH;                 // PC 保持原来的 4 档采样表，行为完全不变
    ComputeBattleLayout(screenW, out);
#endif
}
