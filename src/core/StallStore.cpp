#include "core/StallStore.hpp"

#include <algorithm>
#include <climits>
#include <cstdio>

#include "core/DatabaseInit.hpp"
#include "core/ItemLibrary.hpp"
#include "core/ItemStore.hpp"
#include "core/MoneySignal.hpp"
#include "core/SummonStore.hpp"
#include "core/LuaValue.hpp"

namespace
{
LuaValue Clone(const LuaValue& v)
{
    switch (v.type)
    {
    case LuaValue::Type::Nil: return LuaValue::Nil();
    case LuaValue::Type::Bool: return LuaValue::Bool(v.b);
    case LuaValue::Type::Number:
        return v.isfloat ? LuaValue::Float(v.fval) : LuaValue::Num(v.num);
    case LuaValue::Type::String: return LuaValue::Str(v.str);
    case LuaValue::Type::Array:
    {
        LuaValue a = LuaValue::Arr();
        if (v.arr)
            for (const auto& x : *v.arr) a.arr->push_back(Clone(x));
        return a;
    }
    case LuaValue::Type::Table:
    {
        LuaValue t = LuaValue::Tab();
        if (v.tab)
            for (const auto& kv : *v.tab) t.tab->emplace(kv.first, Clone(kv.second));
        return t;
    }
    }
    return LuaValue::Nil();
}

LuaValue& StallTable(RoleInfo& role, bool create)
{
    static LuaValue nil;
    if (!role.HasData()) return nil;
    if (!role.data.Has(U("摆摊")))
    {
        if (!create) return nil;
        role.data.Set(U("摆摊"), LuaValue::Tab());
    }
    return role.data[U("摆摊")];
}

const LuaValue* StallTable(const RoleInfo& role)
{
    if (!role.HasData() || !role.data.Has(U("摆摊"))) return nullptr;
    return &role.data[U("摆摊")];
}

const LuaValue* Field(const LuaValue& tab, const char* key)
{
    if (tab.type != LuaValue::Type::Table || !tab.tab) return nullptr;
    auto it = tab.tab->find(U(key));
    return it == tab.tab->end() ? nullptr : &it->second;
}

bool Truthy(const LuaValue* v)
{
    if (!v) return false;
    if (v->type == LuaValue::Type::Bool) return v->b;
    if (v->type == LuaValue::Type::Number) return v->num != 0;
    if (v->type == LuaValue::Type::String) return !v->str.empty();
    return v->type != LuaValue::Type::Nil;
}

bool SaveStall(RoleInfo& role)
{
    return SaveRoleData(role.DBNum("id"), role.data);
}

long long SilverOf(const RoleInfo& role)
{
    return role.DBNum("银子");
}

bool SetSilver(RoleInfo& role, long long v)
{
    if (v < 0) v = 0;
    if (!SaveRoleField(role.DBNum("id"), U("银子"), (int64_t)v)) return false;
    role.row[U("银子")] = (int64_t)v;
    MoneySignal::Touch();
    return true;
}

bool HasBoolField(const LuaValue& data, const char* key)
{
    if (data.type != LuaValue::Type::Table || !data.tab) return false;
    auto it = data.tab->find(U(key));
    if (it == data.tab->end()) return false;
    return Truthy(&it->second);
}

void AddRecord(RoleInfo& role, int type, long long total, long long player, int count,
               const std::string& name)
{
    LuaValue& st = StallTable(role, true);
    if (st.type != LuaValue::Type::Table) return;
    LuaValue rec = LuaValue::Tab();
    rec.Set(U("类型"), LuaValue::Num(type));
    rec.Set(U("总价"), LuaValue::Num(total));
    rec.Set(U("玩家"), LuaValue::Num(player));
    rec.Set(U("数量"), LuaValue::Num(count));
    rec.Set(U("名称"), LuaValue::Str(name));
    LuaValue arr = LuaValue::Arr();
    arr.Add(std::move(rec));
    const LuaValue* old = Field(st, "记录");
    if (old && old->type == LuaValue::Type::Array && old->arr)
        for (const auto& v : *old->arr) arr.arr->push_back(Clone(v));
    // 保留最近 40 条
    while (arr.arr->size() > 40) arr.arr->pop_back();
    st.Set(U("记录"), std::move(arr));
}

long long PriceMapGet(const LuaValue& st, const char* mapKey, const std::string& nid)
{
    const LuaValue* m = Field(st, mapKey);
    if (!m || m->type != LuaValue::Type::Table || !m->tab) return 0;
    auto it = m->tab->find(nid);
    if (it == m->tab->end()) return 0;
    const LuaValue& v = it->second;
    return v.type == LuaValue::Type::Number ? v.num : 0;
}

void PriceMapSet(RoleInfo& role, const char* mapKey, const std::string& nid, long long price)
{
    LuaValue& st = StallTable(role, true);
    LuaValue m = LuaValue::Tab();
    const LuaValue* old = Field(st, mapKey);
    if (old && old->type == LuaValue::Type::Table && old->tab)
        for (const auto& kv : *old->tab) m.tab->emplace(kv.first, Clone(kv.second));
    if (price > 0) m.tab->emplace(nid, LuaValue::Num(price));
    else m.tab->erase(nid);
    st.Set(U(mapKey), std::move(m));
}
} // namespace

