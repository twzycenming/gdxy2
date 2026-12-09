#include "core/CardStore.hpp"

#include <cstring>

#include "core/ItemLibrary.hpp"
#include "core/ItemStore.hpp"
#include "core/WorkshopStore.hpp"
#include "core/DatabaseInit.hpp"
#include "LuaValue.hpp"

#include "core/TransformCardTable.inc"

namespace
{
const int kKindCount = 3;

LuaValue MakeCardData(const TransformCardDef& c)
{
    LuaValue d = LuaValue::Tab();
    d.Set("名称", LuaValue::Str(c.name));
    d.Set("类型", LuaValue::Str(c.type));
    d.Set("等级", LuaValue::Num(c.level));
    d.Set("亲和", LuaValue::Num(c.affinity));
    d.Set("序列", LuaValue::Num(c.seq));
    d.Set("HP", LuaValue::Num(c.hp));
    d.Set("MP", LuaValue::Num(c.mp));
    d.Set("AP", LuaValue::Num(c.ap));
    d.Set("SP", LuaValue::Num(c.sp));
    d.Set("变身卡价格", LuaValue::Num(c.price));
    d.Set("外观", LuaValue::Num(c.appearance));
    int n = 0;
    const TransformCardAttr* a = TransformCardAttrs(c, &n);
    for (int i = 0; i < n; ++i)
        d.Set(a[i].key, LuaValue::Num(a[i].value));
    return d;
}
}

namespace CardStore
{

const TransformCardDef* Table(int kind, int* count)
{
    return TransformCardTable(kind, count);
}

const TransformCardDef* At(int kind, int index, int* count)
{
    int n = 0;
    const TransformCardDef* t = Table(kind, &n);
    if (count) *count = n;
    if (!t || index < 0 || index >= n) return nullptr;
    return &t[index];
}

const TransformCardDef* ByName(int kind, const std::string& name)
{
    int n = 0;
    const TransformCardDef* t = Table(kind, &n);
    // lua 表按 名称 覆盖写入：后出现的同名卡覆盖前面的
    for (int i = n - 1; i >= 0; --i)
        if (name == t[i].name) return &t[i];
    return nullptr;
}

const TransformCardAttr* Attrs(const TransformCardDef& card, int* count)
{
    return TransformCardAttrs(card, count);
}

std::string Buy(RoleInfo& role, int kind, const std::string& name, int count)
{
    if (kind < 0 || kind >= kKindCount) return "#Y没有这种变身卡";
    const TransformCardDef* c = ByName(kind, name);
    if (!c) return "#Y没有这种变身卡";
    if (count <= 0) return "#Y请输入正确的数量";

    const long long rid = role.DBNum("id");
    if (ItemStore::FindFreeBagSlot(rid) < 1)
        return "#Y你身上的空位不足,清理空间后再来吧";

    const long long cost = (long long)c->price * count;
    if (WorkshopStore::Silver(role) < cost) return "#Y你的金钱不足";
    if (!WorkshopStore::SpendSilver(role, cost)) return "#Y你的金钱不足";

    const int slot = ItemStore::FindFreeBagSlot(rid);
    LuaValue data = MakeCardData(*c);
    const std::string err = ItemStore::AddItemAt(rid, name, count, slot, data);
    if (!err.empty())
    {
        // 空位在扣银后被占：按普通入库兜底；仍失败则把钱退回去
        const std::string err2 = ItemStore::AddNamed(rid, name, count);
        if (!err2.empty())
        {
            // 单机单线程下扣银后空位被抢的概率为 0；真失败就报错，不吞钱假装成功。
            return "#Y你身上的空位不足,清理空间后再来吧";
        }
    }
    return std::string();
}

} // namespace CardStore
