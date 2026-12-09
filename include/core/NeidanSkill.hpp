#pragma once
// ============================================================================
//  NeidanSkill.hpp -- 召唤兽内丹的 17 个技能（与 lua 脚本同源）
//
//  lua scripts\item\召唤兽\召唤兽内丹.lua:
//    物品:初始化   技能 == nil → 从 17 个里 math.random 一个
//    物品:取描述   "#Y<技能>：#G<技能说明>#r#Y技能等级：#G<转>转<等级>级"
//                  （点化 == 1 时是 "#Y技能等级：#G点化<等级>级"）
//  这段文本就是客户端 物品提示 的 属性 段（提示框里接在物品说明后面）
// ============================================================================

#include <string>

#include "core/LuaValue.hpp"

namespace NeidanSkill
{
    int         Count();
    const char* NameAt(int index);                  // index 0 基
    std::string Random();                           // lua math.random(1,#技能)
    const char* Desc(const std::string& name);      // lua _描述[name]，未知返回 ""

    // lua 物品:取描述() 的富文本（含 #Y/#G/#r，和提示框解析口径一致）
    //   itemData 是「物品」表 数据 blob；技能为空时不补（由调用方决定是否随机）
    std::string ItemDescText(const LuaValue& itemData);
}
