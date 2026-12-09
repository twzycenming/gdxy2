// ============================================================================
//  Neidan.cpp  --  17 个召唤兽内丹的公式与效果（服务端 skill\内丹\*.lua 移植）
//
//  每个函数头都标了服务端出处，改数值请回原脚本核对，别凭印象调。
// ============================================================================

#include "Neidan.h"

#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <windows.h>     // 只为把 GBK 的内丹名转成 UTF-8（main.cpp 是 GBK 源码）

// ---------------------------------------------------------------------------
//  内丹名统一成 UTF-8 再比较
//  main.cpp 是 GBK 文件，里面的 "万佛朝宗" 编译出来是 GBK 字节；本文件是 UTF-8。
//  不转一下 strcmp 永远不相等（2026-11-12 实测所有内丹参数算成 0 就是这原因）。
// ---------------------------------------------------------------------------
static bool NdIsUtf8(const char* s)
{
    const unsigned char* p = (const unsigned char*)s;
    while (*p) {
        if (*p < 0x80) { ++p; continue; }
        int n = 0;
        if ((*p & 0xE0) == 0xC0)      n = 1;
        else if ((*p & 0xF0) == 0xE0) n = 2;
        else if ((*p & 0xF8) == 0xF0) n = 3;
        else return false;
        ++p;
        for (int i = 0; i < n; ++i) {
            if ((*p & 0xC0) != 0x80) return false;
            ++p;
        }
    }
    return true;
}

static const char* NdNameUtf8(const char* in, char* buf, size_t cap)
{
    if (!in) return "";
    if (NdIsUtf8(in)) return in;

    wchar_t wbuf[128];
    int wn = MultiByteToWideChar(936, 0, in, -1, wbuf, 128);
    if (wn <= 0) return in;
    int un = WideCharToMultiByte(CP_UTF8, 0, wbuf, -1, buf, (int)cap, 0, 0);
    if (un <= 0) return in;
    return buf;
}

// 服务端数值全部走双精度 + floor/ceil，保持和 Lua math.floor/math.ceil 一致
static double NdFloor(double v) { return std::floor(v); }
static double NdCeil(double v)  { return std::ceil(v); }

// 百分比：服务端 math.ceil(x * 10000) / 100
static double NdPctCeil(double v) { return NdCeil(v * 10000.0) / 100.0; }
// 百分比：服务端 math.floor(x * 10000 + 0.5) / 100
static double NdPctRound(double v) { return NdFloor(v * 10000.0 + 0.5) / 100.0; }

// ---------------------------------------------------------------------------
//  初始化.lua:207  内丹系数调整(召唤转生, 内丹转生)
// ---------------------------------------------------------------------------
double NeidanCoef(int summonZs, int ndZs)
{
    const int k = summonZs * ndZs;
    if (k == 1) return 1.04;
    if (k == 4) return 1.071;
    if (k == 6) return 1.073;
    if (k == 9) return 1.09;
    return 1.0;
}

// ---------------------------------------------------------------------------
//  各内丹 取几率/取内丹 的公共骨架（与 Lua 逐字一致）
//    数值 = floor( ( sqrt(等级*内丹等级*0.04)*(1+0.25*内丹转生)
//                   + pow(亲密,1/6)*内丹系数调整*内丹等级/50 ) * 1000 ) * factor
//  亲密：服务端 `if 召唤.是否怪物 and 亲密 == 0 then 亲密 = 5000000`
// ---------------------------------------------------------------------------
static double NdBase(const Unit& u, const NeidanInst& nd, double factor)
{
    double qm = u.intimacy;
    if (qm <= 0) qm = 5000000.0;

    const double L   = u.level;
    const double ndL = (double)nd.level;
    const double zs  = (double)nd.reincarn;

    double v = std::pow(L * ndL * 0.04, 0.5) * (1.0 + 0.25 * zs)
             + (std::pow(qm, 1.0 / 6.0) * NeidanCoef(u.reincarn, nd.reincarn) * ndL) / 50.0;

    return NdFloor(v * 1000.0) * factor;
}

