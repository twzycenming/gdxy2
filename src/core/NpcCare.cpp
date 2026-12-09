#include "core/NpcCare.hpp"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "core/DatabaseInit.hpp"
#include "core/MoneySignal.hpp"
#include "core/RoleGrowth.hpp"
#include "core/SummonStore.hpp"
#include "SQLiteDB.h"
#include "utils.hpp"

namespace NpcCare
{

namespace
{

// 住店脚本 → 价格。价格来自各酒店 lua 的 NPC菜单 i=='1'：
//   绝大多数 玩家:扣除银子(20000)；贾老板 / 长寿村 / 王小宝 那几家不扣银子（lua 里直接 玩家:住店()）。
struct InnRow { const char* script; int price; };

const InnRow kInnRows[] = {
    { "npc/傲来国/傲来国酒店/酒店老板.lua",              20000 },
    { "npc/洛阳城/云来酒店/酒店老板.lua",                20000 },
    { "npc/洛阳城/洛阳酒楼/赵老板.lua",                  20000 },
    { "npc/洛阳城/酒馆/高御坤.lua",                      20000 },
    { "npc/长安/云来酒店/酒店老板.lua",                  20000 },
    { "npc/长安/广源酒馆/酒店老板.lua",                  20000 },
    { "npc/长安/长安酒店/酒店老板.lua",                  20000 },
    // lua 这几家只写 玩家:住店()，没有 扣除银子
    { "npc/洛阳城/云来酒店/贾老板.lua",                  0 },
    { "npc/长安/云来酒店/贾老板.lua",                    0 },
    { "npc/长寿村/长寿酒馆/酒店老板.lua",                0 },
    { "npc/长安/长安酒店/小二.lua",                      0 },
    { "npc/洛阳城/王小宝.lua",                           0 },
};

const int kInnRowCount = (int)(sizeof(kInnRows) / sizeof(kInnRows[0]));

} // namespace

// ---------------------------------------------------------------- 银子 / 师贡

long long SilverOf(long long roleId)
{
    if (roleId <= 0) return 0;
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str(), true)) return 0;
    SQLiteDB::Params p;
    p.push_back(roleId);
    SQLiteDB::Rows rows;
    long long v = 0;
    if (db.Query("SELECT 银子 FROM \"角色\" WHERE id = ?", p, rows) && !rows.empty())
    {
        auto it = rows[0].find(U("银子"));
        if (it != rows[0].end()) v = SQLiteDB::ToInt(it->second);
    }
    db.Close();
    return v;
}

bool SpendSilver(long long roleId, long long cost, long long* left)
{
    if (roleId <= 0) return false;
    if (cost <= 0) { if (left) *left = SilverOf(roleId); return true; }

    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str())) return false;
    SQLiteDB::Params p;
    p.push_back(cost);
    p.push_back(roleId);
    p.push_back(cost);
    const bool ok = db.Execute("UPDATE \"角色\" SET 银子 = 银子 - ? WHERE id = ? AND 银子 >= ?", p);
    // 注意：UPDATE 条件不满足时 SQLite 也返回成功，必须看 Changes() 才知道真扣到没有
    if (!ok || db.Changes() <= 0) { db.Close(); return false; }

    // 扣成功：把新余额读回来（界面直接读列，同时同步 blob 里的 银子 口径）
    SQLiteDB::Params q;
    q.push_back(roleId);
    SQLiteDB::Rows rows;
    long long now = 0;
    if (db.Query("SELECT 银子 FROM \"角色\" WHERE id = ?", q, rows) && !rows.empty())
    {
        auto it = rows[0].find(U("银子"));
        if (it != rows[0].end()) now = SQLiteDB::ToInt(it->second);
    }
    db.Close();
    MoneySignal::Touch();
    if (left) *left = now;
    Log("[MONEY] 扣银子 %lld → 余 %lld（rid=%lld）\n", cost, now, roleId);
    return true;
}

