#include <vector>
#include "core/GameData.hpp"   // 运行时数据表（.inc 已改为从 data/tables/*.dat 装配）

#include "core/NpcShop.hpp"

#include "core/NpcShopTable.inc"
#include "core/ShopLibrary.hpp"
#include "core/MoneySignal.hpp"
#include "core/SQLiteDB.h"
#include "core/utils.hpp"
#include "core/LuaValue.hpp"
#include "core/DatabaseInit.hpp"   // U()：物品 blob 键名编码自适应
#include "core/ChildStore.hpp"
#include "core/ItemStore.hpp"
#include "Inventory.h"

#include <algorithm>
#include <random>

namespace
{

int FindFirst(const std::string& shop)
{
    for (int i = 0; i < kNpcShopItemRowCount; ++i)
        if (shop == kNpcShopItemRows[i].shop) return i;
    return -1;
}

// lua scripts-Server配置\shop\长安饰品店.lua 第 8..24 条：货架上 17 颗内丹各写死一个技能
// （浩然正气 … 乘风破浪，与 召唤兽内丹.lua 的 17 个技能同集合，但顺序不同）
const char* const kShiPinNeidanSkills[] = {
    "浩然正气", "借力打力", "隔山打牛", "暗渡陈仓", "凌波微步", "梅花三弄",
    "红颜白发", "开天辟地", "万佛朝宗", "天魔解体", "分光化影", "小楼夜哭",
    "青面獠牙", "霹雳流星", "大海无量", "祝融取火", "乘风破浪",
};
const int kShiPinNeidanSkillCount =
    (int)(sizeof(kShiPinNeidanSkills) / sizeof(kShiPinNeidanSkills[0]));

// 这件商品是「带技能的货架内丹」时返回该技能，否则 nullptr
//   lua 商店条目自带 技能 字段，生成物品时直接用，不是 物品:初始化 的随机
const char* NeidanShelfSkill(const NpcShopItemRecord& item, int index)
{
    if (!item.shop) return nullptr;
    return NpcShop::ShelfNeidanSkill(std::string(item.shop), index);
}

// lua 我的函数.lua:191-210 rank(min,max,num,sum)
std::vector<int> RankValues(int count, int total, std::mt19937& rng)
{
    std::vector<int> out;
    int remain = total;
    for (int i = 1; i <= count; ++i)
    {
        if (i < count)
        {
            int newmin = (int)(remain * 0.1);
            int newmax = (int)(remain * 0.5);
            if (total == 100 && newmin < 10) newmin = 10;
            if (total == 100 && newmax < 10) newmax = 10;
            if (newmax < newmin) newmax = newmin;
            std::uniform_int_distribution<int> dist(newmin, newmax);
            int v = dist(rng);
            out.push_back(v);
            remain -= v;
        }
        else
        {
            out.push_back(remain);
        }
    }
    return out;
}

// lua 物品.lua:433-456：孩子装备随机 3~5 条五维 + 性别限制
LuaValue BuildChildEquipData(const std::string& name, int part, std::mt19937& rng)
{
    static const char* kAttrs[] = { "气质", "内力", "智力", "耐力", "悟性" };
    std::vector<std::string> pool(kAttrs, kAttrs + 5);
    std::uniform_int_distribution<int> countDist(3, 5);
    int count = countDist(rng);
    std::vector<std::string> picked;
    for (int i = 0; i < count && !pool.empty(); ++i)
    {
        std::uniform_int_distribution<int> idx(0, (int)pool.size() - 1);
        int k = idx(rng);
        picked.push_back(pool[k]);
        pool.erase(pool.begin() + k);
    }

    // 武器总属性 100，其他部位总属性 40
    const int total = (ChildStore::EquipPart(name) == 1) ? 100 : 40;
    const std::vector<int> vals = RankValues((int)picked.size(), total, rng);

    LuaValue props = LuaValue::Tab();
    for (size_t i = 0; i < picked.size(); ++i)
        props.Set(picked[i], LuaValue::Num(vals[i]));

    LuaValue data = LuaValue::Tab();
    data.Set("装备属性", std::move(props));
    data.Set("性别", LuaValue::Str(ChildStore::EquipSexLimit(name)));
    data.Set("孩子装备", LuaValue::Bool(true));
    data.Set("部位", LuaValue::Num(part));
    return data;
}

// 背包 1..24 的空位数（孩子装备不叠，必须逐件找空格）
int CountFreeBagSlots(long long rid)
{
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str())) return 0;
    SQLiteDB::Params p;
    p.push_back(rid);
    SQLiteDB::Rows rows;
    if (!db.Query("SELECT 位置 FROM \"物品\" WHERE rid = ?", p, rows))
    {
        db.Close();
        return 0;
    }
    bool used[25] = { false };
    for (const auto& r : rows)
    {
        auto it = r.find("位置");
        if (it == r.end()) continue;
        int pos = SQLiteDB::ToInt(it->second);
        if (pos >= 1 && pos <= 24) used[pos] = true;
    }
    db.Close();
    int n = 0;
    for (int i = 1; i <= 24; ++i) if (!used[i]) ++n;
    return n;
}

} // namespace