// 借力打力 局部函数 nd_jldl_fjcs（反击次数分段）
static int NdFanJiCount(double jl)
{
    if (jl > 0.56) return 9;
    if (jl > 0.51) return 8;
    if (jl > 0.45) return 7;
    if (jl > 0.39) return 6;
    if (jl > 0.32) return 5;
    if (jl > 0.25) return 4;
    if (jl > 0.17) return 3;
    if (jl > 0.09) return 2;
    return 1;
}

// 梅花三弄 局部函数 nd_mhsn_ljcs（法术连击次数分段；原脚本 0.7 那档照抄）
static int NdLianCount(double m)
{
    if (m > 0.28) return 5;
    if (m > 0.21) return 4;
    if (m > 0.14) return 3;
    if (m > 0.7)  return 2;
    return 1;
}

// ---------------------------------------------------------------------------
//  附法（物理法术）伤害：祝融取火/大海无量/霹雳流星/乘风破浪 共用
//    ndcd = floor(296.1572 + 0.0002364957 * pow(攻击方.最大魔法, 1.57))
// ---------------------------------------------------------------------------
static double NdFuFaDmg(const Unit& u)
{
    return NdFloor(296.1572 + 0.0002364957 * std::pow(u.maxMp, 1.57));
}

// ---------------------------------------------------------------------------
//  主动内丹：分光化影 1210 / 天魔解体 1209 / 小楼夜哭 1212 / 青面獠牙 1211
//    数值 = floor( ( sqrt(等级*内丹等级/div1)*(1+0.25*内丹转生)
//                   + pow(亲密,1/6)*内丹等级/div2 ) * 1000 ) / 1000 + 0.01
//    系数 = min(0.999, 数值)
// ---------------------------------------------------------------------------
static double NdSelfPct(const Unit& u, const NeidanInst& nd, double div1, double div2)
{
    double qm = u.intimacy;
    if (qm <= 0) qm = 5000000.0;

    const double L   = u.level;
    const double ndL = (double)nd.level;
    const double zs  = (double)nd.reincarn;

    double v = std::pow(L * ndL / div1, 0.5) * (1.0 + 0.25 * zs)
             + std::pow(qm, 1.0 / 6.0) * ndL / div2;
    v = NdFloor(v * 1000.0) / 1000.0 + 0.01;
    if (v > 0.999) v = 0.999;
    return NdPctRound(v);
}

static double NdExchangePct(const Unit& u, const NeidanInst& nd, double mul, double div1, double div2)
{
    double qm = u.intimacy;
    if (qm <= 0) qm = 5000000.0;

    const double L   = u.level;
    const double ndL = (double)nd.level;
    const double zs  = (double)nd.reincarn;

    double v = std::pow(L * ndL / div1, 0.5) * (1.0 + 0.25 * zs)
             + std::pow(qm, 1.0 / 6.0) * ndL / div2;
    v = NdFloor(v * 1000.0) / 1000.0 + 0.01;

    double ex;
    if (mul < -0.1) ex = v * 0.3;                      // 小楼夜哭：换蓝 = 数值*0.3
    else if (mul < 0) ex = v * 0.7;                    // 青面獠牙：换血 = 数值*0.7
    else ex = NdFloor(v * (L * L * 0.15 / (u.maxMp + 0.01) + 0.2) * 1000.0) / 1000.0;
    return NdPctRound(ex);
}

// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
//  内丹特效 BUFF id：服务端 每个内丹脚本末尾
//      local _bid = { ... }             -- 4 个，按 内丹转生 0~3
//      function 法术:切换内丹BUFF(召唤) BUFF.id = _bid[self.转生 + 1]; 召唤:添加BUFF(BUFF)
//  BUFF 名称统一 "内丹特效"，BUFF添加前 会 self:删除() 掉上一个，所以一只召唤兽
//  同一时刻只显示一个特效 —— 这里返回"该内丹对应的 id"，多个内丹由调用方取最后一个。
// ---------------------------------------------------------------------------
int NeidanFxId(const char* nm, int reincarn)
{
    if (!nm) return 0;
    int k = reincarn;
    if (k < 0) k = 0;
    if (k > 3) k = 3;

    static const int kA[4] = { 1301, 1302, 1303, 1314 };   // 红颜白发/开天辟地/梅花三弄/万佛朝宗
    static const int kB[4] = { 1304, 1305, 1306, 1315 };   // 借力打力/隔山打牛/暗渡陈仓/浩然正气/凌波微步
    static const int kC[4] = { 1307, 1308, 1309, 1316 };   // 祝融取火/大海无量/霹雳流星/乘风破浪
    static const int kD[4] = { 1310, 1311, 1312, 1317 };   // 天魔解体/分光化影/青面獠牙/小楼夜哭

    // A 组：仙法/物理增伤类
    if (std::strcmp(nm, "万佛朝宗") == 0 || std::strcmp(nm, "开天辟地") == 0 ||
        std::strcmp(nm, "红颜白发") == 0 || std::strcmp(nm, "梅花三弄") == 0)
        return kA[k];
    // B 组：物理命中/反击/隔山类
    if (std::strcmp(nm, "借力打力") == 0 || std::strcmp(nm, "隔山打牛") == 0 ||
        std::strcmp(nm, "暗渡陈仓") == 0 || std::strcmp(nm, "凌波微步") == 0 ||
        std::strcmp(nm, "浩然正气") == 0)
        return kB[k];
    // C 组：附法（物理法术）四件套
    if (std::strcmp(nm, "祝融取火") == 0 || std::strcmp(nm, "大海无量") == 0 ||
        std::strcmp(nm, "霹雳流星") == 0 || std::strcmp(nm, "乘风破浪") == 0)
        return kC[k];
    // D 组：主动内丹
    if (std::strcmp(nm, "天魔解体") == 0 || std::strcmp(nm, "分光化影") == 0 ||
        std::strcmp(nm, "青面獠牙") == 0 || std::strcmp(nm, "小楼夜哭") == 0)
        return kD[k];
    return 0;
}

int NeidanFxList(const Unit& u, int* out, int cap)
{
    if (!out || cap <= 0) return 0;
    int n = 0;
    for (size_t i = 0; i < u.neidan.size() && n < cap; ++i)
    {
        const NeidanInst& nd = u.neidan[i];
        if (!nd.name || nd.level <= 0) continue;
        char nmbuf[128];
        const char* nm = NdNameUtf8(nd.name, nmbuf, sizeof(nmbuf));
        const int fx = NeidanFxId(nm, nd.reincarn);
        if (fx > 0) out[n++] = fx;
    }
    return n;
}
bool IsNeidanActiveId(int id)
{
    return id == 1209 || id == 1210 || id == 1211 || id == 1212;
}

int NeidanFxGroup(int fxId)
{
    static const int kA[4] = { 1301, 1302, 1303, 1314 };
    static const int kB[4] = { 1304, 1305, 1306, 1315 };
    static const int kC[4] = { 1307, 1308, 1309, 1316 };
    static const int kD[4] = { 1310, 1311, 1312, 1317 };
    for (int i = 0; i < 4; ++i) if (fxId == kA[i]) return 1;
    for (int i = 0; i < 4; ++i) if (fxId == kB[i]) return 2;
    for (int i = 0; i < 4; ++i) if (fxId == kC[i]) return 3;
    for (int i = 0; i < 4; ++i) if (fxId == kD[i]) return 4;
    return 0;
}

