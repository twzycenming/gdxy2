#include <vector>
#include "core/GameData.hpp"   // 运行时数据表（.inc 已改为从 data/tables/*.dat 装配）

#include "core/EquipCatalog.hpp"

#include "core/DatabaseInit.hpp"   // U()：源码字面量 → UTF-8 键名

namespace
{
#include "core/EquipCatalog.inc"
#include "core/StarterEquip.inc"

// 装备库名是 UTF-8，传进来的名字可能来自 GBK 字面量，比较前统一转 UTF-8
std::string Canon(const char* s)
{
    return s ? ToUtf8Auto(s) : std::string();
}

LuaValue AttrArray(const StarterPiece& p)
{
    LuaValue arr = LuaValue::Arr();
    for (int i = 0; i < p.attrCount && i < 8; ++i)
    {
        LuaValue one = LuaValue::Arr();
        one.Add(LuaValue::Str(U(p.attrs[i].key)));
        one.Add(LuaValue::Num(p.attrs[i].value));
        arr.Add(std::move(one));
    }
    return arr;
}
} // namespace

namespace EquipCatalog
{

const EquipInfo* ByName(const char* name)
{
    const std::string key = Canon(name);
    for (int i = 0; i < kEquipInfoCount; ++i)
        if (key == kEquipInfos[i].name) return &kEquipInfos[i];
    return nullptr;
}

const EquipInfo* Find(const char* category, int level, int sex)
{
    const std::string key = Canon(category);
    for (int i = 0; i < kEquipInfoCount; ++i)
    {
        const EquipInfo& e = kEquipInfos[i];
        if (key != e.category) continue;
        if (e.level != level) continue;
        if (sex != 0 && e.sex != 0 && e.sex != sex) continue;
        return &e;
    }
    return nullptr;
}

const StarterPiece* StarterSet(int shape, int* count)
{
    int n = 0;
    for (int i = 0; i < kStarterEquipCount; ++i)
        if (kStarterEquips[i].shape == shape) ++n;
    if (count) *count = n;
    if (n == 0) return nullptr;

    // 数据是按原形连续排列的，找到第一件就能顺序取 n 件
    for (int i = 0; i < kStarterEquipCount; ++i)
        if (kStarterEquips[i].shape == shape) return &kStarterEquips[i];
    return nullptr;
}

LuaValue BuildData(const EquipInfo& info)
{
    LuaValue d = LuaValue::Tab();
    d.Set(U("名称"),     LuaValue::Str(U(info.name)));
    d.Set(U("类别"),     LuaValue::Num(2));                 // lua 物品.类别 2 = 装备
    d.Set(U("是否装备"), LuaValue::Bool(true));
    d.Set(U("装备类别"), LuaValue::Str(U(info.category)));
    d.Set(U("部位"),     LuaValue::Num(info.part));
    d.Set(U("级别"),     LuaValue::Num(info.level));
    d.Set(U("性别"),     LuaValue::Num(info.sex));
    d.Set(U("最大耐久"), LuaValue::Num(info.durability));
    d.Set(U("耐久"),     LuaValue::Num(info.durability));
    d.Set(U("是否有效"), LuaValue::Bool(true));
    d.Set(U("基本属性"), LuaValue::Arr());
    return d;
}

LuaValue BuildStarterData(const StarterPiece& p)
{
    const EquipInfo* info = ByName(p.name);
    LuaValue d = info ? BuildData(*info) : LuaValue::Tab();
    d.Set(U("名称"), LuaValue::Str(U(p.name)));
    d.Set(U("类别"), LuaValue::Num(2));
    d.Set(U("是否装备"), LuaValue::Bool(true));
    d.Set(U("部位"), LuaValue::Num(p.part));
    if (!d.Has(U("最大耐久")))
    {
        d.Set(U("最大耐久"), LuaValue::Num(0));
        d.Set(U("耐久"),     LuaValue::Num(0));
        d.Set(U("是否有效"), LuaValue::Bool(true));
    }

    // lua 新手剧情 发放时的覆盖：等级需求 = {0, 30}
    LuaValue lv = LuaValue::Arr();
    lv.Add(LuaValue::Num(0));
    lv.Add(LuaValue::Num(30));
    d.Set(U("等级需求"), std::move(lv));

    // if v.属性要求 then r.属性要求 = {"力量", 10}
    if (p.needAttr)
    {
        LuaValue req = LuaValue::Arr();
        req.Add(LuaValue::Str(U(p.reqKey)));
        req.Add(LuaValue::Num(p.reqValue));
        d.Set(U("属性要求"), std::move(req));
    }

    d.Set(U("基本属性"), AttrArray(p));
    return d;
}

} // namespace EquipCatalog
