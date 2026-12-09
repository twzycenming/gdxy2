#include "BattleTalk.hpp"

#include "BattleTypes.h"   // Rng

#include <cstring>

namespace BattleTalk
{
// ---- 通用"随机说话"台词池（lua 没有；本项目按需求新增，全部带富文本）----
//   #R/#Y/#G/#W = 红/黄/绿/白，结尾 #数字 = 表情动画（gires/emote）
static const char* kGenericPool[] =
{
    "#R受死吧！#46",
    "#Y就凭你们几个，也想动我？#54",
    "#W想活命就把东西留下！#55",
    "#G今天谁也别想走！#57",
    "#Y哼，不知天高地厚的家伙。#51",
    "#R我可不是好惹的！#44",
    "#G兄弟们，一起上！#54",
    "#W打得过我再说吧！#46",
};

static bool Eq(const char* a, const char* b)
{
    return a && b && strcmp(a, b) == 0;
}

std::string MonsterLine(const std::string& name, int round, const char* castSkill,
                        bool hasSpoken, Rng& rng)
{
    if (hasSpoken) return std::string();

    // ---- 1) lua 精确台词（战斗\对象\对象.lua:878-924 指令_使用法术）----
    if (name == "火德星君" && Eq(castSkill, "血海深仇"))
        return "这就是怒火的力量！";

    if (name == "娄金狗" && round == 1 && Eq(castSkill, "互相拉血"))
        return "只要我活着,胃土雉就可以稳定天魔";

    if (name == "胃土雉" && round == 1 && Eq(castSkill, "天魔解体_AI"))
        return "我的命就交个你了,娄金狗！";

    if (name == "昂日鸡" && round == 1 && Eq(castSkill, "互相拉血"))
        return "毕月鸟,你的气血由我来保证！";

    if (name == "毕月鸟" && round == 1)
        return "只要我的气血高于一半,那么就接受来自星宿的惩罚吧！";

    if (name == "大太子" && Eq(castSkill, "指定拉血"))
        return "二弟，我来救你！";

    if (name == "三太子" && Eq(castSkill, "指定拉血"))
        return "大哥，我来救你！";

    if (name == "二太子" && Eq(castSkill, "指定拉血"))
        return "三弟，我来救你！";

    if (name == "贪睡的小蛇" && Eq(castSkill, "睡自己"))
        return "好困，我先睡一会#77";

    // 对象.lua:691-698  石生（lua 原始条件：我方场上出现魔族目标时才说）
    if (name == "石生" && round == 1)
        return "俺最讨厌那止拿着棒子，爪子的家伙了，打得俺生疼生疼。所以俺要先下手为强，拍死这些家伙";

    // ---- 2) 通用随机喊话：每个怪物每回合 18% 概率说一句池子里的台词 ----
    const int poolN = (int)(sizeof(kGenericPool) / sizeof(kGenericPool[0]));
    if (rng.Roll100() <= 18)
        return std::string(kGenericPool[rng.Range(0, poolN - 1)]);

    return std::string();
}
}