namespace StallStore
{
const std::vector<RecycleGroup>& RecycleList()
{
    static const std::vector<RecycleGroup> kList = {
        { "不限制属性物品", { "一阶仙器", "4-8级炼妖石", "9-12级炼妖石", "13级炼妖石", "一级宝石", "宝石精华", "三清丹" } },
        { "最近收购列表", {} },
        { "原料", { "血玲珑", "九彩云龙珠(低)", "九彩云龙珠(中)", "九彩云龙珠(高)", "内丹精华",
                   "落魂砂(低)", "落魂砂(中)", "落魂砂(高)" } },
        { "培养物品", { "灵兽要诀", "万兽要诀", "圣兽要诀", "终极技能修炼丹", "凝精聚气丹",
                      "龙凤石", "高级金柳露", "超级金柳露", "九转易筋丸", "龙之骨", "龙涎丸", "混元丹",
                      "变色丹", "超级变色丹", "超级元气丹" } },
        { "合成物品", { "天书残卷第一卷", "天书残卷第二卷", "天书残卷第三卷", "天书残卷第四卷",
                      "天书残卷第五卷", "天书残卷第六卷", "天书残卷第七卷", "天书残卷第八卷",
                      "天书残卷第九卷", "天书残卷第十卷", "珍稀神兽碎片", "神兽碎片" } },
        { "矿石", { "千年寒铁", "天外飞石", "盘古精铁", "补天神石" } },
        { "高级培养", { "六魂之玉", "无量琉璃", "悔梦石", "神兵石" } },
        { "百分比药", { "千年熊胆", "仙鹿茸", "海蓝石", "修罗玉", "夜叉石" } },
        { "双加药", { "清风白雪", "白露为霜", "红雪散", "孔雀明王羽" } },
        { "生育用品", { "子母河水", "落婴果" } },
        { "引导物品", { "玉佩", "戒指", "三字经", "千字文", "鬼谷子", "六韬三略", "内功心法",
                      "百年雪莲", "百年茯苓", "百年何首乌" } },
        { "培养用品", { "猕猴桃", "无字天书", "启元丹", "点金石", "毓秀石" } },
        { "学习用品", { "琴谱", "诗经", "剑诀", "孙子兵法" } },
        { "挖宝", { "见闻录", "高级藏宝图", "指南录", "超级藏宝图" } },
        { "变身卡", { "返老还童丹", "五叶卡", "垂云叟卡", "颜如玉卡", "浪淘沙卡", "范式之魂卡",
                    "精卫卡", "迦楼罗王卡", "冥灵妃子卡", "年卡", "画中仙卡", "龙马卡", "吉祥果卡",
                    "金不换卡", "画皮娘子卡", "松鼠卡", "当康卡", "赭炎卡", "孔雀明王卡", "剑精灵卡",
                    "狮蝎卡", "小牛魔王卡", "哥俩好卡" } },
        { "属性卡", { "五叶属性卡", "垂云叟属性卡", "颜如玉属性卡", "浪淘沙属性卡", "范式之魂属性卡",
                    "精卫属性卡", "迦楼罗王属性卡", "冥灵妃子属性卡", "年属性卡", "画中仙属性卡",
                    "龙马属性卡", "吉祥果属性卡", "金不换属性卡", "画皮娘子属性卡", "松鼠属性卡",
                    "当康属性卡", "赭炎属性卡", "孔雀明王属性卡", "剑精灵属性卡", "狮蝎属性卡",
                    "小牛魔王属性卡", "哥俩好属性卡" } },
    };
    return kList;
}

bool IsOpen(const RoleInfo& role)
{
    const LuaValue* st = StallTable(role);
    if (!st) return false;
    return Truthy(Field(*st, "开"));
}

bool Open(RoleInfo& role, std::string* msg)
{
    if (msg) msg->clear();
    if (IsOpen(role))
    {
        if (msg) *msg = "#Y摆摊失败";
        return false;
    }
    const long long mapId = role.DataHas("地图") ? role.DBNum("地图") : 0;
    // lua 摆摊出摊：地图 1001(长安) / 1236(长安城) 以外的场景提示
    if (mapId != 0 && mapId != 1001 && mapId != 1236)
    {
        if (msg) *msg = "#R这里不准摆摊";
        return false;
    }
    LuaValue st = LuaValue::Tab();
    st.Set(U("开"), LuaValue::Bool(true));
    st.Set(U("名称"), LuaValue::Str("商店"));
    st.Set(U("广告"), LuaValue::Str("该玩家很懒，什么都没留下"));
    st.Set(U("收购"), LuaValue::Arr());
    st.Set(U("记录"), LuaValue::Arr());
    st.Set(U("物品单价"), LuaValue::Tab());
    st.Set(U("召唤单价"), LuaValue::Tab());
    role.data.Set(U("摆摊"), std::move(st));
    if (!SaveStall(role))
    {
        if (msg) *msg = "#Y摆摊失败";
        return false;
    }
    return true;
}

void Close(RoleInfo& role)
{
    if (!role.HasData() || !role.data.Has(U("摆摊"))) return;
    LuaValue& st = role.data[U("摆摊")];
    st.Set(U("开"), LuaValue::Bool(false));
    st.Set(U("收购"), LuaValue::Arr());
    SaveStall(role);
}

std::string StallName(const RoleInfo& role)
{
    const LuaValue* st = StallTable(role);
    if (!st) return "商店";
    const LuaValue* v = Field(*st, "名称");
    return (v && v->type == LuaValue::Type::String && !v->str.empty()) ? v->str : "商店";
}

bool Rename(RoleInfo& role, const std::string& name)
{
    if (!IsOpen(role) || name.empty()) return false;
    LuaValue& st = StallTable(role, true);
    st.Set(U("名称"), LuaValue::Str(name));
    return SaveStall(role);
}

std::string Ad(const RoleInfo& role)
{
    const LuaValue* st = StallTable(role);
    if (!st) return "该玩家很懒，什么都没留下";
    const LuaValue* v = Field(*st, "广告");
    return v && v->type == LuaValue::Type::String ? v->str : std::string("该玩家很懒，什么都没留下");
}

bool SetAd(RoleInfo& role, const std::string& ad, std::string* err)
{
    if (err) err->clear();
    // lua：F14 宽度 / 7 <= 60，即 30 个中文/60 个英文
    int width = 0;
    for (size_t i = 0; i < ad.size(); )
    {
        unsigned char c = (unsigned char)ad[i];
        int n = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
        width += (n == 1 ? 7 : 14);
        i += n;
    }
    if (width / 7 > 60)
    {
        if (err) *err = "#Y请限制在30个中文(60个英文)内。";
        return false;
    }
    LuaValue& st = StallTable(role, true);
    st.Set(U("广告"), LuaValue::Str(ad));
    if (!SaveStall(role)) return false;
    return true;
}

long long Silver(const RoleInfo& role)
{
    return SilverOf(role);
}

bool HasBuyOrders(const RoleInfo& role)
{
    const LuaValue* st = StallTable(role);
    if (!st) return false;
    const LuaValue* buys = Field(*st, "收购");
    return buys && buys->type == LuaValue::Type::Array && buys->arr && !buys->arr->empty();
}

Snapshot TakeSnapshot(RoleInfo& role)
{
    Snapshot out;
    out.open = IsOpen(role);
    out.roleName = role.DBStr("名称");
    out.faceShape = (int)role.DBNum("外形");
    out.stallName = StallName(role);
    out.ad = Ad(role);
    out.silver = SilverOf(role);

    const LuaValue* st = StallTable(role);
    const long long rid = role.DBNum("id");

    if (IsOpen(role) && st)
    {
        // 出售页道具网格对齐 lua 摆摊盘点.lua 道具网格:打开 → 角色_物品列表：
        //   加载角色背包全部道具（含未上架、单价为 0 的），选中后再输入单价点上架。
        //   之前这里只保留「已有单价」的物品，导致新摆摊时背包里明明有道具却显示空网格，
        //   也就无法选中/点上架。
        std::vector<DbItem> bag;
        ItemStore::LoadBag(rid, bag);
        std::sort(bag.begin(), bag.end(), [](const DbItem& a, const DbItem& b) { return a.pos < b.pos; });
        for (const auto& it : bag)
        {
            const long long price = PriceMapGet(*st, "物品单价", it.nid);
            SaleItem s;
            s.nid = it.nid;
            s.name = it.name;
            s.count = it.count;
            s.price = price;
            s.summon = false;
            out.items.push_back(s);
        }
        // 出售召唤兽：同样对齐 lua 召唤网格:打开 → 角色_召唤列表，加载全部召唤兽
        std::vector<SummonStore::Summon> sums;
        SummonStore::LoadAll(rid, sums);
        for (const auto& s : sums)
        {
            const long long price = PriceMapGet(*st, "召唤单价", s.nid);
            SaleItem si;
            si.nid = s.nid;
            si.name = s.name.empty() ? s.originName : s.name;
            si.count = 1;
            si.price = price;
            si.summon = true;
            si.shape = s.shape;
            si.originShape = s.originShape;
            out.summons.push_back(si);
        }
        // 收购
        if (const LuaValue* buys = Field(*st, "收购"); buys && buys->type == LuaValue::Type::Array && buys->arr)
        {
            for (const auto& v : *buys->arr)
            {
                BuyOrder b;
                const LuaValue* n = Field(v, "名称");
                b.name = n && n->type == LuaValue::Type::String ? n->str : "";
                const LuaValue* p = Field(v, "单价");
                b.unitPrice = p && p->type == LuaValue::Type::Number ? p->num : 0;
                const LuaValue* c = Field(v, "数量");
                b.count = c && c->type == LuaValue::Type::Number ? (int)c->num : 0;
                out.buys.push_back(b);
            }
        }
        out.prepaid = out.prepaid; // recompute below
        for (const auto& b : out.buys) out.prepaid += b.unitPrice * b.count;
        // 记录
        if (const LuaValue* recs = Field(*st, "记录"); recs && recs->type == LuaValue::Type::Array && recs->arr)
        {
            for (const auto& v : *recs->arr)
            {
                Record r;
                const LuaValue* t = Field(v, "类型");
                r.type = t && t->type == LuaValue::Type::Number ? (int)t->num : 1;
                const LuaValue* total = Field(v, "总价");
                r.total = total && total->type == LuaValue::Type::Number ? total->num : 0;
                const LuaValue* player = Field(v, "玩家");
                r.player = player && player->type == LuaValue::Type::Number ? player->num : 0;
                const LuaValue* cnt = Field(v, "数量");
                r.count = cnt && cnt->type == LuaValue::Type::Number ? (int)cnt->num : 0;
                const LuaValue* nm = Field(v, "名称");
                r.name = nm && nm->type == LuaValue::Type::String ? nm->str : "";
                out.records.push_back(r);
            }
        }
    }
    return out;
}

bool SetItemPrice(RoleInfo& role, const std::string& nid, long long price, std::string* msg)
{
    if (msg) msg->clear();
    if (!IsOpen(role)) return false;
    if (price <= 0 || price >= kMaxPrice)
    {
        if (msg) *msg = "#Y商品单价必须大于0并且总价不能超过4亿。";
        return false;
    }
    std::vector<DbItem> bag;
    ItemStore::LoadBag(role.DBNum("id"), bag);
    const DbItem* target = nullptr;
    for (const auto& it : bag)
        if (it.nid == nid) { target = &it; break; }
    if (!target) return false;
    if (HasBoolField(target->data, "禁止交易"))
    {
        if (msg) *msg = "#R这件物品不能出售";
        return false;
    }
    const long long old = [&]() {
        const LuaValue* st = StallTable(role);
        return st ? PriceMapGet(*st, "物品单价", nid) : 0;
    }();
    PriceMapSet(role, "物品单价", nid, price);
    if (!SaveStall(role)) return false;
    if (msg)
    {
        if (old > 0)
        {
            char buf[256];
            std::snprintf(buf, sizeof buf, "#Y你把#G%s#Y的单价修改成了%lld#Y两", target->name.c_str(), price);
            *msg = buf;
        }
        else
        {
            char buf[256];
            std::snprintf(buf, sizeof buf, "#Y你把#G%s#Y上架了，单价为%lld#Y两", target->name.c_str(), price);
            *msg = buf;
        }
    }
    return true;
}

bool SetSummonPrice(RoleInfo& role, const std::string& nid, long long price, std::string* msg)
{
    if (msg) msg->clear();
    if (!IsOpen(role)) return false;
    if (price <= 0 || price >= kMaxPrice)
    {
        if (msg) *msg = "#Y商品单价必须大于0并且总价不能超过4亿。";
        return false;
    }
    std::vector<SummonStore::Summon> list;
    SummonStore::LoadAll(role.DBNum("id"), list);
    const SummonStore::Summon* target = nullptr;
    for (const auto& s : list)
        if (s.nid == nid) { target = &s; break; }
    if (!target) return false;
    if (target->active || target->watching)
    {
        if (msg) *msg = target->active ? "#R参战中的召唤兽不能出售" : "#R这个召唤兽不能出售";
        return false;
    }
    const long long old = [&]() {
        const LuaValue* st = StallTable(role);
        return st ? PriceMapGet(*st, "召唤单价", nid) : 0;
    }();
    PriceMapSet(role, "召唤单价", nid, price);
    if (!SaveStall(role)) return false;
    if (msg)
    {
        char buf[256];
        if (old > 0)
            std::snprintf(buf, sizeof buf, "#Y你把#G%s#Y的价格修改成了%lld#Y两", target->name.c_str(), price);
        else
            std::snprintf(buf, sizeof buf, "#Y你把#G%s#Y上架了，价格为%lld#Y两", target->name.c_str(), price);
        *msg = buf;
    }
    return true;
}

bool ClearPrice(RoleInfo& role, const std::string& nid, bool summon, std::string* msg)
{
    if (msg) msg->clear();
    if (!IsOpen(role)) return false;
    PriceMapSet(role, summon ? "召唤单价" : "物品单价", nid, 0);
    return SaveStall(role);
}

long long Prepaid(const RoleInfo& role)
{
    const LuaValue* st = StallTable(role);
    if (!st) return 0;
    const LuaValue* buys = Field(*st, "收购");
    if (!buys || buys->type != LuaValue::Type::Array || !buys->arr) return 0;
    long long total = 0;
    for (const auto& v : *buys->arr)
    {
        const LuaValue* p = Field(v, "单价");
        const LuaValue* c = Field(v, "数量");
        total += (p && p->type == LuaValue::Type::Number ? p->num : 0) *
                 (c && c->type == LuaValue::Type::Number ? c->num : 0);
    }
    return total;
}

bool AddBuyOrder(RoleInfo& role, const std::string& name, long long unitPrice, int count, std::string* msg)
{
    if (msg) msg->clear();
    if (!IsOpen(role)) return false;
    if (name.empty() || unitPrice <= 0 || count <= 0 || unitPrice >= kMaxPrice)
    {
        if (msg) *msg = "#Y请先输入正确的收购信息！";
        return false;
    }
    if (unitPrice * count > SilverOf(role) - Prepaid(role))
    {
        if (msg) *msg = "#Y你身上的现金已经不能满足所有的收购需求。";
        return false;
    }
    LuaValue& st = StallTable(role, true);
    // 收购列表是数组（LuaValue::Arr），之前误写成 Tab() 导致 buys.arr 为空，
    // 点「收购」上架时 buys.arr->size()/push_back 空指针崩溃（APPCRASH 0xC0000005）。
    LuaValue buys = LuaValue::Arr();
    const LuaValue* old = Field(st, "收购");
    if (old && old->type == LuaValue::Type::Array && old->arr)
        for (const auto& v : *old->arr) buys.arr->push_back(Clone(v));
    if ((int)buys.arr->size() >= kMaxBuyOrders)
    {
        if (msg) *msg = "#Y你的收购货架满了，不能再设置收购信息了。";
        return false;
    }
    bool merged = false;
    for (auto& v : *buys.arr)
    {
        const LuaValue* n = Field(v, "名称");
        const LuaValue* p = Field(v, "单价");
        if (n && p && n->type == LuaValue::Type::String && n->str == name &&
            p->type == LuaValue::Type::Number && p->num == unitPrice)
        {
            const LuaValue* c = Field(v, "数量");
            const int cur = c && c->type == LuaValue::Type::Number ? (int)c->num : 0;
            v.Set(U("数量"), LuaValue::Num(cur + count));
            merged = true;
            break;
        }
    }
    if (!merged)
    {
        LuaValue b = LuaValue::Tab();
        b.Set(U("名称"), LuaValue::Str(name));
        b.Set(U("单价"), LuaValue::Num(unitPrice));
        b.Set(U("数量"), LuaValue::Num(count));
        buys.arr->push_back(std::move(b));
    }
    st.Set(U("收购"), std::move(buys));
    if (!SaveStall(role)) return false;
    if (msg)
    {
        char buf[256];
        std::snprintf(buf, sizeof buf, "#Y你收购的#G%s#Y上架了，收购单价为%lld#Y两。", name.c_str(), unitPrice);
        *msg = buf;
    }
    return true;
}

bool RemoveBuyOrder(RoleInfo& role, int index, std::string* msg)
{
    if (msg) msg->clear();
    if (!IsOpen(role)) return false;
    LuaValue& st = StallTable(role, true);
    const LuaValue* old = Field(st, "收购");
    if (!old || old->type != LuaValue::Type::Array || !old->arr) return false;
    if (index < 0 || index >= (int)old->arr->size()) return false;
    LuaValue arr = LuaValue::Arr();
    for (int i = 0; i < (int)old->arr->size(); ++i)
        if (i != index) arr.arr->push_back(Clone((*old->arr)[i]));
    st.Set(U("收购"), std::move(arr));
    return SaveStall(role);
}

std::vector<SaleItem> SellableItems(const RoleInfo& role, const std::string& orderName)
{
    std::vector<SaleItem> out;
    std::vector<DbItem> bag;
    ItemStore::LoadBag(role.DBNum("id"), bag);
    std::sort(bag.begin(), bag.end(), [](const DbItem& a, const DbItem& b) { return a.pos < b.pos; });
    for (const auto& it : bag)
    {
        bool match = (it.name == orderName);
        // 回收库聚合名称匹配（一阶仙器 / 炼妖石等级段 / 九彩云龙珠 / 落魂砂）
        if (!match && orderName == "一阶仙器" && HasBoolField(it.data, "仙器"))
        {
            auto t = it.data.tab->find(U("阶数"));
            match = t != it.data.tab->end() && t->second.AsNum() == 1;
        }
        if (!match && (orderName == "4-8级炼妖石" || orderName == "9-12级炼妖石" || orderName == "13级炼妖石"))
        {
            auto has = it.data.tab ? it.data.tab->find(U("炼妖石")) : LuaTable::iterator();
            if (it.data.tab && has != it.data.tab->end() && Truthy(&has->second))
            {
                auto lv = it.data.tab->find(U("等级"));
                const int level = lv != it.data.tab->end() ? (int)lv->second.AsNum() : 0;
                if (orderName == "4-8级炼妖石") match = level >= 4 && level <= 8;
                else if (orderName == "9-12级炼妖石") match = level >= 9 && level <= 12;
                else match = level == 13;
            }
        }
        if (!match && orderName == "一级宝石" && HasBoolField(it.data, "宝石"))
        {
            auto lv = it.data.tab ? it.data.tab->find(U("等级")) : LuaTable::iterator();
            match = it.data.tab && lv != it.data.tab->end() && lv->second.AsNum() == 1;
        }
        if (!match && orderName.find("云龙珠(") != std::string::npos && it.name == "九彩云龙珠")
        {
            const int want = orderName.find("低") != std::string::npos ? 130
                           : orderName.find("中") != std::string::npos ? 150 : 165;
            auto v = it.data.tab ? it.data.tab->find(U("价值")) : LuaTable::iterator();
            match = it.data.tab && v != it.data.tab->end() && v->second.AsNum() == want;
        }
        if (!match && orderName.find("落魂砂(") != std::string::npos && it.name == "落魂砂")
        {
            const int want = orderName.find("低") != std::string::npos ? 100
                           : orderName.find("中") != std::string::npos ? 125 : 150;
            auto v = it.data.tab ? it.data.tab->find(U("价值")) : LuaTable::iterator();
            match = it.data.tab && v != it.data.tab->end() && v->second.AsNum() == want;
        }
        if (!match) continue;
        SaleItem s;
        s.nid = it.nid;
        s.name = it.name;
        s.count = it.count;
        s.summon = false;
        out.push_back(s);
    }
    return out;
}

bool SellToBuyOrder(RoleInfo& role, int orderIndex, const std::string& nid, int count, std::string* msg)
{
    if (msg) msg->clear();
    if (!IsOpen(role)) return false;
    LuaValue& st = StallTable(role, true);
    const LuaValue* buys = Field(st, "收购");
    if (!buys || buys->type != LuaValue::Type::Array || !buys->arr) return false;
    if (orderIndex < 0 || orderIndex >= (int)buys->arr->size()) return false;
    const LuaValue& order = (*buys->arr)[orderIndex];
    const LuaValue* name = Field(order, "名称");
    const LuaValue* price = Field(order, "单价");
    const LuaValue* left = Field(order, "数量");
    if (!name || !price || !left) return false;
    if (count <= 0 || count > left->AsNum())
    {
        if (msg) *msg = "#Y超出对方收购的数量。";
        return false;
    }
    const long long total = price->AsNum() * count;
    if (total > SilverOf(role))
    {
        if (msg) *msg = "#Y对方身上没有那么多银两。";
        return false;
    }
    std::vector<DbItem> bag;
    ItemStore::LoadBag(role.DBNum("id"), bag);
    const DbItem* target = nullptr;
    for (const auto& it : bag)
        if (it.nid == nid) { target = &it; break; }
    if (!target || target->count < count)
    {
        if (msg) *msg = "#Y你没有那么多道具！";
        return false;
    }
    if (target->count == count) ItemStore::Delete(nid);
    else ItemStore::UpdateCount(nid, target->count - count);

    const int remain = (int)left->AsNum() - count;
    LuaValue arr = LuaValue::Arr();
    for (int i = 0; i < (int)buys->arr->size(); ++i)
    {
        if (i == orderIndex)
        {
            if (remain > 0)
            {
                LuaValue nv = LuaValue::Tab();
                nv.Set(U("名称"), LuaValue::Str(name->str));
                nv.Set(U("单价"), LuaValue::Num(price->num));
                nv.Set(U("数量"), LuaValue::Num(remain));
                arr.arr->push_back(std::move(nv));
            }
        }
        else arr.arr->push_back(Clone((*buys->arr)[i]));
    }
    st.Set(U("收购"), std::move(arr));
    AddRecord(role, 2, total, role.DBNum("id") + 10000000LL, count, target->name);
    SetSilver(role, SilverOf(role) - total);
    SaveStall(role);
    if (msg)
    {
        char buf[256];
        std::snprintf(buf, sizeof buf, "#Y你出售了#R%d#Y个#G%s#Y，获得了%lld#Y两。",
                      count, target->name.c_str(), total);
        *msg = buf;
    }
    return true;
}

Snapshot Browse(const RoleInfo& role)
{
    // lua 角色_摆摊查看出售/收购：只把已标价上架（单价>0）的背包物品/召唤兽返回给查看购买窗口；
    // 摆摊盘点的出售页则要显示全部背包物品（见 TakeSnapshot），两者口径分开。
    Snapshot out = TakeSnapshot(const_cast<RoleInfo&>(role));
    out.items.erase(std::remove_if(out.items.begin(), out.items.end(),
        [](const SaleItem& s) { return s.price <= 0; }), out.items.end());
    out.summons.erase(std::remove_if(out.summons.begin(), out.summons.end(),
        [](const SaleItem& s) { return s.price <= 0; }), out.summons.end());
    return out;
}
} // namespace StallStore