NeidanParams NeidanCompute(const Unit& u)
{
    NeidanParams p;
    for (size_t i = 0; i < u.neidan.size(); ++i)
    {
        const NeidanInst& nd = u.neidan[i];
        if (!nd.name) continue;
        char nmbuf[128];
        const char* nm = NdNameUtf8(nd.name, nmbuf, sizeof(nmbuf));
        if (nd.level <= 0) continue;

        // --- 内丹特效 BUFF：服务端 进入战斗 只挂 内丹列表[1]（第一颗）----
        {
            const int fx = NeidanFxId(nm, nd.reincarn);
            if (fx > 0 && p.fxId == 0) {
                p.fxId = fx;
                std::strncpy(p.fxName, nm, sizeof(p.fxName) - 1);
                p.fxName[sizeof(p.fxName) - 1] = 0;
            }
        }

        // --- 万佛朝宗：反震率 + 反震程度 ----------------------------------
        if (std::strcmp(nm, "万佛朝宗") == 0)
        {
            const double v = NdBase(u, nd, 0.000005);
            p.fanZhenRate += NdPctRound(v);
            p.fanZhenDeg  += NdPctRound(v * 2.0);
            p.ok = true;
        }
        // --- 凌波微步：躲闪率 --------------------------------------------
        else if (std::strcmp(nm, "凌波微步") == 0)
        {
            p.dodgeAdd += NdPctCeil(NdBase(u, nd, 0.00001));
            p.ok = true;
        }
        // --- 开天辟地：仙法几率无视抗性 --------------------------------
        else if (std::strcmp(nm, "开天辟地") == 0)
        {
            p.kaiTian += NdPctCeil(NdBase(u, nd, 0.000005));
            p.ok = true;
        }
        // --- 红颜白发：四系狂暴几率/程度 --------------------------------
        else if (std::strcmp(nm, "红颜白发") == 0)
        {
            const double v = NdBase(u, nd, 0.000005);
            p.spellKbRate += NdPctCeil(v);
            p.spellKbDeg  += NdPctCeil(v * 1.2);
            p.ok = true;
        }
        // --- 借力打力：反击率 + 反击次数 ---------------------------------
        else if (std::strcmp(nm, "借力打力") == 0)
        {
            const double v = NdBase(u, nd, 0.00001);
            p.counterRate  += NdPctCeil(v);
            p.counterCount += (double)NdFanJiCount(v);
            p.ok = true;
        }
        // --- 暗渡陈仓：物理攻击时无视对方躲闪/反击 -----------------------
        else if (std::strcmp(nm, "暗渡陈仓") == 0)
        {
            p.ignoreGap += NdPctCeil(NdBase(u, nd, 0.000005));
            p.ok = true;
        }
        // --- 梅花三弄：仙法法术连击 --------------------------------------
        else if (std::strcmp(nm, "梅花三弄") == 0)
        {
            const double v = NdBase(u, nd, 0.000005);
            p.lianRate  += NdPctCeil(v);
            p.lianCount += (double)NdLianCount(v);
            p.ok = true;
        }
        // --- 隔山打牛：物理命中溅射 --------------------------------------
        else if (std::strcmp(nm, "隔山打牛") == 0)
        {
            const double ndjl = NdBase(u, nd, 0.000005);
            const double ndcd = NdFloor(
                ((u.level * u.level * 0.2) / (u.maxMp + 1.0) + ndjl * 3.0) * 1000.0) / 1000.0;
            p.geShaRate += NdPctCeil(ndjl);
            p.geShaPct  += NdPctCeil(ndcd);
            p.ok = true;
        }
        // --- 附法五件套（物理法术）--------------------------------------
        else if (std::strcmp(nm, "祝融取火") == 0 || std::strcmp(nm, "大海无量") == 0 ||
                 std::strcmp(nm, "霹雳流星") == 0 || std::strcmp(nm, "乘风破浪") == 0)
        {
            if (p.nFuFa < 5)
            {
                NeidanFuFa& f = p.fufa[p.nFuFa++];
                f.skillId = nd.skillId;
                f.name    = nm;
                f.elem    = (std::strcmp(nm, "祝融取火") == 0) ? 2      // 火
                          : (std::strcmp(nm, "大海无量") == 0) ? 1      // 水
                          : (std::strcmp(nm, "霹雳流星") == 0) ? 3      // 雷
                          : 4;                                          // 乘风破浪 = 风
                f.rate    = NdPctCeil(NdBase(u, nd, 0.000004));
                f.dmg     = NdFuFaDmg(u);
            }
            p.ok = true;
        }
        // --- 浩然正气：附法（按自己最大魔法百分比）-----------------------
        else if (std::strcmp(nm, "浩然正气") == 0)
        {
            const double ndjl = NdBase(u, nd, 0.000005);
            const double ndcd = NdFloor(
                ((u.level * u.level * 0.2) / (u.maxMp + 1.0) + ndjl) * 10000.0) / 10000.0;
            if (p.nFuFa < 5)
            {
                NeidanFuFa& f = p.fufa[p.nFuFa++];
                f.skillId    = nd.skillId;
                f.name       = nm;
                f.elem       = 0;
                f.rate       = NdPctCeil(ndjl);
                f.dmg        = NdFloor(u.maxMp * NdPctCeil(ndcd) * 0.01);
            }
            p.ok = true;
        }
        // --- 主动内丹：分光化影 / 天魔解体 / 小楼夜哭 / 青面獠牙 ----------
        else if (std::strcmp(nm, "分光化影") == 0)
        {
            NeidanActive& a = p.act[p.nAct++];
            a.skillId = 1210; a.name = nm; a.kind = 2;      // 牺牲 HP → 造成 MP 伤害
            a.pct1 = NdSelfPct(u, nd, 160000.0, 4000.0);
            a.pct2 = NdExchangePct(u, nd, 1.0, 160000.0, 4000.0);
            p.ok = true;
        }
        else if (std::strcmp(nm, "天魔解体") == 0)
        {
            NeidanActive& a = p.act[p.nAct++];
            a.skillId = 1209; a.name = nm; a.kind = 1;      // 牺牲 HP → 造成 HP 伤害
            a.pct1 = NdSelfPct(u, nd, 160000.0, (u.reincarn == 0) ? 4000.0 : 3755.0);
            a.pct2 = NdExchangePct(u, nd, 1.0, 160000.0, (u.reincarn == 0) ? 4000.0 : 3755.0);
            p.ok = true;
        }
        else if (std::strcmp(nm, "小楼夜哭") == 0)
        {
            NeidanActive& a = p.act[p.nAct++];
            a.skillId = 1212; a.name = nm; a.kind = 3;      // 牺牲 MP → 造成 MP 伤害
            a.pct1 = NdSelfPct(u, nd, 206600.0, 4170.0);
            a.pct2 = NdExchangePct(u, nd, -2.0, 206600.0, 4170.0);
            p.ok = true;
        }
        else if (std::strcmp(nm, "青面獠牙") == 0)
        {
            NeidanActive& a = p.act[p.nAct++];
            a.skillId = 1211; a.name = nm; a.kind = 4;      // 牺牲 MP → 造成 HP 伤害
            a.pct1 = NdSelfPct(u, nd, 698000.0, 7500.0);
            a.pct2 = NdExchangePct(u, nd, -1.0, 698000.0, 7500.0);
            p.ok = true;
        }
        if (p.nAct > 4) p.nAct = 4;
    }
    return p;
}