namespace NpcShop
{

int Count(const std::string& shop)
{
    int n = 0;
    for (int i = 0; i < kNpcShopItemRowCount; ++i)
        if (shop == kNpcShopItemRows[i].shop) ++n;
    return n;
}

const NpcShopItemRecord* At(const std::string& shop, int index)
{
    const int first = FindFirst(shop);
    if (first < 0 || index < 0) return nullptr;
    int k = 0;
    for (int i = first; i < kNpcShopItemRowCount; ++i)
    {
        if (shop != kNpcShopItemRows[i].shop) break;
        if (k == index) return &kNpcShopItemRows[i];
        ++k;
    }
    return nullptr;
}

const char* ShelfNeidanSkill(const std::string& shop, int index)
{
    if (shop != "scripts/shop/长安饰品店.lua" || index < 0) return nullptr;
    const NpcShopItemRecord* item = At(shop, index);
    if (!item || !item->name || std::string(item->name) != "召唤兽内丹") return nullptr;
    int ord = 0;
    for (int i = 0; i <= index; ++i)
    {
        const NpcShopItemRecord* r = At(shop, i);
        if (r && r->name && std::string(r->name) == "召唤兽内丹") ++ord;
    }
    if (ord < 1 || ord > kShiPinNeidanSkillCount) return nullptr;
    return kShiPinNeidanSkills[ord - 1];
}

long long SilverOf(long long roleId)
{
    if (roleId <= 0) return 0;
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str())) return 0;
    SQLiteDB::Rows rows;
    if (!db.Query("SELECT \"银子\" FROM \"角色\" WHERE \"id\" = ?",
                  { (int64_t)roleId }, rows) || rows.empty())
        return 0;
    auto it = rows[0].find("银子");
    return it == rows[0].end() ? 0 : SQLiteDB::ToInt64(it->second);
}

