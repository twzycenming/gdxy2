#pragma once
// ============================================================================
//  CardStore -- 变身卡（lua 数据库\变身卡库.lua + 角色\物品.lua:374）
//
//  变身卡库 = 抗性 / 物理 / 强法 三组；客户端按数组展示（同名多张），
//  服务端按名称查表（同名取最后一组），这里两者都保留：
//    - Table/At 提供客户端列表顺序（同名多张）
//    - ByName 按服务端口径从后往前找同名（最后一条覆盖前面的）
//  购买：先查背包空位（lua 只查 1 个空位）→ 校验银子 → 扣银 →
//        生成物品，数量 count，数据.参数 = 整张卡表并写入 类型。
// ============================================================================

#include <string>

struct TransformCardAttr
{
    const char* key;
    int value;
};

struct TransformCardDef
{
    const char* name;
    const char* type;      // 抗性 / 物理 / 强法
    int level;
    int affinity;
    int seq;
    int hp, mp, ap, sp;
    int price;
    int appearance;
    int attrOffset;
    int attrCount;
    int kindIndex;         // 0 抗性 / 1 物理 / 2 强法
};

struct RoleInfo;

namespace CardStore
{
    const TransformCardDef* Table(int kind, int* count);          // kind 0/1/2
    const TransformCardDef* At(int kind, int index, int* count);  // index 0 起
    const TransformCardDef* ByName(int kind, const std::string& name);
    const TransformCardAttr* Attrs(const TransformCardDef& card, int* count);

    // 购买；成功返回空串，否则 lua 原文提示
    std::string Buy(RoleInfo& role, int kind, const std::string& name, int count);
}