bool SpendShiGong(RoleInfo& role, long long n, std::string* popup)
{
    if (n <= 0) return true;
    if (!role.HasData()) return false;

    const long long roleId = role.DBNum("id");
    const long long shi = role.DataNumDefault("师贡", 0);
    const long long total = shi + SilverOf(roleId);
    if (total < n)
    {
        Log("[SHIGONG] 师贡不足：需要 %lld，师贡 %lld + 银子 %lld\n", n, shi, total - shi);
        return false;
    }

    // lua 角色_扣除师贡：先扣 师贡，扣成负数的那部分从 银子 补
    const long long useShi = (shi >= n) ? n : shi;
    const long long useSilver = n - useShi;
    if (useSilver > 0)
    {
        long long left = 0;
        if (!SpendSilver(roleId, useSilver, &left)) return false;
        role.data.Set("银子", LuaValue::Num(left));
    }
    role.data.Set("师贡", LuaValue::Num(shi - useShi));
    RoleSaveData(role, nullptr);

    Log("[SHIGONG] 扣师贡 %lld（师贡 %lld 银子 %lld）→ 余 %lld\n",
        n, useShi, useSilver, role.DataNumDefault("师贡", 0));
    if (popup)
    {
        // lua 交易.lua:383/393/396 —— 第一条固定打印「全额的师贡」，从银子补的那部分另弹一条金钱
        *popup = "#Y你扣除了" + std::to_string(n) + "师贡";
        if (useSilver > 0)
            *popup += "\n#Y你扣除了" + std::to_string(useSilver) + "金钱";
    }
    return true;
}

// ---------------------------------------------------------------- 客栈

bool IsInn(const std::string& script)
{
    for (int i = 0; i < kInnRowCount; ++i)
        if (script == kInnRows[i].script) return true;
    return false;
}

int InnPrice(const std::string& script)
{
    for (int i = 0; i < kInnRowCount; ++i)
        if (script == kInnRows[i].script) return kInnRows[i].price;
    return 0;
}

bool InnRest(RoleInfo& role, long long roleId, std::string* err)
{
    if (!role.HasData()) { if (err) *err = "角色数据为空"; return false; }

    // lua 接口:住店() —— 只回人物气血/魔法，召唤兽不动
    const long long hpMax = role.DataNumDefault("最大气血", role.DataNumDefault("气血", 0));
    const long long mpMax = role.DataNumDefault("最大魔法", role.DataNumDefault("魔法", 0));
    role.data.Set("气血", LuaValue::Num(hpMax));
    role.data.Set("魔法", LuaValue::Num(mpMax));

    if (!RoleSaveData(role, err))
    {
        Log("[INN] 住店落库失败 rid=%lld：%s\n", roleId, err ? err->c_str() : "");
        return false;
    }
    Log("[INN] 住店 rid=%lld 气血/魔法 回满 %lld/%lld\n", roleId, hpMax, mpMax);
    return true;
}

// ---------------------------------------------------------------- 钱庄

long long StoredSilver(long long roleId)
{
    if (roleId <= 0) return 0;
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str(), true)) return 0;
    SQLiteDB::Params p;
    p.push_back(roleId);
    SQLiteDB::Rows rows;
    long long v = 0;
    if (db.Query("SELECT 存银 FROM \"角色\" WHERE id = ?", p, rows) && !rows.empty())
    {
        auto it = rows[0].find(U("存银"));
        if (it != rows[0].end()) v = SQLiteDB::ToInt(it->second);
    }
    db.Close();
    return v;
}