bool Buy(long long roleId, const std::string& shop, int index, int qty,
         std::string* msg, long long* silverLeft)
{
    if (msg) msg->clear();
    if (silverLeft) *silverLeft = 0;
    if (roleId <= 0) { if (msg) *msg = "#R角色没有绑定账户，无法购买"; return false; }

    const NpcShopItemRecord* item = At(shop, index);
    if (!item) { if (msg) *msg = "#R商店里没有这件商品"; return false; }
    if (qty < 1) qty = 1;

    // 这几家店在 lua 里分别用 师贡 / 积分 / 仙玉 结算（大雁塔兑换、地宫兑换、水陆积分…），
    // 单机目前只接了银子商店：宁可明确报错，也不能拿银子当师贡扣
    if (item->currency != 0)
    {
        if (msg)
        {
            if (item->currency == 1) *msg = "#Y这家店收师贡，单机版暂未接师贡结算。";
            else if (item->currency == 2)
                *msg = std::string("#Y这家店收积分（") + (item->currencyKey ? item->currencyKey : "") +
                       "），单机版暂未接积分结算。";
            else *msg = "#Y这家店收仙玉，请用商城窗口。";
        }
        return false;
    }

    const long long total = (long long)item->price * qty;
    const long long have  = SilverOf(roleId);
    if (silverLeft) *silverLeft = have;

    // lua 商店:购买 → if 玩家.银子 >= 总价 else '#Y你的银两不足，不能购买！'
    if (have < total)
    {
        if (msg) *msg = "#Y你的银两不足，不能购买！";
        return false;
    }

    // lua 生成物品 → 玩家:添加物品_无提示(物品表)；背包满返回 '#Y空间不足'
    Inventory::Get().SetRole(roleId);
    Inventory::Get().ReloadFromDb();

    // 货架内丹：lua 商店条目的 技能 字段直接生成物品（不是 物品:初始化 随机）
    const char* shelfSkill = NeidanShelfSkill(*item, index);
    if (shelfSkill)
    {
        if (CountFreeBagSlots(roleId) < qty)
        {
            if (msg) *msg = "#Y空间不足";
            return false;
        }
        for (int k = 0; k < qty; ++k)
        {
            const int slot = ItemStore::FindFreeBagSlot(roleId);
            if (slot <= 0) { if (msg) *msg = "#Y空间不足"; return false; }

            LuaValue data = LuaValue::Tab();
            data.Set(U("名称"), LuaValue::Str(item->name));
            data.Set(U("技能"), LuaValue::Str(shelfSkill));
            const std::string err = ItemStore::AddItemAt(roleId, item->name, 1, slot, data);
            if (!err.empty())
            {
                if (msg) *msg = "#Y" + err;
                return false;
            }
            Log("[SHOP] 内丹入库 技能=%s 位置=%d\n", shelfSkill, slot);
        }
        Inventory::Get().ReloadFromDb();
    }
    else if (item->childEquip)
    {
        // lua 物品.lua:433-456：孩子装备逐件生成 3~5 条随机五维，不叠加
        if (CountFreeBagSlots(roleId) < qty)
        {
            if (msg) *msg = "#Y空间不足";
            return false;
        }
        std::mt19937 rng(std::random_device{}());
        for (int k = 0; k < qty; ++k)
        {
            const int slot = ItemStore::FindFreeBagSlot(roleId);
            if (slot <= 0) { if (msg) *msg = "#Y空间不足"; return false; }
            LuaValue data = BuildChildEquipData(item->name, item->part, rng);
            const std::string err = ItemStore::AddItemAt(
                roleId, item->name, 1, slot, data);
            if (!err.empty())
            {
                if (msg) *msg = "#Y" + err;
                return false;
            }
        }
        Inventory::Get().ReloadFromDb();
    }
    else
    {
        const std::string err = Inventory::Get().AddNamed(item->name, qty);
        if (!err.empty())
        {
            if (msg) *msg = "#Y" + err;
            return false;
        }
    }

    // 玩家:扣除银子(总价)
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        if (msg) *msg = "#R扣除银两失败（数据库打不开）";
        return false;
    }
    if (!db.Execute("UPDATE \"角色\" SET \"银子\" = \"银子\" - ? WHERE \"id\" = ? AND \"银子\" >= ?",
                    { (int64_t)total, (int64_t)roleId, (int64_t)total }))
    {
        if (msg) *msg = "#R扣除银两失败";
        return false;
    }
    MoneySignal::Touch();   // 商城/商店扣银后背包金额实时刷新

    if (silverLeft) *silverLeft = have - total;
    if (msg)
    {
        // lua：玩家:提示窗口('#Y你购买了%s个#G%s#Y,共花费%s银两。', n, t.名称, 总价)
        *msg = "#Y你购买了" + std::to_string(qty) + "个#G" + item->name +
               "#Y,共花费" + ShopFormatMoney(total) + "银两。";
    }
    return true;
}

} // namespace NpcShop
