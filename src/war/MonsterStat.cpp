#include "MonsterData.h"

#include <cstdio>
#include <cstring>
#include <cmath>

// 初始化.lua:276 四维：等级>=10 → 等级 + random(10, 等级)；等级<10 → 等级 + random(1, 10)
static double Attr4(int level, Rng& rng)
{
    if (level >= 10) return level + rng.Range(10, level);
    return level + rng.Range(1, 10);
}

void BuildMonsterUnit(const MonsterTpl* t, const char* difficulty, Rng& rng, Unit& out)
{
    if (!t) return;

    const int L = t->level;
    const double 根骨 = Attr4(L, rng);
    const double 灵性 = Attr4(L, rng);
    const double 力量 = Attr4(L, rng);
    const double 敏捷 = Attr4(L, rng);
    const double 成长 = (t->grow > 0) ? t->grow : 1.275;

    out.name  = t->name;
    out.level = (double)L;
    out.maxHp = std::floor(t->hp0 + (t->hp0 * L * 0.7 + 根骨 * L) * 成长 + 1e-6);
    out.maxMp = std::floor(t->mp0 + (t->mp0 * L * 0.7 + 灵性 * L) * 成长 + 1e-6);
    out.atk   = std::floor(t->atk0 + (t->atk0 * 0.7 + 力量) * 成长 * L / 5 + 1e-6);
    out.speed = std::floor((t->spd0 + 敏捷) * 成长 + 1e-6);
    // 野怪表里有负敏初值（桃树精 -240），服务端排序仍是"慢的排最后"，
    // 这里保留真实值但兜到 1，避免参战速度出现 0/负数影响出手顺序
    if (out.speed < 1) out.speed = 1;

    out.hp = out.maxHp;
    out.mp = out.maxMp;

    // 取默认五行(外形)：召唤库里同一外形的 金/木/水/火/土（单位是百分比原值）
    if (t->wuxing && t->wuxing[0]) {
        double a = 0, b = 0, c = 0, d = 0, e = 0;
        if (std::sscanf(t->wuxing, "%lf/%lf/%lf/%lf/%lf", &a, &b, &c, &d, &e) == 5) {
            out.resist.jin  = a;
            out.resist.mu   = b;
            out.resist.shui = c;
            out.resist.huo  = d;
            out.resist.tu   = e;
        }
    }

    if (!difficulty || !difficulty[0]) return;   // 普通野外刷怪：只有五行，无难度加成

    if (std::strcmp(difficulty, "简单") == 0) {
        out.resist.kangWuli = 10; out.resist.kangHunLuan = 10;
        out.resist.kangFeng = 5;  out.resist.kangShui = 5; out.resist.kangLei = 5;
        out.resist.kangHuo = 5;   out.resist.kangGuiHuo = 5;
        out.comboRate = 10; out.comboCount = 3;
        out.resist.kuangBaoRate = 5; out.resist.zhiMingRate = 5;
        out.resist.kangZhiMing = 0;
        out.fanJiRate = 5; out.fanJiCount = 1;
    }
    else if (std::strcmp(difficulty, "中等") == 0) {
        out.resist.kangWuli = 30; out.resist.kangHunLuan = 50;
        out.resist.kangFengYin = 25; out.resist.kangYiWang = 25; out.resist.kangHunShui = 20;
        out.resist.kangFeng = 10; out.resist.kangShui = 10; out.resist.kangLei = 10;
        out.resist.kangHuo = 10;  out.resist.kangGuiHuo = 10;
        out.comboRate = 15; out.comboCount = 3;
        out.resist.kuangBaoRate = 10; out.resist.zhiMingRate = 10;
        out.resist.kangZhiMing = 10;
        out.ignoreDefRate = 10; out.ignoreDefDegree = 30;
        out.fanJiRate = 10; out.fanJiCount = 1;
    }
    else if (std::strcmp(difficulty, "困难") == 0) {
        out.resist.kangWuli = 50; out.resist.kangHunLuan = 80;
        out.resist.kangFengYin = 40; out.resist.kangYiWang = 40; out.resist.kangHunShui = 20;
        out.resist.kangFeng = 15; out.resist.kangShui = 15; out.resist.kangLei = 15;
        out.resist.kangHuo = 15;  out.resist.kangGuiHuo = 15;
        out.dodgeRate = 15; out.resist.kangZhenShe = 15;
        out.comboRate = 20; out.comboCount = 3;
        out.resist.kuangBaoRate = 15; out.resist.zhiMingRate = 15;
        out.resist.kangZhiMing = (double)rng.Range(15, 30);
        out.ignoreDefRate = 15; out.ignoreDefDegree = 30;
        out.fanJiRate = 15; out.fanJiCount = 2;
    }
    else if (std::strcmp(difficulty, "地狱") == 0) {
        out.resist.kangWuli = 90; out.resist.kangHunLuan = 110;
        out.resist.kangFengYin = 90; out.resist.kangYiWang = 60; out.resist.kangHunShui = 60;
        out.resist.kangFeng = 35; out.resist.kangShui = 35; out.resist.kangLei = 35;
        out.resist.kangHuo = 35;  out.resist.kangGuiHuo = 35;
        out.dodgeRate = 35; out.resist.kangZhenShe = 25;
        out.comboRate = 25; out.comboCount = 5;
        out.resist.kuangBaoRate = 20; out.resist.zhiMingRate = 20;
        out.resist.kangZhiMing = (double)rng.Range(20, 40);
        out.ignoreDefRate = 20; out.ignoreDefDegree = 40;
        out.fanJiRate = 25; out.fanJiCount = 3;
    }
    else if (std::strcmp(difficulty, "炼狱") == 0) {
        out.resist.kangWuli = 110; out.resist.kangHunLuan = 130;
        out.resist.kangFengYin = 110; out.resist.kangYiWang = 90; out.resist.kangHunShui = 90;
        out.resist.kangFeng = 50; out.resist.kangShui = 50; out.resist.kangLei = 50;
        out.resist.kangHuo = 50;  out.resist.kangGuiHuo = 50;
        out.dodgeRate = 50; out.resist.kangZhenShe = 40;
        out.comboRate = 30; out.comboCount = 5;
        out.resist.kuangBaoRate = 25; out.resist.zhiMingRate = 25;
        out.resist.kangZhiMing = (double)rng.Range(30, 60);
        out.ignoreDefRate = 30; out.ignoreDefDegree = 50;
        out.fanJiRate = 35; out.fanJiCount = 5;
    }
}
