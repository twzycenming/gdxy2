#pragma once
// SkillCatalog.hpp
//   lua 数据\技能库.lua 的 C++ 静态表：
//     名称 / 门派 / 师傅 / 法系 / 区域 / 位置 / 图标 / 对象 / 类型
//   技能窗口排序用 区域*100+位置（界面\窗口\人物\技能.lua:94）。
//   描述来自服务端 scripts\skill\<门派>\<技能>.lua 的 法术取描述，
//   其中目标数/回合/熟练度已由生成器转成 {T}/{R}/{P}，运行时再按 SkillDef 填。

#include <string>

namespace SkillCatalog
{
struct Rec
{
    const char* name;
    const char* school;     // 门派；空 = 非门派技能（窗口按 lua 过滤掉）
    const char* master;     // 师傅
    const char* family;     // 法系（封印/毒/混乱/昏睡/震慑/牛/盘/速/风/火/雷/水/魅惑/鬼火）
    int         area;       // 区域
    int         pos;        // 位置
    int         icon;       // 图标编号（窗口列表暂不画，留给后续技能图标）
    int         obj;        // 对象位段（1 我方 / 2 敌方 / 4 我方召唤兽 / 8 敌方召唤兽）
    int         type;       // 0 被动 / 1 主动
    const char* desc;       // 法术取描述，含 #r/#G 等颜色控制符
};

int  Count();
const Rec* At(int i);
const Rec* Find(const std::string& name);

// 排序键：区域*100+位置；没有目录项返回 0x7fffffff
int SortKey(const Rec* r);

// 按当前熟练度生成技能说明正文：
//   替换 {T}=目标数、{R}=回合、{P}=熟练度；找不到 SkillDef 时保留原文本。
std::string Describe(const Rec* r, long long prof);
} // namespace SkillCatalog