void NeidanApplyPassive(Unit& u, const NeidanParams& p)
{
    if (!p.ok) return;

    u.dodgeRate    += p.dodgeAdd;
    u.fanZhenRate  += p.fanZhenRate;
    u.fanZhenDeg   += p.fanZhenDeg;
    u.fanJiRate    += p.counterRate;
    u.fanJiCount   += p.counterCount;

    // 开天辟地：仙法无视抗性（P5 法术侧读 openTian，龙卷雨击读 kaiTian）
    u.kaiTian = (u.kaiTian > p.kaiTian) ? u.kaiTian : p.kaiTian;
    u.openTian = (u.openTian > p.kaiTian) ? u.openTian : p.kaiTian;

    // 红颜白发：水/火/雷/风四系狂暴几率与程度（Elem 1..4）
    for (int e = 1; e <= 4; ++e)
    {
        u.magic.kbRate[e] += p.spellKbRate;
        u.magic.kbDeg[e]  += p.spellKbDeg;
    }
}

bool NeidanCastActive(const Unit& src, const NeidanActive& a, double* dmg, double* selfLoss)
{
    if (src.hp <= 1) return false;

    double d = 0, s = 0;
    switch (a.kind)
    {
    case 1:                                  // 天魔解体：HP→HP
        d = NdFloor(a.pct2 * 0.01 * src.hp);
        s = NdFloor(a.pct1 * 0.01 * src.hp);
        break;
    case 2:                                  // 分光化影：HP→MP 伤害
        d = NdFloor(a.pct2 * 0.01 * src.hp);
        s = NdFloor(a.pct1 * 0.01 * src.hp);
        break;
    case 3:                                  // 小楼夜哭：MP→MP 伤害
    case 4:                                  // 青面獠牙：MP→HP 伤害
        d = NdFloor(a.pct2 * 0.01 * src.mp);
        s = NdFloor(a.pct1 * 0.01 * src.mp);
        break;
    default: break;
    }
    if (dmg) *dmg = d;
    if (selfLoss) *selfLoss = s;
    return d > 0;
}
