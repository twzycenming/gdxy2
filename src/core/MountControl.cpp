#include "core/MountControl.hpp"
// ----------------------------------------------------------------------------
//  坐骑管制召唤兽 -> 战斗单位加成（对齐 lua 对象\召唤\算法.lua::刷新属性 末尾）
//    顺序照 lua：
//      1) 先按基础 最大气血/最大魔法/攻击/速度 算百分比，floor 到整数再加到 最大 与 当前
//      2) 抗性/命中/连击/狂暴/忽视防御/加强仙法 直接加点数
//      3) lua 的抗性 75 封顶发生在「加坐骑之前」，所以这里不再二次封顶
// ----------------------------------------------------------------------------
#include <cmath>
#include <cstdio>

#include "war/BattleTypes.h"

namespace MountControl
{

bool BonusFor(long long roleId, int roleRace, const std::string& summonNid, Bonus* out)
{
    if (!out) return false;
    *out = Bonus();
    if (summonNid.empty()) return false;

    std::vector<MountStore::Mount> mounts;
    if (!MountStore::LoadAll(roleId, roleRace, mounts)) return false;

    for (const auto& m : mounts)
    {
        bool controls = false;
        for (const auto& nid : m.controlNids)
            if (nid == summonNid) { controls = true; break; }
        if (!controls) continue;

        out->mountLevel = m.level;
        out->mountName = MountStore::MountName(m.race, m.seat);
        for (const auto& s : m.skills)
        {
            MountStore::SkillEffect e;
            if (!MountStore::SkillEffectOf(m, s, &e)) continue;
            ++out->skillCount;

            out->sum.hpPct += e.hpPct;
            out->sum.mpPct += e.mpPct;
            out->sum.atkPct += e.atkPct;
            out->sum.spdPct += e.spdPct;

            out->sum.hit += e.hit;
            out->sum.zhiMing += e.zhiMing;
            out->sum.combo += e.combo;
            out->sum.kuangBao += e.kuangBao;
            out->sum.ignoreDefRate += e.ignoreDefRate;
            out->sum.ignoreDefDegree += e.ignoreDefDegree;

            out->sum.kangLei += e.kangLei;
            out->sum.kangShui += e.kangShui;
            out->sum.kangFeng += e.kangFeng;
            out->sum.kangHuo += e.kangHuo;
            out->sum.kangGuiHuo += e.kangGuiHuo;
            out->sum.kangWuli += e.kangWuli;
            out->sum.kangZhenShe += e.kangZhenShe;
            out->sum.kangZhongDu += e.kangZhongDu;
            out->sum.kangSanShi += e.kangSanShi;

            out->sum.kangFengYin += e.kangFengYin;
            out->sum.kangHunLuan += e.kangHunLuan;
            out->sum.kangHunShui += e.kangHunShui;
            out->sum.kangYiWang += e.kangYiWang;

            out->sum.ampLei += e.ampLei;
            out->sum.ampHuo += e.ampHuo;
            out->sum.ampGuiHuo += e.ampGuiHuo;
            out->sum.ampShui += e.ampShui;
            out->sum.ampFeng += e.ampFeng;
        }
        return true;   // lua: 一只召唤兽最多被一只坐骑管制
    }
    return false;
}

void ApplyToUnit(const Bonus& b, Unit& u)
{
    const MountStore::SkillEffect& e = b.sum;

    // ---- 气血：lua 先按 当前 最大气血 算，floor，然后 最大气血 和 气血 同加 ----
    if (e.hpPct > 0)
    {
        const long long add = (long long)std::floor(u.maxHp * e.hpPct * 0.01);
        u.maxHp += (double)add;
        u.hp += (double)add;
    }
    // ---- 魔法 ----
    if (e.mpPct > 0)
    {
        const long long add = (long long)std::floor(u.maxMp * e.mpPct * 0.01);
        u.maxMp += (double)add;
        u.mp += (double)add;
    }
    // ---- 攻击 ----
    if (e.atkPct > 0)
        u.atk += (double)(long long)std::floor(u.atk * e.atkPct * 0.01);
    // ---- 速度 ----
    if (e.spdPct > 0)
        u.speed += (double)(long long)std::floor(u.speed * e.spdPct * 0.01);

    // ---- 抗性点数 ----
    u.hitRate += e.hit;
    u.resist.zhiMingRate += e.zhiMing;
    u.comboRate += e.combo;
    u.resist.kuangBaoRate += e.kuangBao;
    u.ignoreDefRate += e.ignoreDefRate;
    u.ignoreDefDegree += e.ignoreDefDegree;

    u.resist.kangLei += e.kangLei;
    u.resist.kangShui += e.kangShui;
    u.resist.kangFeng += e.kangFeng;
    u.resist.kangHuo += e.kangHuo;
    u.resist.kangGuiHuo += e.kangGuiHuo;
    u.resist.kangWuli += e.kangWuli;
    // 抗震慑：lua 只有一个 抗性.抗震慑（进 SkillCast 的 zhenRate 减抗），
    // 这里的 Hp/Mp 两段是装备侧拆出来的独立字段，坐骑加成只加基础值，避免重复扣抗。
    u.resist.kangZhenShe += e.kangZhenShe;
    u.resist.kangZhongDu += e.kangZhongDu;
    u.resist.kangSanShi += e.kangSanShi;
    u.resist.kangFengYin += e.kangFengYin;
    u.resist.kangHunLuan += e.kangHunLuan;
    u.resist.kangHunShui += e.kangHunShui;
    u.resist.kangYiWang += e.kangYiWang;

    // ---- 加强仙法（lua 抗性.加强雷/火/鬼火/水/风）----
    u.magic.amp[(int)Elem::Lei] += e.ampLei;
    u.magic.amp[(int)Elem::Huo] += e.ampHuo;
    u.magic.amp[(int)Elem::GuiHuo] += e.ampGuiHuo;
    u.magic.amp[(int)Elem::Shui] += e.ampShui;
    u.magic.amp[(int)Elem::Feng] += e.ampFeng;
}

void ApplyToStats(const Bonus& b, double* maxHp, double* maxMp, double* atk, double* speed)
{
    const MountStore::SkillEffect& e = b.sum;
    if (maxHp && *maxHp > 0 && e.hpPct > 0)
        *maxHp += (double)(long long)std::floor(*maxHp * e.hpPct * 0.01);
    if (maxMp && *maxMp > 0 && e.mpPct > 0)
        *maxMp += (double)(long long)std::floor(*maxMp * e.mpPct * 0.01);
    if (atk && *atk > 0 && e.atkPct > 0)
        *atk += (double)(long long)std::floor(*atk * e.atkPct * 0.01);
    if (speed && *speed > 0 && e.spdPct > 0)
        *speed += (double)(long long)std::floor(*speed * e.spdPct * 0.01);
}

void CollectResistRows(const Bonus& b, std::vector<ResistRow>* out)
{
    if (!out) return;
    out->clear();
    const MountStore::SkillEffect& e = b.sum;
    auto add = [&](int g, const char* n, double v) {
        if (v <= 0) return;
        ResistRow r; r.name = n; r.value = v; r.group = g;
        out->push_back(r);
    };
    // 法术抗性（lua 数据\抗性库.lua 顺序）
    add(0, "抗雷", e.kangLei);       add(0, "抗水", e.kangShui);
    add(0, "抗风", e.kangFeng);      add(0, "抗火", e.kangHuo);
    add(0, "抗鬼火", e.kangGuiHuo);  add(0, "抗封印", e.kangFengYin);
    add(0, "抗混乱", e.kangHunLuan); add(0, "抗昏睡", e.kangHunShui);
    add(0, "抗遗忘", e.kangYiWang);  add(0, "抗中毒", e.kangZhongDu);
    add(0, "抗三尸虫", e.kangSanShi); add(0, "抗震慑", e.kangZhenShe);
    // 物理属性
    add(1, "物理吸收", e.kangWuli);
    add(1, "命中率", e.hit);         add(1, "致命几率", e.zhiMing);
    add(1, "狂暴几率", e.kuangBao);  add(1, "连击率", e.combo);
    add(1, "忽视防御几率", e.ignoreDefRate);
    add(1, "忽视防御程度", e.ignoreDefDegree);
    // 法术增强
    add(3, "加强雷", e.ampLei);   add(3, "加强风", e.ampFeng);
    add(3, "加强火", e.ampHuo);   add(3, "加强水", e.ampShui);
    add(3, "加强鬼火", e.ampGuiHuo);
}

std::string Describe(const Bonus& b)
{
    if (!b.Any() && b.skillCount == 0) return std::string();
    char buf[256];
    std::snprintf(buf, sizeof(buf),
                  "[坐骑管制] %s Lv%d 技能%d 件 HP+%.1f%% MP+%.1f%% AP+%.1f%% SP+%.1f%%",
                  b.mountName.c_str(), b.mountLevel, b.skillCount,
                  b.sum.hpPct, b.sum.mpPct, b.sum.atkPct, b.sum.spdPct);
    return std::string(buf);
}

} // namespace MountControl