namespace
{
// 银子/存银 一进一出：src 列 -n、dst 列 +n，读回两列写进 left*
bool MoveSilver(long long roleId, const char* src, const char* dst, long long n,
                long long* leftCash, long long* leftBank)
{
    if (roleId <= 0 || n <= 0) return false;
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str())) return false;
    char sql[256];
    std::snprintf(sql, sizeof sql,
                  "UPDATE \"角色\" SET %s = %s - ?, %s = %s + ? WHERE id = ? AND %s >= ?",
                  src, src, dst, dst, src);
    // 参数顺序按 SQL 里 ? 出现次序重排
    SQLiteDB::Params q;
    q.push_back(n);        // src - ?
    q.push_back(n);        // dst + ?
    q.push_back(roleId);   // id = ?
    q.push_back(n);        // src >= ?
    const bool ok = db.Execute(sql, q);
    if (!ok || db.Changes() <= 0) { db.Close(); return false; }

    SQLiteDB::Params r;
    r.push_back(roleId);
    SQLiteDB::Rows rows;
    long long cash = 0, bank = 0;
    if (db.Query("SELECT 银子, 存银 FROM \"角色\" WHERE id = ?", r, rows) && !rows.empty())
    {
        auto ic = rows[0].find(U("银子"));
        auto ib = rows[0].find(U("存银"));
        if (ic != rows[0].end()) cash = SQLiteDB::ToInt(ic->second);
        if (ib != rows[0].end()) bank = SQLiteDB::ToInt(ib->second);
    }
    db.Close();
    MoneySignal::Touch();
    if (leftCash) *leftCash = cash;
    if (leftBank) *leftBank = bank;
    Log("[BANK] %s %lld → 现金 %lld 存银 %lld（rid=%lld）\n", dst, n, cash, bank, roleId);
    return true;
}
} // namespace

bool DepositSilver(long long roleId, long long n, long long* leftCash, long long* leftBank)
{
    return MoveSilver(roleId, "银子", "存银", n, leftCash, leftBank);
}

bool WithdrawSilver(long long roleId, long long n, long long* leftCash, long long* leftBank)
{
    return MoveSilver(roleId, "存银", "银子", n, leftCash, leftBank);
}

// ---------------------------------------------------------------- 超级巫医

namespace
{
// lua 召唤:取巫医消耗 用的 气血/魔法：存档里 -1 = 没存过（视作满）
int CurHp(const SummonStore::Summon& s, const SummonStore::Stats& st)
{
    return (s.hp >= 0) ? s.hp : st.maxHp;
}
int CurMp(const SummonStore::Summon& s, const SummonStore::Stats& st)
{
    return (s.mp >= 0) ? s.mp : st.maxMp;
}
} // namespace

bool HasActiveSummon(long long roleId)
{
    std::vector<SummonStore::Summon> list;
    if (!SummonStore::LoadAll(roleId, list)) return false;
    for (const auto& s : list)
        if (s.active) return true;
    return false;
}

long long HealerCost(long long roleId, bool onlyActive, int* count)
{
    std::vector<SummonStore::Summon> list;
    if (!SummonStore::LoadAll(roleId, list)) { if (count) *count = 0; return 0; }

    long long sum = 0;
    int n = 0;
    for (const auto& s : list)
    {
        if (onlyActive && !s.active) continue;
        SummonStore::Stats st;
        if (!SummonStore::ComputeStats(s, &st)) continue;
        const int hp = CurHp(s, st);
        const int mp = CurMp(s, st);
        // lua: ceil((最大气血-气血)/100 + (最大魔法-魔法)/100 + (100-忠诚)*450)
        const double cost = ((double)(st.maxHp - hp)) / 100.0
                          + ((double)(st.maxMp - mp)) / 100.0
                          + ((100 - s.loyalty) * 450.0);
        if (cost > 0) sum += (long long)std::ceil(cost);
        ++n;
    }
    if (count) *count = n;
    return sum;
}

int HealSummons(long long roleId, bool onlyActive)
{
    std::vector<SummonStore::Summon> list;
    if (!SummonStore::LoadAll(roleId, list)) return 0;

    int healed = 0;
    for (const auto& s : list)
    {
        if (onlyActive && !s.active) continue;
        SummonStore::Stats st;
        if (!SummonStore::ComputeStats(s, &st)) continue;
        // lua 召唤:超级巫医()：气血/魔法回满、忠诚 100
        if (SummonStore::SaveBattleState(roleId, s.nid, st.maxHp, st.maxHp,
                                         st.maxMp, st.maxMp, 100))
        {
            ++healed;
            Log("[HEALER] 治疗 %s 血%d→%d 法%d→%d 忠诚%d→100\n",
                s.name.c_str(), CurHp(s, st), st.maxHp, CurMp(s, st), st.maxMp, s.loyalty);
        }
        else
            Log("[HEALER] 治疗落库失败 %s\n", s.nid.c_str());
    }
    return healed;
}

} // namespace NpcCare
