#include "core/NeidanSkill.hpp"
#include "core/DatabaseInit.hpp"   // U()：键名编码自适应

// ============================================================================
//  NeidanSkill.cpp -- 17 个召唤兽内丹技能名 / 说明（lua 脚本原文）
//    lua scripts\item\召唤兽\召唤兽内丹.lua:24  _技能
//    lua scripts\item\召唤兽\召唤兽内丹.lua:75  _描述
//  （说明文字照 lua 原文逐字保留，包括原文里的笔误）
// ============================================================================

#include <cstdio>
#include <cstring>
#include <cstdlib>

namespace
{

const char* const kNames[] = {
    "浩然正气", "暗渡陈仓", "借力打力", "凌波微步", "隔山打牛",
    "分光化影", "天魔解体", "小楼夜哭", "青面獠牙", "乘风破浪",
    "霹雳流星", "大海无量", "祝融取火", "红颜白发", "梅花三弄",
    "开天辟地", "万佛朝宗",
};

const int kNameCount = (int)(sizeof(kNames) / sizeof(kNames[0]));

struct DescRow { const char* name; const char* text; };

const DescRow kDescs[] = {
    { "浩然正气", "召唤兽物理攻击，有几率附加造成按对方自身法力百分比的伤害。" },
    { "暗渡陈仓", "此技能在物理攻击的时候能够忽视对手一定的躲闪和反击进行攻击。" },
    { "借力打力", "此技能在受到物理攻击的一回合内有一定的几率产生反击效果。" },
    { "凌波微步", "此此技能提高召唤兽一定的躲闪率。" },
    { "隔山打牛", "物理攻击的时候有一定几率对攻击对象周围的某个目标造成伤害。" },
    { "分光化影", "此技能通过牺牲自己的HP给对手造成MP伤害。" },
    { "天魔解体", "此技能通过牺牲自己的HP给对手造成HP伤害。" },
    { "小楼夜哭", "此技能通过牺牲自己的MP给对手造成MP伤害。" },
    { "青面獠牙", "此技能通过牺牲自己的MP给对手造成HP伤害。" },
    { "乘风破浪", "此技能在物理攻击的时候有一定的几率产生风系法术伤害。" },
    { "霹雳流星", "此技能在物理攻击的时候有一定的几率产生雷系法术伤害。" },
    { "大海无量", "此技能在物理攻击的时候有一定的几率产生水系法术伤害。" },
    { "祝融取火", "此技能在物理攻击的时候有一定的几率产生火系法术伤害。" },
    { "红颜白发", "此技能在使用仙法攻击的时候有一定几率出现狂暴，使伤害增加。" },
    { "梅花三弄", "此技能在使用仙法攻击的时候有一定几率出现法术连击。" },
    { "开天辟地", "此技能在使用仙法攻击的时候有一定几率忽视对方的法术抗性。" },
    { "万佛朝宗", "此技能有一定几率将伤害反震。" },
};

// lua 有默认值的字段：等级 or 1，转生 or 0
long long NumOr(const LuaValue& d, const char* key, long long def, bool* found)
{
    const std::string k = U(key);
    if (!d.Has(k)) { if (found) *found = false; return def; }
    if (found) *found = true;
    return d[k].AsNum();
}

} // namespace

namespace NeidanSkill
{

int Count()
{
    return kNameCount;
}

const char* NameAt(int index)
{
    if (index < 0 || index >= kNameCount) return "";
    return kNames[index];
}

std::string Random()
{
    if (kNameCount <= 0) return std::string();
    return std::string(kNames[std::rand() % kNameCount]);
}

const char* Desc(const std::string& name)
{
    for (const DescRow& r : kDescs)
        if (name == r.name) return r.text;
    return "";
}

std::string ItemDescText(const LuaValue& itemData)
{
    std::string skill;
    if (itemData.Has(U("技能")) && itemData[U("技能")].type == LuaValue::Type::String)
        skill = itemData[U("技能")].str;

    const char* desc = skill.empty() ? "" : Desc(skill);
    const long long level  = NumOr(itemData, "等级", 1, nullptr);
    const long long reborn = NumOr(itemData, "转生", 0, nullptr);
    long long dianhua = 0;
    if (itemData.Has(U("点化"))) dianhua = itemData[U("点化")].AsNum();

    char buf[512];
    if (dianhua == 1)
    {
        // lua: "#Y%s：#G%s#r#Y技能等级：#G点化%s#Y级"
        snprintf(buf, sizeof(buf), "#Y%s：#G%s#r#Y技能等级：#G点化%lld#Y级",
                 skill.c_str(), desc, level);
    }
    else
    {
        // lua: "#Y%s：#G%s#r#Y技能等级：#G%s#Y转#G%s#Y级"
        snprintf(buf, sizeof(buf), "#Y%s：#G%s#r#Y技能等级：#G%lld#Y转#G%lld#Y级",
                 skill.c_str(), desc, reborn, level);
    }
    return std::string(buf);
}

} // namespace NeidanSkill
