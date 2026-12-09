#include <vector>
#include "core/GameData.hpp"   // 运行时数据表（.inc 已改为从 data/tables/*.dat 装配）

// SummonStore.cpp
//  对齐 lua：
//   · 对象\召唤\召唤.lua:185-214 取存档数据 —— 外形/原名/等级/获得时间/丢弃时间进列，
//     其余非默认字段进「数据」blob（cmsgpack）
//   · 沙盒\接口.lua:84-119 生成召唤 —— 名称/原名/名称颜色/技能格子/领悟技能/原形
//   · 对象\角色\召唤.lua:104 召唤_添加 —— 数量上限 10 + 转生*3
//   · 战斗\对象\对象.lua:1037 指令_捕捉 —— 目标原名查召唤库，五项随机后生成
#include "core/SummonStore.hpp"

#include "DatabaseInit.hpp"
#include "LuaValue.hpp"
#include "SQLiteDB.h"
#include "SummonData.h"
#include "core/ItemStore.hpp"
#include "core/MoneySignal.hpp"
#include "core/NpcCare.hpp"        // SpendSilver：飞升第3次 500W / 换造型 100W
#include "core/MountControl.hpp"   // 坐骑管制：用药上限要按「刷新属性」后的最大值
#include "core/SummonUsableItems.hpp"
#include "res/PpPalette.h"
#include "utils.hpp"
#include "war/BattleItems.h"
#include "war/Inventory.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "core/SummonExpTable.inc"

namespace {
// 元气丹/超级元气丹：lua 数据库/召唤库.lua 的 元气提升
struct SummonYuanqiRow
{
    const char* name;
    float       gain;
};
#include "SummonYuanqiTable.inc"

// 内丹经验：lua 数据库/经验库.lua 的 内丹经验库（索引 1 = 1 级）
#include "NeidanExpTable.inc"

long long NeidanExpNeed(int level)
{
    if (level <= 0) level = 1;
    const int n = (int)kNeidanExpTable.size();
    if (level > n) return 99999999LL;
    return kNeidanExpTable[level - 1];
}

float SummonYuanqiGain(const std::string& name)
{
    const int n = (int)kSummonYuanqiTable.size();
    for (int i = 0; i < n; ++i)
        if (name == kSummonYuanqiTable[i].name) return kSummonYuanqiTable[i].gain;
    return 0.0f;
}

} // namespace

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <functional>

namespace {

LuaValue UnpackOf(const SQLiteDB::Row& r, const char* k)
{
    auto it = r.find(U(k));
    if (it == r.end()) return LuaValue::Nil();
    const SQLiteDB::Blob blob = SQLiteDB::ToBlob(it->second);
    if (blob.empty()) return LuaValue::Nil();
    return LuaValue::Unpack(blob);
}

long long DataInt(const LuaValue& d, const char* k, long long def = 0)
{
    if (!d.Has(k)) return def;
    const LuaValue& v = d[U(k)];
    // lua 存档里的数字是 double，解包后是 isfloat=true 的 Number；
    // 之前直接取 v.num 会把 double 的位模式当整数（如 转生 1.0 → 4660563708328542208），
    // 转生/潜力/四维/气血这些整数字段全都读错，这里统一按 isfloat 分派。
    if (v.type == LuaValue::Type::Number) return v.isfloat ? (long long)v.fval : v.num;
    if (v.type == LuaValue::Type::String && !v.str.empty()) return std::atoll(v.str.c_str());
    if (v.type == LuaValue::Type::Bool) return v.b ? 1 : 0;
    return def;
}

double DataNum(const LuaValue& d, const char* k, double def = 0.0)
{
    if (!d.Has(k)) return def;
    const LuaValue& v = d[U(k)];
    if (v.type == LuaValue::Type::Number) return v.isfloat ? v.fval : (double)v.num;
    if (v.type == LuaValue::Type::String && !v.str.empty()) return std::atof(v.str.c_str());
    return def;
}

bool DataBool(const LuaValue& d, const char* k, bool def = false)
{
    if (!d.Has(k)) return def;
    const LuaValue& v = d[U(k)];
    if (v.type == LuaValue::Type::Bool) return v.b;
    if (v.type == LuaValue::Type::Number) return v.num != 0;
    return def;
}

void ReadStrArray(const LuaValue& d, const char* k, std::vector<std::string>& out)
{
    if (!d.Has(k)) return;
    const LuaValue& v = d[U(k)];
    if (v.type != LuaValue::Type::Array || !v.arr) return;
    for (const LuaValue& e : *v.arr)
    {
        if (e.type == LuaValue::Type::String && !e.str.empty())
            out.push_back(e.str);
        else if (e.type == LuaValue::Type::Table)
        {
            if (e.Has("名称") && e[U("名称")].type == LuaValue::Type::String)
                out.push_back(e[U("名称")].str);
            else if (e.Has("技能") && e[U("技能")].type == LuaValue::Type::String)
                out.push_back(e[U("技能")].str);
        }
    }
}

void ReadNeidan(const LuaValue& d, std::vector<SummonStore::Neidan>& out)
{
    if (!d.Has("内丹")) return;
    const LuaValue& v = d[U("内丹")];
    if (v.type != LuaValue::Type::Array || !v.arr) return;
    for (const LuaValue& e : *v.arr)
    {
        if (e.type != LuaValue::Type::Table) continue;
        // 服务端 内丹:取存档数据 的键是「技能」；老存档/客户端展示数据里也可能写「名称」
        SummonStore::Neidan nd;
        if (e.Has("技能") && e[U("技能")].type == LuaValue::Type::String)
            nd.name = e[U("技能")].str;
        else if (e.Has("名称") && e[U("名称")].type == LuaValue::Type::String)
            nd.name = e[U("名称")].str;
        nd.level     = (int)DataInt(e, "等级", 1);
        nd.exp       = DataInt(e, "经验", 0);
        nd.reincarn  = (int)DataInt(e, "转生", 0);
        nd.dianhua   = (int)DataInt(e, "点化", 0);
        // 内丹.lua:刷新最大元气 = 6000 + 等级*25
        nd.maxYuanqi = (int)DataInt(e, "最大元气", 6000 + nd.level * 25);
        nd.yuanqi    = (int)DataInt(e, "元气", nd.maxYuanqi);
        if (nd.yuanqi < 0) nd.yuanqi = 0;
        if (nd.maxYuanqi < 0) nd.maxYuanqi = 0;
        if (nd.yuanqi > nd.maxYuanqi) nd.yuanqi = nd.maxYuanqi;
        if (!nd.name.empty()) out.push_back(nd);
    }
}

// 服务端 对象\召唤\通信.lua:326 召唤_炼妖：数据.炼妖 = { {抗混乱=xx}, {抗风=xx,...}, ... }
void ReadRefine(const LuaValue& d, std::vector<std::map<std::string, double>>& out)
{
    if (!d.Has("炼妖")) return;
    const LuaValue& v = d[U("炼妖")];
    if (v.type != LuaValue::Type::Array || !v.arr) return;
    for (const LuaValue& e : *v.arr)
    {
        if (e.type != LuaValue::Type::Table || !e.tab) continue;
        std::map<std::string, double> one;
        for (const auto& kv : *e.tab)
        {
            double val = 0.0;
            if (kv.second.type == LuaValue::Type::Number)
                val = kv.second.isfloat ? kv.second.fval : (double)kv.second.num;
            one[kv.first] = val;
        }
        if (!one.empty()) out.push_back(std::move(one));
    }
}

LuaValue RefineArrayValue(const std::vector<std::map<std::string, double>>& list)
{
    LuaValue arr = LuaValue::Arr();
    if (!arr.arr) return arr;
    for (const auto& one : list)
    {
        LuaValue t = LuaValue::Tab();
        for (const auto& kv : one)
            t.Set(U(kv.first.c_str()), LuaValue::Float(kv.second));
        arr.arr->push_back(std::move(t));
    }
    return arr;
}

// 服务端 对象\法术\内丹.lua:取存档数据 → 召唤.数据.内丹 = { {技能/等级/经验/元气/最大元气/转生/点化}, ... }
LuaValue NeidanArrayValue(const std::vector<SummonStore::Neidan>& list)
{
    LuaValue arr = LuaValue::Arr();
    if (!arr.arr) return arr;
    for (const SummonStore::Neidan& nd : list)
    {
        LuaValue t = LuaValue::Tab();
        t.Set(U("技能"),     LuaValue::Str(nd.name));
        t.Set(U("等级"),     LuaValue::Num(nd.level));
        t.Set(U("经验"),     LuaValue::Num(nd.exp));
        t.Set(U("元气"),     LuaValue::Num(nd.yuanqi));
        t.Set(U("最大元气"), LuaValue::Num(nd.maxYuanqi));
        t.Set(U("转生"),     LuaValue::Num(nd.reincarn));
        t.Set(U("点化"),     LuaValue::Num(nd.dianhua));
        arr.arr->push_back(std::move(t));
    }
    return arr;
}

LuaValue DragonBoneValue(const SummonStore::Summon& s)
{
    LuaValue t = LuaValue::Tab();
    t.Set(U("次数"), LuaValue::Num(s.dragonBoneCount));
    t.Set(U("初血"), LuaValue::Num(s.dragonBoneHp));
    t.Set(U("初法"), LuaValue::Num(s.dragonBoneMp));
    t.Set(U("初攻"), LuaValue::Num(s.dragonBoneAtk));
    t.Set(U("初敏"), LuaValue::Num(s.dragonBoneSpd));
    return t;
}

void ReadSkillSlots(const LuaValue& d, int type, SummonStore::SkillSlots& out)
{
    // lua 沙盒\接口.lua:86-93 的默认口径
    out.opened = (type > 5) ? 2 : 1;
    out.sealed = 2;
    out.closed = (type > 5) ? 4 : 5;

    if (!d.Has("技能格子")) return;
    const LuaValue& v = d[U("技能格子")];
    if (v.type != LuaValue::Type::Table) return;
    if (v.Has("已开"))   out.opened = (int)DataInt(v, "已开");
    if (v.Has("封印"))   out.sealed = (int)DataInt(v, "封印");
    if (v.Has("未开启")) out.closed = (int)DataInt(v, "未开启");
}

LuaValue SkillSlotsValue(const SummonStore::SkillSlots& s)
{
    LuaValue v = LuaValue::Tab();
    v.Set(U("已开"), LuaValue::Num(s.opened));
    v.Set(U("封印"), LuaValue::Num(s.sealed));
    v.Set(U("未开启"), LuaValue::Num(s.closed));
    return v;
}

LuaValue StrArrayValue(const std::vector<std::string>& list)
{
    LuaValue v = LuaValue::Arr();
    if (!v.arr) return v;
    for (const std::string& s : list)
        v.arr->push_back(LuaValue::Str(s));
    return v;
}

void CalcStats(int level, int reincarn, float grow,
               int hp0, int mp0, int atk0, int spd0,
               int gugen, int ling, int li, int min,
               SummonStore::Stats& out)
{
    (void)reincarn;
    const double g = (double)grow;
    const double L = (double)level;

    // 算法.lua:42-45，四维是存档里的最终值（不是等级-1 + 加点）
    out.maxHp = (int)std::ceil(g * L * (0.7 * hp0 + gugen) + hp0);
    out.maxMp = (int)std::ceil(g * L * (0.7 * mp0 + ling) + mp0);
    out.atk   = (int)std::ceil(g * 0.2 * L * (0.7 * atk0 + li) + atk0);
    out.speed = (int)std::ceil((min + spd0) * g);
}

void ApplyStats(LuaValue& d, const SummonStore::Stats& s)
{
    d.Set(U("最大气血"), LuaValue::Num(s.maxHp));
    d.Set(U("最大魔法"), LuaValue::Num(s.maxMp));
    d.Set(U("攻击"), LuaValue::Num(s.atk));
    d.Set(U("速度"), LuaValue::Num(s.speed));
}

void SetGrow(LuaValue& d, float grow)
{
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.3f", grow);
    d.Set(U("成长"), LuaValue::Str(buf));
}

// 读一行、改 数据 blob、写回；nid 必须属于 roleId
bool MutateData(long long roleId, const std::string& nid,
                const std::function<void(LuaValue&)>& fn, std::string* err)
{
    if (roleId <= 0 || nid.empty())
    {
        if (err) *err = "召唤兽不存在";
        return false;
    }

    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        if (err) *err = "数据库打不开: " + db.LastError();
        return false;
    }

    SQLiteDB::Params q;
    q.push_back(nid);
    q.push_back((int64_t)roleId);
    SQLiteDB::Rows rows;
    if (!db.Query("SELECT 数据 FROM \"召唤\" WHERE nid = ? AND rid = ?", q, rows) ||
        rows.empty())
    {
        if (err) *err = "召唤兽不存在";
        db.Close();
        return false;
    }

    LuaValue data = UnpackOf(rows[0], "数据");
    if (data.type == LuaValue::Type::Nil) data = LuaValue::Tab();
    fn(data);

    mp::Packer packer;
    data.PackTo(packer);

    SQLiteDB::Params up;
    up.push_back(SQLiteDB::Blob(packer.buf.begin(), packer.buf.end()));
    up.push_back(nid);
    up.push_back((int64_t)roleId);
    const bool ok = db.Execute("UPDATE \"召唤\" SET 数据 = ? WHERE nid = ? AND rid = ?", up);
    if (!ok && err) *err = "写召唤表失败: " + db.LastError();
    // 「等级」在召唤表是独立列（LoadAll 从列读取）；经验丹/九转易筋丸等会改等级，
    // 只写 数据.等级 会导致重读后等级回退，这里同步列。
    if (ok && data.Has("等级"))
    {
        const long long lv = DataInt(data, "等级", 0);
        SQLiteDB::Params upLv;
        upLv.push_back(lv);
        upLv.push_back(nid);
        upLv.push_back((int64_t)roleId);
        if (!db.Execute("UPDATE \"召唤\" SET 等级 = ? WHERE nid = ? AND rid = ?", upLv) && err)
            *err = "写召唤等级失败: " + db.LastError();
    }
    // 外形/原形也是独立列（LoadAll 从列读取）；飞升/更换造型会改外形，不同步会读回旧值
    if (ok && data.Has("外形"))
    {
        SQLiteDB::Params upS;
        upS.push_back((long long)DataInt(data, "外形", 0));
        upS.push_back(nid);
        upS.push_back((int64_t)roleId);
        if (!db.Execute("UPDATE \"召唤\" SET 外形 = ? WHERE nid = ? AND rid = ?", upS) && err)
            *err = "写召唤外形失败: " + db.LastError();
    }
    if (ok && data.Has("原型"))
    {
        SQLiteDB::Params upO;
        upO.push_back((long long)DataInt(data, "原型", 0));
        upO.push_back(nid);
        upO.push_back((int64_t)roleId);
        if (!db.Execute("UPDATE \"召唤\" SET 原形 = ? WHERE nid = ? AND rid = ?", upO) && err)
            *err = "写召唤原形失败: " + db.LastError();
    }
    db.Close();
    return ok;
}

bool FindInList(const std::vector<SummonStore::Summon>& list, const std::string& nid,
                SummonStore::Summon* out)
{
    for (const auto& s : list)
    {
        if (s.nid == nid)
        {
            if (out) *out = s;
            return true;
        }
    }
    return false;
}

bool IsActiveOf(const std::vector<SummonStore::Summon>& list)
{
    for (const auto& s : list) if (s.active) return true;
    return false;
}

// 写一行「召唤」：列 = 外形/原形/原名/等级/获得时间/丢弃时间；数据 = cmsgpack
int InsertRow(long long roleId, const std::string& originName, const std::string& name,
              int shape, int originShape, int level, long long obtained,
              float grow, int hp0, int mp0, int atk0, int spd0, int type,
              bool active, std::string* err, SummonStore::Summon* out)
{
    if (roleId <= 0)
    {
        if (err) *err = "角色未就绪";
        return 0;
    }

    LuaValue data = LuaValue::Tab();
    data.Set(U("名称"), LuaValue::Str(name));
    data.Set(U("原名"), LuaValue::Str(originName));
    data.Set(U("名称颜色"), LuaValue::Num(3077448959LL));   // lua 生成召唤默认橙色
    data.Set(U("外形"), LuaValue::Num(shape));
    data.Set(U("原型"), LuaValue::Num(0));
    data.Set(U("染色"), LuaValue::Num(0x01010101LL));
    data.Set(U("顺序"), LuaValue::Num(0));
    data.Set(U("等级"), LuaValue::Num(level));
    data.Set(U("忠诚"), LuaValue::Num(100));
    data.Set(U("气血"), LuaValue::Num(-1));
    data.Set(U("最大气血"), LuaValue::Num(0));
    data.Set(U("魔法"), LuaValue::Num(-1));
    data.Set(U("最大魔法"), LuaValue::Num(0));
    data.Set(U("攻击"), LuaValue::Num(0));
    data.Set(U("速度"), LuaValue::Num(0));
    data.Set(U("经验"), LuaValue::Num(0));
    data.Set(U("最大经验"), LuaValue::Num(0));
    data.Set(U("根骨"), LuaValue::Num(0));
    data.Set(U("灵性"), LuaValue::Num(0));
    data.Set(U("力量"), LuaValue::Num(0));
    data.Set(U("敏捷"), LuaValue::Num(0));
    data.Set(U("潜力"), LuaValue::Num(level * 4));
    data.Set(U("亲密"), LuaValue::Num(0));
    data.Set(U("点化"), LuaValue::Num(0));
    data.Set(U("飞升"), LuaValue::Num(0));
    data.Set(U("化形"), LuaValue::Bool(false));
    data.Set(U("龙涎丸"), LuaValue::Num(0));
    LuaValue dragonBone = LuaValue::Tab();
    dragonBone.Set(U("次数"), LuaValue::Num(0));
    dragonBone.Set(U("初血"), LuaValue::Num(0));
    dragonBone.Set(U("初法"), LuaValue::Num(0));
    dragonBone.Set(U("初攻"), LuaValue::Num(0));
    dragonBone.Set(U("初敏"), LuaValue::Num(0));
    data.Set(U("龙之骨"), std::move(dragonBone));
    data.Set(U("是否参战"), LuaValue::Bool(active));
    data.Set(U("是否观看"), LuaValue::Bool(false));
    SummonStore::SkillSlots slots;
    slots.opened = (type > 5) ? 2 : 1;
    slots.sealed = 2;
    slots.closed = (type > 5) ? 4 : 5;
    data.Set(U("技能格子"), SkillSlotsValue(slots));
    // cmsgpack 在本项目里只写整数；成长保留三位小数，用字符串存，读取时 atof
    char growBuf[32];
    std::snprintf(growBuf, sizeof(growBuf), "%.3f", grow);
    data.Set(U("成长"), LuaValue::Str(growBuf));
    data.Set(U("初血"), LuaValue::Num(hp0));
    data.Set(U("初法"), LuaValue::Num(mp0));
    data.Set(U("初攻"), LuaValue::Num(atk0));
    data.Set(U("初敏"), LuaValue::Num(spd0));
    data.Set(U("类型"), LuaValue::Num(type));
    data.Set(U("技能"), LuaValue::Arr());
    data.Set(U("领悟技能"), LuaValue::Arr());
    data.Set(U("内丹"), LuaValue::Arr());
    data.Set(U("获得时间"), LuaValue::Num(obtained));

    mp::Packer packer;
    data.PackTo(packer);

    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        if (err) *err = "数据库打不开: " + db.LastError();
        return 0;
    }

    const std::string nid = ItemStore::NewNid();
    SQLiteDB::Params ins;
    ins.push_back(nid);
    ins.push_back((int64_t)roleId);
    ins.push_back((long long)shape);
    ins.push_back((long long)originShape);
    ins.push_back(originName);
    ins.push_back((long long)level);
    ins.push_back((long long)obtained);
    ins.push_back((long long)0);
    ins.push_back(SQLiteDB::Blob(packer.buf.begin(), packer.buf.end()));

    const std::string sql =
        "INSERT INTO \"召唤\"(nid, rid, 外形, 原形, 原名, 等级, 获得时间, 丢弃时间, 数据) "
        "VALUES(?,?,?,?,?,?,?,?,?)";
    if (!db.Execute(sql, ins))
    {
        if (err) *err = "写召唤表失败: " + db.LastError();
        db.Close();
        return 0;
    }
    db.Close();

    if (out)
    {
        SummonStore::Summon s;
        s.nid = nid;
        s.rid = roleId;
        s.shape = shape;
        s.originShape = originShape;
        s.originName = originName;
        s.name = name;
        s.level = level;
        s.obtained = obtained;
        s.grow = grow; s.hp0 = hp0; s.mp0 = mp0; s.atk0 = atk0; s.spd0 = spd0;
        s.type = type;
        s.active = active;
        s.hasInitial = true;
        s.nameColor = 3077448959LL;
        s.potential = level * 4;
        *out = s;
    }

    Log("[SUMMON] 召唤_添加 rid=%lld nid=%s 原名=%s 等级=%d 外形=%d 成长=%.2f 初血=%d 初攻=%d 初敏=%d 参战=%d\n",
        roleId, nid.c_str(), originName.c_str(), level, shape, grow, hp0, atk0, spd0, active ? 1 : 0);
    return 1;
}

} // namespace

namespace SummonStore
{

int MaxCarry(int roleReincarn)
{
    // lua 对象\角色\算法.lua:19  self.召唤兽携带上限 = 10 + self.转生 * 3
    return 10 + roleReincarn * 3;
}

// 按角色实际转生算携带上限（AddNamed/AddCaptured 原来只传默认 0，1~3 转永远卡在 10 只）
static int CarryLimitOf(long long roleId)
{
    RoleInfo role;
    if (roleId > 0 && LoadRole(roleId, role)) return MaxCarry((int)role.DataNum("转生"));
    return MaxCarry();
}

bool LoadAll(long long roleId, std::vector<Summon>& out)
{
    out.clear();
    if (roleId <= 0) return false;

    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str(), true)) return false;

    SQLiteDB::Params q;
    q.push_back((int64_t)roleId);
    SQLiteDB::Rows rows;
    const std::string sql =
        "SELECT nid, rid, 外形, 原形, 原名, 等级, 获得时间, 丢弃时间, 数据 "
        "FROM \"召唤\" WHERE rid = ? ORDER BY 获得时间, rowid";
    if (!db.Query(sql, q, rows))
    {
        db.Close();
        return false;
    }

    out.reserve(rows.size());
    for (const auto& r : rows)
    {
        Summon s;
        s.nid     = SQLiteDB::ToString(r.at(U("nid")));
        s.rid     = SQLiteDB::ToInt64(r.at(U("rid")));
        s.shape   = (int)SQLiteDB::ToInt64(r.at(U("外形")));
        s.originShape = (int)SQLiteDB::ToInt64(r.at(U("原形")));
        s.originName  = SQLiteDB::ToString(r.at(U("原名")));
        s.level   = (int)SQLiteDB::ToInt64(r.at(U("等级")));
        s.obtained = SQLiteDB::ToInt64(r.at(U("获得时间")));
        s.discarded = SQLiteDB::ToInt64(r.at(U("丢弃时间")));

        const LuaValue d = UnpackOf(r, "数据");
        if (d.Has("名称") && d[U("名称")].type == LuaValue::Type::String)
            s.name = d[U("名称")].str;
        if (s.name.empty()) s.name = s.originName;
        if (s.shape <= 0) s.shape = (int)DataInt(d, "外形");
        if (s.originShape <= 0) s.originShape = (int)DataInt(d, "原型");
        s.reincarn = (int)DataInt(d, "转生");
        s.feisheng = (int)DataInt(d, "飞升");
        s.huaxing  = DataBool(d, "化形");
        if (d.Has("飞升初值") && d[U("飞升初值")].type == LuaValue::Type::String)
            s.feishengInit = d[U("飞升初值")].str;
        s.intimacy = DataNum(d, "亲密");
        s.loyalty  = (int)DataInt(d, "忠诚", 100);
        s.gugen    = (int)DataInt(d, "根骨");
        s.ling     = (int)DataInt(d, "灵性");
        s.li       = (int)DataInt(d, "力量");
        s.min      = (int)DataInt(d, "敏捷");
        s.potential = (int)DataInt(d, "潜力");
        s.dianhua  = (int)DataInt(d, "点化");
        s.nameColor = DataInt(d, "名称颜色", 3077448959LL);
        s.dyeColor = DataInt(d, "染色", 0x01010101LL);
        s.longyanCount = (int)DataInt(d, "龙涎丸");
        if (d.Has("龙之骨") && d[U("龙之骨")].type == LuaValue::Type::Table)
        {
            const LuaValue& b = d[U("龙之骨")];
            s.dragonBoneCount = (int)DataInt(b, "次数");
            s.dragonBoneHp    = (int)DataInt(b, "初血");
            s.dragonBoneMp    = (int)DataInt(b, "初法");
            s.dragonBoneAtk   = (int)DataInt(b, "初攻");
            s.dragonBoneSpd   = (int)DataInt(b, "初敏");
        }
        s.active   = DataBool(d, "是否参战");
        s.watching = DataBool(d, "是否观看");
        s.type     = (int)DataInt(d, "类型");

        s.hasInitial = d.Has("成长") || d.Has("初血") || d.Has("初攻") || d.Has("初敏");
        s.grow = (float)DataNum(d, "成长");
        s.hp0  = (int)DataInt(d, "初血");
        s.mp0  = (int)DataInt(d, "初法");
        s.atk0 = (int)DataInt(d, "初攻");
        s.spd0 = (int)DataInt(d, "初敏");

        s.hp = (int)DataInt(d, "气血", -1);
        s.maxHp = (int)DataInt(d, "最大气血");
        s.mp = (int)DataInt(d, "魔法", -1);
        s.maxMp = (int)DataInt(d, "最大魔法");
        s.exp = DataInt(d, "经验", 0);
        s.maxExp = DataInt(d, "最大经验", 0);

        // lua 召唤:取升级经验 / 算法:基础属性计算：老存档可能还没有最大气血/最大魔法/最大经验，
        // 状态栏和属性窗口不能因此显示 0/0；按「等级+成长+初值+四维」补算一次。
        Stats st;
        if (ComputeStats(s, &st))
        {
            if (s.maxHp <= 0) s.maxHp = st.maxHp;
            if (s.maxMp <= 0) s.maxMp = st.maxMp;
        }
        if (s.maxExp <= 0) s.maxExp = ExpNeed(s.level);
        if (s.exp < 0) s.exp = 0;
        if (s.hp < 0) s.hp = s.maxHp;
        if (s.mp < 0) s.mp = s.maxMp;

        ReadStrArray(d, "技能", s.skills);
        ReadStrArray(d, "领悟技能", s.learnedSkills);

        if (!s.originName.empty())
        {
            const SummonTpl* tpl = SummonByName(s.originName.c_str());
            if (tpl && s.type <= 0) s.type = tpl->type;
        }
        ReadSkillSlots(d, s.type, s.skillSlots);
        ReadNeidan(d, s.neidan);
        ReadRefine(d, s.refine);

        out.push_back(std::move(s));
    }
    db.Close();
    return true;
}

int Count(long long roleId)
{
    if (roleId <= 0) return 0;
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str(), true)) return 0;

    SQLiteDB::Params q;
    q.push_back((int64_t)roleId);
    SQLiteDB::Rows rows;
    if (!db.Query("SELECT COUNT(*) AS n FROM \"召唤\" WHERE rid = ?", q, rows) || rows.empty())
    {
        db.Close();
        return 0;
    }
    const int n = (int)SQLiteDB::ToInt64(rows[0].at(U("n")));
    db.Close();
    return n;
}

int AddCaptured(long long roleId, const Capture& c, std::string* err, Summon* out)
{
    if (c.name.empty() || c.shape <= 0)
    {
        if (err) *err = "捕捉数据没有原型名/外形";
        return 0;
    }
    // lua 沙盒\接口.lua:87-89：_召唤库[t.名称] 不存在直接不生成
    if (!SummonByName(c.name.c_str()))
    {
        if (err) *err = "召唤库没有：" + c.name;
        return 0;
    }

    std::vector<Summon> existing;
    LoadAll(roleId, existing);
    if ((int)existing.size() >= CarryLimitOf(roleId))
    {
        if (err) *err = "召唤兽数量已达上限";
        return 0;
    }
    // lua 角色:召唤_添加 不主动改 是否参战；单机若一只参战兽都没有，
    // 把新抓到的设为参战，避免「抓到了但永远上不了场」。
    const bool active = !IsActiveOf(existing);

    return InsertRow(roleId, c.name, c.name, c.shape, 0, c.level,
                     (long long)std::time(nullptr), c.grow, c.hp0, c.mp0, c.atk0, c.spd0,
                     c.type, active, err, out);
}

int AddNamed(long long roleId, const std::string& name, int level, std::string* err, Summon* out)
{
    const SummonTpl* tpl = SummonByName(name.c_str());
    if (!tpl)
    {
        if (err) *err = "召唤库没有：" + name;
        return 0;
    }

    std::vector<Summon> existing;
    LoadAll(roleId, existing);
    if ((int)existing.size() >= CarryLimitOf(roleId))
    {
        if (err) *err = "召唤兽数量已达上限";
        return 0;
    }
    const bool active = !IsActiveOf(existing);

    Capture c;
    c.name  = tpl->name;
    c.shape = tpl->shape;
    c.type  = tpl->type;
    c.level = level;
    c.grow  = tpl->grow;
    c.hp0   = tpl->hp0;
    c.mp0   = tpl->mp0;
    c.atk0  = tpl->atk0;
    c.spd0  = tpl->spd0;
    return AddCaptured(roleId, c, err, out);
}

bool EnsureStarterIfEmpty(long long roleId, std::vector<Summon>* out)
{
    std::vector<Summon> list;
    if (!LoadAll(roleId, list)) return false;
    if (!list.empty())
    {
        if (out) *out = std::move(list);
        return true;
    }

    // lua 任务\新手剧情.lua:681-682 玩家:添加召唤(生成召唤{名称="小五叶"/"小浪淘沙"})
    std::string e1, e2;
    const int a = AddNamed(roleId, "小五叶", 0, &e1);
    const int b = AddNamed(roleId, "小浪淘沙", 0, &e2);
    if (a <= 0 && b <= 0)
    {
        Log("[SUMMON] 初始召唤兽补发失败：%s / %s\n", e1.c_str(), e2.c_str());
        return false;
    }
    Log("[SUMMON] 召唤表为空，按新手剧情补发 小五叶=%d 小浪淘沙=%d\n", a, b);
    return LoadAll(roleId, out ? *out : list);
}

bool SaveBattleState(long long roleId, const std::string& nid,
                     int hp, int maxHp, int mp, int maxMp, int loyalty)
{
    if (roleId <= 0 || nid.empty()) return false;

    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
        return false;

    SQLiteDB::Params q;
    q.push_back(nid);
    q.push_back((int64_t)roleId);
    SQLiteDB::Rows rows;
    if (!db.Query("SELECT 数据 FROM \"召唤\" WHERE nid = ? AND rid = ?", q, rows) || rows.empty())
    {
        db.Close();
        return false;
    }

    LuaValue data = UnpackOf(rows[0], "数据");
    if (data.type == LuaValue::Type::Nil) data = LuaValue::Tab();
    data.Set(U("气血"), LuaValue::Num(hp));
    data.Set(U("最大气血"), LuaValue::Num(maxHp));
    data.Set(U("魔法"), LuaValue::Num(mp));
    data.Set(U("最大魔法"), LuaValue::Num(maxMp));
    data.Set(U("忠诚"), LuaValue::Num(loyalty));

    mp::Packer packer;
    data.PackTo(packer);

    SQLiteDB::Params up;
    up.push_back(SQLiteDB::Blob(packer.buf.begin(), packer.buf.end()));
    up.push_back(nid);
    up.push_back((int64_t)roleId);
    const bool ok = db.Execute("UPDATE \"召唤\" SET 数据 = ? WHERE nid = ? AND rid = ?", up);
    if (!ok) Log("[SUMMON] 回写战斗状态失败 nid=%s：%s\n", nid.c_str(), db.LastError().c_str());
    db.Close();
    return ok;
}

// GM 验收：把参战召唤兽造成「可转生」状态
bool GmReincarnReady(long long roleId, std::string* outNid,
                     std::string* outName, std::string* err)
{
    if (err) err->clear();
    if (roleId <= 0) { if (err) *err = "角色未就绪"; return false; }

    std::vector<Summon> list;
    LoadAll(roleId, list);

    Summon* target = nullptr;
    for (auto& s : list)
        if (s.active && s.discarded == 0) { target = &s; break; }
    if (!target)
        for (auto& s : list)
            if (s.discarded == 0) { target = &s; break; }
    if (!target)
    {
        std::string e;
        AddNamed(roleId, "小五叶", 0, &e);
        LoadAll(roleId, list);
        for (auto& s : list)
            if (s.discarded == 0) { target = &s; break; }
        if (!target) { if (err) *err = e.empty() ? "没有召唤兽" : e; return false; }
    }

    const std::string nid = target->nid;
    const std::string nm  = target->name.empty() ? target->originName : target->name;

    // 0 转门槛：等级 100 / 亲密 100000（lua 对象\召唤\接口.lua:转生）
    bool ok = MutateData(roleId, nid, [](LuaValue& d)
    {
        d.Set(U("等级"),     LuaValue::Num(100));
        d.Set(U("转生"),     LuaValue::Num(0));
        d.Set(U("亲密"),     LuaValue::Num(100000));
        d.Set(U("忠诚"),     LuaValue::Num(100));
        d.Set(U("经验"),     LuaValue::Num(0));
        d.Set(U("最大经验"), LuaValue::Num(ExpNeed(101)));
        d.Set(U("根骨"),     LuaValue::Num(100));
        d.Set(U("灵性"),     LuaValue::Num(100));
        d.Set(U("力量"),     LuaValue::Num(100));
        d.Set(U("敏捷"),     LuaValue::Num(100));
        d.Set(U("潜力"),     LuaValue::Num(400));
    }, err);
    if (!ok) return false;

    SetActive(roleId, nid, true, err);

    // 按新等级重算并补满血法（重新读一遍，走与属性窗完全相同的算法）
    Summon after;
    LoadAll(roleId, list);
    bool found = false;
    for (auto& s : list)
        if (s.nid == nid) { after = s; found = true; break; }
    if (found)
    {
        Stats st;
        if (ComputeStats(after, &st))
            SaveBattleState(roleId, nid, st.maxHp, st.maxHp, st.maxMp, st.maxMp, 100);
        Log("[GM] 召唤兽转生就绪 nid=%s 名称=%s 等级=%d 亲密=%.0f 转生=%d 血=%d 法=%d\n",
            nid.c_str(), nm.c_str(), after.level, after.intimacy, after.reincarn,
            st.maxHp, st.maxMp);
    }
    if (outNid)  *outNid = nid;
    if (outName) *outName = nm;
    return true;
}

// ============================ 经验：lua 三处口径 ============================
namespace {

// lua 算法.lua:132 召唤:取等级上限 —— true = 不可再升级
//   · 转生档位封顶 {100,120,140,170}
//   · 未转生主人：召兽等级不得超过主人 15 级
//   · 已转生主人：160 级以上的召兽不得高于主人
bool SummonLevelCapped(const SummonStore::Summon& s, long long ownerLevel, int ownerReincarn)
{
    static const int kTierCap[4] = { 100, 120, 140, 170 };
    int re = s.reincarn;
    if (re < 0) re = 0;
    if (re > 3) re = 3;
    if (s.level >= kTierCap[re]) return true;
    if (ownerLevel > 0)
    {
        if (ownerReincarn <= 0) return s.level > ownerLevel + 15;
        if (s.level > 160)      return s.level > ownerLevel;
    }
    return false;
}

// lua 内丹.lua:68 刷新等级上限 —— {100,120,140,170,200}[转生 + 点化 + 1]
int NeidanLevelCapOf(const SummonStore::Neidan& nd)
{
    static const int kCap[5] = { 100, 120, 140, 170, 200 };
    int i = nd.reincarn + nd.dianhua;
    if (i < 0) i = 0;
    if (i > 4) i = 4;
    return kCap[i];
}

} // namespace

// lua 对象\召唤\接口.lua:172 接口:添加经验
bool AddExp(long long roleId, const std::string& nid, long long n,
            long long ownerLevel, int ownerReincarn, int* outLevels, std::string* err)
{
    if (outLevels) *outLevels = 0;
    if (roleId <= 0 || nid.empty() || n <= 0) return false;

    std::vector<Summon> list;
    if (!LoadAll(roleId, list))
    {
        if (err) *err = "读取召唤表失败";
        return false;
    }
    Summon s;
    if (!FindInList(list, nid, &s))
    {
        if (err) *err = "#Y召唤兽不存在";
        return false;
    }

    // lua：进入函数先 取等级上限()，为真就一点经验都不加（不是先加再压）
    if (SummonLevelCapped(s, ownerLevel, ownerReincarn))
    {
        if (err) *err = "#Y你的召唤兽等级已达上限";
        return false;
    }

    Summon after = s;
    if (after.maxExp <= 0) after.maxExp = ExpNeed(after.level);
    after.exp += (long long)std::floor((double)n);     // lua math.floor(n)

    int levels = 0;
    // lua：while 经验 >= 最大经验 and not 取等级上限() do 升级
    while (!SummonLevelCapped(after, ownerLevel, ownerReincarn) &&
           after.exp >= after.maxExp)
    {
        after.exp -= after.maxExp;
        after.level += 1;
        after.gugen += 1;
        after.ling  += 1;
        after.li    += 1;
        after.min   += 1;
        after.potential += 4;
        after.loyalty = 100;
        after.maxExp = ExpNeed(after.level);
        after.intimacy += (double)after.level * 15.0;   // lua 亲密 = 亲密 + 等级*15
        levels += 1;
    }
    // 取等级上限() 命中时 lua 把经验压到最大经验
    if (SummonLevelCapped(after, ownerLevel, ownerReincarn) && after.exp > after.maxExp)
        after.exp = after.maxExp;

    Stats st{};
    const bool statsOk = ComputeStats(after, &st);
    if (levels > 0 && statsOk)
    {
        // lua 升级后 刷新属性 + 气血/魔法补满
        after.maxHp = st.maxHp;
        after.maxMp = st.maxMp;
        after.hp = st.maxHp;
        after.mp = st.maxMp;
    }

    const bool ok = MutateData(roleId, nid, [&](LuaValue& v) {
        v.Set(U("等级"),     LuaValue::Num(after.level));
        v.Set(U("经验"),     LuaValue::Num((double)after.exp));
        v.Set(U("最大经验"), LuaValue::Num((double)after.maxExp));
        v.Set(U("根骨"),     LuaValue::Num(after.gugen));
        v.Set(U("灵性"),     LuaValue::Num(after.ling));
        v.Set(U("力量"),     LuaValue::Num(after.li));
        v.Set(U("敏捷"),     LuaValue::Num(after.min));
        v.Set(U("潜力"),     LuaValue::Num(after.potential));
        v.Set(U("忠诚"),     LuaValue::Num(after.loyalty));
        v.Set(U("亲密"),     LuaValue::Float(after.intimacy));
        if (levels > 0 && statsOk)
        {
            ApplyStats(v, st);
            v.Set(U("气血"), LuaValue::Num(after.hp));
            v.Set(U("魔法"), LuaValue::Num(after.mp));
        }
    }, err);
    if (!ok) return false;

    if (outLevels) *outLevels = levels;
    Log("[SUMMON] 经验 rid=%lld nid=%s +%lld：%d级 升%d级，经验 %lld/%lld\n",
        roleId, nid.c_str(), (long long)std::floor((double)n),
        s.level, levels, after.exp, after.maxExp);
    return true;
}

// lua 对象\召唤\接口.lua:221 接口:添加内丹经验
bool AddNeidanExp(long long roleId, const std::string& nid, long long n,
                  long long ownerLevel, int ownerReincarn, std::string* err,
                  std::vector<std::string>* outLines)
{
    (void)ownerLevel; (void)ownerReincarn;   // 内丹等级只看 召兽/内丹 自身，不用主人等级
    if (roleId <= 0 || nid.empty() || n <= 0) return false;

    std::vector<Summon> list;
    if (!LoadAll(roleId, list))
    {
        if (err) *err = "读取召唤表失败";
        return false;
    }
    Summon s;
    if (!FindInList(list, nid, &s))
    {
        if (err) *err = "#Y召唤兽不存在";
        return false;
    }
    if (s.neidan.empty()) return false;

    Summon after = s;
    const long long add = (long long)std::floor((double)n);
    bool touched = false;
    std::vector<std::string> gained;                 // 吃到经验的每颗内丹（lua 逐颗弹窗）
    for (auto& nd : after.neidan)
    {
        const int cap = NeidanLevelCapOf(nd);
        if (nd.level >= cap) continue;                                   // lua 等级>=等级上限 → return
        // lua 内丹:添加经验：只有 转生 <= 召兽转生 且 等级 < 召兽等级 才吃经验
        if (!(nd.reincarn <= after.reincarn && nd.level < after.level)) continue;

        nd.exp += add;
        while (nd.exp >= NeidanExpNeed(nd.level) &&
               nd.level < after.level && nd.level < cap)
        {
            nd.exp -= NeidanExpNeed(nd.level);
            nd.level += 1;
            nd.maxYuanqi = 6000 + nd.level * 25;                          // 内丹:刷新最大元气
            if (nd.yuanqi > nd.maxYuanqi) nd.yuanqi = nd.maxYuanqi;
        }
        if (nd.level >= cap && nd.exp > NeidanExpNeed(nd.level))
            nd.exp = NeidanExpNeed(nd.level);                             // lua 同类封顶
        touched = true;
        gained.push_back(nd.name);                                     // 技能名（lua v.技能）
    }
    if (!touched) return false;

    const bool ok = MutateData(roleId, nid, [&](LuaValue& v) {
        v.Set(U("内丹"), NeidanArrayValue(after.neidan));
    }, err);
    if (ok)
    {
        Log("[SUMMON] 内丹经验 rid=%lld nid=%s +%lld（%d 颗）\n",
            roleId, nid.c_str(), add, (int)after.neidan.size());
        // lua 接口:添加内丹经验 → 每颗一条：
        //   "#Y%s的内丹#G%s#Y获得了#R%s#Y点经验"（召兽名, 技能, floor(n)）
        if (outLines)
            for (const auto& skill : gained)
            {
                char b[256];
                std::snprintf(b, sizeof b, "#Y%s的内丹#G%s#Y获得了#R%lld#Y点经验",
                              s.name.c_str(), skill.c_str(), add);
                outLines->push_back(b);
            }
    }
    return ok;
}

// ---- 内丹栏用：等级/上限/元气/经验换算（lua 对象\法术\内丹.lua:64-97） ----
long long NeidanExpOf(int level)
{
    if (level < 1) level = 1;
    return NeidanExpNeed(level);
}

int NeidanLevelCap(const SummonStore::Neidan& nd)
{
    return NeidanLevelCapOf(nd);
}

int NeidanMaxYuanqi(const SummonStore::Neidan& nd)
{
    const int lv = nd.level < 1 ? 1 : nd.level;
    return 6000 + lv * 25;
}

// lua 内丹:添加经验(n, 召唤)：等级上限 / 转生≤召唤转生 / 等级<召唤等级 三个门槛
static bool NeidanAddExpInner(SummonStore::Neidan& nd, long long add,
                              int summonLevel, int summonReincarn)
{
    const int cap = NeidanLevelCapOf(nd);
    if (nd.level >= cap) return false;
    if (!(nd.reincarn <= summonReincarn && nd.level < summonLevel)) return false;

    nd.exp += add;
    while (nd.exp >= NeidanExpNeed(nd.level) &&
           nd.level < summonLevel && nd.level < cap)
    {
        nd.exp -= NeidanExpNeed(nd.level);
        nd.level += 1;
        nd.maxYuanqi = 6000 + nd.level * 25;        // 内丹:刷新最大元气
        if (nd.yuanqi > nd.maxYuanqi) nd.yuanqi = nd.maxYuanqi;
        if (nd.level == cap && nd.exp > NeidanExpNeed(nd.level))
            nd.exp = NeidanExpNeed(nd.level);
    }
    return true;
}

// lua 对象\召唤\通信.lua:489 召唤_内丹经验转换
bool NeidanConvertExp(long long roleId, const std::string& nid,
                      const std::string& ndName,
                      std::vector<std::string>* outLines, std::string* err)
{
    if (roleId <= 0 || nid.empty() || ndName.empty())
    {
        if (err) *err = "#Y召唤兽不存在";
        return false;
    }

    std::vector<Summon> list;
    if (!LoadAll(roleId, list)) { if (err) *err = "读取召唤表失败"; return false; }
    Summon s;
    if (!FindInList(list, nid, &s)) { if (err) *err = "#Y召唤兽不存在"; return false; }

    int idx = -1;
    for (int i = 0; i < (int)s.neidan.size(); ++i)
        if (s.neidan[i].name == ndName) { idx = i; break; }
    if (idx < 0) { if (err) *err = "#R内丹不存在"; return false; }

    Summon after = s;
    SummonStore::Neidan& nd = after.neidan[idx];
    const int cap = NeidanLevelCapOf(nd);
    std::vector<std::string> lines;

    if (nd.level >= cap)
    {
        // 满级 → 转生；lua 先卡「内丹转生次数不可高于召唤兽」
        if (nd.reincarn + 1 > after.reincarn)
        {
            if (err) *err = "内丹的转生次数,不可高于召唤兽！";
            return false;
        }
        if (nd.reincarn >= 3) return false;          // lua 转生处理 转生>=3 直接 return nil

        nd.reincarn += 1;
        nd.level = 1;
        nd.maxYuanqi = 6000 + nd.level * 25;
        if (nd.yuanqi > nd.maxYuanqi) nd.yuanqi = nd.maxYuanqi;
        lines.push_back("#Y" + ndName + "#W内丹转生成功！");
    }
    else
    {
        if (after.exp < 500)
        {
            if (err) *err = "#Y一次最少要转换500点经验，你的召唤兽经验不够了。";
            return false;
        }
        const long long n = (long long)std::floor((double)after.exp * 0.2);
        const int lvBefore = nd.level;
        if (!NeidanAddExpInner(nd, n, after.level, after.reincarn)) return false;

        after.exp -= n;
        char b[256];
        std::snprintf(b, sizeof b, "#Y%s的%s内丹获得#R%lld#Y点经验",
                      s.name.c_str(), ndName.c_str(), n);
        lines.push_back(b);
        if (nd.level > lvBefore)
        {
            std::snprintf(b, sizeof b, "#Y%s内丹升到%d级", ndName.c_str(), nd.level);
            lines.push_back(b);
        }
    }

    const long long expAfter = after.exp;
    const bool ok = MutateData(roleId, nid, [&](LuaValue& v) {
        v.Set(U("内丹"), NeidanArrayValue(after.neidan));
        v.Set(U("经验"), LuaValue::Num((double)expAfter));
    }, err);
    if (ok && outLines) *outLines = lines;
    if (ok)
        Log("[SUMMON] 内丹经验转换 rid=%lld nid=%s 内丹=%s 等级=%d 经验=%lld(召兽经验=%lld)\n",
            roleId, nid.c_str(), ndName.c_str(), after.neidan[idx].level,
            (long long)after.neidan[idx].exp, expAfter);
    return ok;
}

// lua 对象\召唤\通信.lua:469 召唤_吐出内丹
bool NeidanSpit(long long roleId, const std::string& nid,
                const std::string& ndName, std::string* err)
{
    if (roleId <= 0 || nid.empty() || ndName.empty())
    {
        if (err) *err = "#Y召唤兽不存在";
        return false;
    }

    std::vector<Summon> list;
    if (!LoadAll(roleId, list)) { if (err) *err = "读取召唤表失败"; return false; }
    Summon s;
    if (!FindInList(list, nid, &s)) { if (err) *err = "#Y召唤兽不存在"; return false; }

    int idx = -1;
    for (int i = 0; i < (int)s.neidan.size(); ++i)
        if (s.neidan[i].name == ndName) { idx = i; break; }
    if (idx < 0) { if (err) *err = "#R内丹不存在"; return false; }

    const SummonStore::Neidan nd = s.neidan[idx];

    const int slot = ItemStore::FindFreeBagSlot(roleId);
    if (slot <= 0) { if (err) *err = "#Y空间不足"; return false; }

    // lua 内丹:吐出 → 物品 { 技能, 等级-3(最低1), 经验, 元气, 转生, 点化, 名称=召唤兽内丹 }
    LuaValue data = LuaValue::Tab();
    data.Set(U("名称"), LuaValue::Str("召唤兽内丹"));
    data.Set(U("技能"), LuaValue::Str(nd.name));
    data.Set(U("等级"), LuaValue::Num((double)(nd.level > 3 ? nd.level - 3 : 1)));
    data.Set(U("经验"), LuaValue::Num((double)nd.exp));
    data.Set(U("元气"), LuaValue::Num((double)nd.yuanqi));
    data.Set(U("最大元气"), LuaValue::Num((double)nd.maxYuanqi));
    data.Set(U("转生"), LuaValue::Num((double)nd.reincarn));
    data.Set(U("点化"), LuaValue::Num((double)nd.dianhua));

    const std::string addErr = ItemStore::AddItemAt(roleId, "召唤兽内丹", 1, slot, data);
    if (!addErr.empty()) { if (err) *err = "#Y" + addErr; return false; }

    Summon after = s;
    after.neidan.erase(after.neidan.begin() + idx);
    const bool ok = MutateData(roleId, nid, [&](LuaValue& v) {
        v.Set(U("内丹"), NeidanArrayValue(after.neidan));
    }, err);
    if (ok)
        Log("[SUMMON] 吐出内丹 rid=%lld nid=%s 内丹=%s 位置=%d 剩余=%d\n",
            roleId, nid.c_str(), ndName.c_str(), slot, (int)after.neidan.size());
    return ok;
}

#ifdef GDXY2_ENABLE_DEBUG_HOOKS
// 自检用：在真实存档里给某只召唤兽塞一颗内丹（走与「使用内丹」相同的写库路径）
bool DebugGiveNeidan(long long roleId, const std::string& nid, const std::string& skill,
                     int level, int reincarn, int dianhua, long long exp, int yuanqi,
                     std::string* err)
{
    std::vector<Summon> list;
    if (!LoadAll(roleId, list)) { if (err) *err = "读取召唤表失败"; return false; }
    Summon s;
    if (!FindInList(list, nid, &s)) { if (err) *err = "#Y召唤兽不存在"; return false; }

    Neidan nd;
    nd.name      = skill;
    nd.level     = level > 0 ? level : 1;
    nd.exp       = exp;
    nd.reincarn  = reincarn;
    nd.dianhua   = dianhua;
    nd.maxYuanqi = 6000 + nd.level * 25;
    nd.yuanqi    = yuanqi;
    if (nd.yuanqi > nd.maxYuanqi) nd.yuanqi = nd.maxYuanqi;
    s.neidan.push_back(nd);

    const bool ok = MutateData(roleId, nid, [&](LuaValue& v) {
        v.Set(U("内丹"), NeidanArrayValue(s.neidan));
    }, err);
    if (ok)
        Log("[SUMMON] 自检塞内丹 rid=%lld nid=%s 技能=%s 等级=%d 转生=%d 共%d颗\n",
            roleId, nid.c_str(), skill.c_str(), nd.level, nd.reincarn, (int)s.neidan.size());
    return ok;
}
#endif

// lua 对象\角色\接口.lua:1090 接口:添加任务经验 的召唤兽部分（战斗结算统一入口）
bool GrantBattleExp(long long roleId, long long n, double rate,
                    long long ownerLevel, int ownerReincarn,
                    std::string* outName, int* outLevels,
                    std::vector<std::string>* outLines)
{
    if (outLevels) *outLevels = 0;
    if (roleId <= 0 || n <= 0 || rate <= 0.0) return false;

    std::vector<Summon> list;
    if (!LoadAll(roleId, list)) return false;

    // lua 角色:取参战召唤兽 → self.参战召唤.接口；本工程用 数据.是否参战（全表只允许一只）
    const Summon* act = nullptr;
    for (const auto& s : list)
        if (s.active) { act = &s; break; }
    if (!act) return false;

    if (outName) *outName = act->name;

    // lua：r:添加经验(n * 1.5) → r:添加内丹经验(n * 1.5)，n 是人物经验奖励
    const long long add = (long long)std::floor((double)n * rate);
    if (add <= 0) return false;

    const bool ok = AddExp(roleId, act->nid, add, ownerLevel, ownerReincarn, outLevels);
    // lua 召唤:添加经验 到等级上限会 return false，连提示窗口都不弹；这里同样只在 ok 时补文案
    if (ok && outLines)
    {
        char b[192];
        std::snprintf(b, sizeof b, "#Y你的召唤兽#R%s#Y获得了%lld#Y点经验。",
                      act->name.c_str(), add);
        outLines->push_back(b);
    }
    AddNeidanExp(roleId, act->nid, add, ownerLevel, ownerReincarn, nullptr, outLines);
    return ok;
}

long long ExpNeed(int level)
{
    if (level < 0) level = 0;
    const int n = (int)kSummonExpTable.size();
    // lua 召唤:取升级经验：召唤兽经验库[self.等级 + 1]，表没有回 99999999
    if (level >= n) return 99999999LL;
    return kSummonExpTable[level];
}

void CollectSkillNames(const Summon& s, std::vector<std::string>* out)
{
    if (!out) return;
    out->clear();
    auto push = [out](const std::string& n) {
        if (n.empty()) return;
        if (std::find(out->begin(), out->end(), n) == out->end()) out->push_back(n);
    };

    // 模板按「外形,类型」查（飞升后外形变了），再回落 外形 / 原名 —— 与参战构建同口径
    const SummonTpl* tpl = nullptr;
    if (s.shape > 0) tpl = SummonByShapeType(s.shape, s.type);
    if (!tpl && s.shape > 0) tpl = SummonByShape(s.shape);
    if (!tpl && !s.originName.empty()) tpl = SummonByName(s.originName.c_str());
    if (tpl && tpl->skills && tpl->skills[0]) {
        std::string all = tpl->skills;
        size_t p0 = 0;
        while (p0 <= all.size()) {
            size_t p1 = all.find('|', p0);
            push(all.substr(p0, (p1 == std::string::npos) ? std::string::npos : p1 - p0));
            if (p1 == std::string::npos) break;
            p0 = p1 + 1;
        }
    }

    for (const std::string& n : s.skills) push(n);
    for (const std::string& n : s.learnedSkills) push(n);
}

bool ComputeStats(const Summon& s, Stats* out)
{
    if (!out) return false;

    const SummonTpl* tpl = nullptr;
    if (!s.originName.empty()) tpl = SummonByName(s.originName.c_str());
    if (!tpl && s.shape > 0) tpl = SummonByShape(s.shape);
    if (!tpl) return false;

    // 存档有初值就覆盖模板（捕捉/生成召唤都写五项初值）
    const float grow = (s.hasInitial && s.grow > 0.0f) ? s.grow : tpl->grow;
    const int hp0  = s.hasInitial ? s.hp0  : tpl->hp0;
    const int mp0  = s.hasInitial ? s.mp0  : tpl->mp0;
    const int atk0 = s.hasInitial ? s.atk0 : tpl->atk0;
    const int spd0 = s.hasInitial ? s.spd0 : tpl->spd0;

    CalcStats(s.level, s.reincarn, grow, hp0, mp0, atk0, spd0,
              s.gugen, s.ling, s.li, s.min, *out);

    // 算法.lua:160-242 技能计算（天生技能 + 领悟技能里的被动项）
    std::vector<std::string> names;
    CollectSkillNames(s, &names);
    SummonSkillBonus bonus;
    if (!names.empty() && ComputeSummonSkillBonus(names, s.intimacy, &bonus))
    {
        out->maxHp += bonus.maxHp;
        out->maxMp += bonus.maxMp;
        out->atk   += bonus.atk;
        out->speed += bonus.speed;
    }
    return true;
}

bool ComputeStats(int level, int reincarn, float grow,
                  int hp0, int mp0, int atk0, int spd0,
                  int gugen, int ling, int li, int min, Stats* out)
{
    if (!out) return false;
    CalcStats(level, reincarn, grow, hp0, mp0, atk0, spd0,
              gugen, ling, li, min, *out);
    return true;
}

bool Rename(long long roleId, const std::string& nid, const std::string& name,
            std::string* err)
{
    // 通信.lua:27-39：只写 名称；观看中的地图改名由单机地图层另行处理
    if (name.empty())
    {
        if (err) *err = "#Y名称不能为空";
        return false;
    }
    return MutateData(roleId, nid, [&](LuaValue& d) {
        d.Set(U("名称"), LuaValue::Str(name));
    }, err);
}

bool AddPoints(long long roleId, const std::string& nid,
               int gugen, int ling, int li, int min,
               std::string* err, Summon* out)
{
    if (gugen < 0 || ling < 0 || li < 0 || min < 0)
    {
        if (err) *err = "#Y加点数不能为负数";
        return false;
    }
    const int total = gugen + ling + li + min;
    if (total <= 0) return true;

    std::vector<Summon> list;
    if (!LoadAll(roleId, list))
    {
        if (err) *err = "读取召唤表失败";
        return false;
    }
    Summon s;
    if (!FindInList(list, nid, &s))
    {
        if (err) *err = "召唤兽不存在";
        return false;
    }
    if (total > s.potential)
    {
        if (err) *err = "#Y潜力不足";
        return false;
    }

    Summon after = s;
    after.gugen = s.gugen + gugen;
    after.ling  = s.ling + ling;
    after.li    = s.li + li;
    after.min   = s.min + min;
    after.potential = s.potential - total;

    Stats st{};
    ComputeStats(after, &st);

    const bool ok = MutateData(roleId, nid, [&](LuaValue& d) {
        d.Set(U("根骨"), LuaValue::Num(after.gugen));
        d.Set(U("灵性"), LuaValue::Num(after.ling));
        d.Set(U("力量"), LuaValue::Num(after.li));
        d.Set(U("敏捷"), LuaValue::Num(after.min));
        d.Set(U("潜力"), LuaValue::Num(after.potential));
        ApplyStats(d, st);
    }, err);
    if (!ok) return false;

    after.maxHp = st.maxHp;
    after.maxMp = st.maxMp;
    if (after.hp < 0) after.hp = st.maxHp;
    if (after.mp < 0) after.mp = st.maxMp;
    if (out) *out = after;
    Log("[SUMMON] 加点 rid=%lld nid=%s +%d/%d/%d/%d 潜力=%d 最大气血=%d 攻击=%d 速度=%d\n",
        roleId, nid.c_str(), gugen, ling, li, min, after.potential,
        st.maxHp, st.atk, st.speed);
    return true;
}

bool ResetPoints(long long roleId, const std::string& nid,
                 std::string* err, Summon* out)
{
    std::vector<Summon> list;
    if (!LoadAll(roleId, list))
    {
        if (err) *err = "读取召唤表失败";
        return false;
    }
    Summon s;
    if (!FindInList(list, nid, &s))
    {
        if (err) *err = "#Y召唤兽不存在";
        return false;
    }

    // 对象\召唤\召唤.lua:344 洗点处理
    const int lv = s.level;
    const int potential = lv * 4 + s.reincarn * 30;
    Summon after = s;
    after.gugen = lv;
    after.ling = lv;
    after.li = lv;
    after.min = lv;
    after.potential = potential;

    Stats st{};
    ComputeStats(after, &st);

    const bool ok = MutateData(roleId, nid, [&](LuaValue& d) {
        d.Set(U("根骨"), LuaValue::Num(lv));
        d.Set(U("灵性"), LuaValue::Num(lv));
        d.Set(U("力量"), LuaValue::Num(lv));
        d.Set(U("敏捷"), LuaValue::Num(lv));
        d.Set(U("潜力"), LuaValue::Num(potential));
        ApplyStats(d, st);
    }, err);
    if (!ok) return false;

    after.maxHp = st.maxHp;
    after.maxMp = st.maxMp;
    if (after.hp < 0) after.hp = st.maxHp;
    if (after.mp < 0) after.mp = st.maxMp;
    if (out) *out = after;
    Log("[SUMMON] 洗点 rid=%lld nid=%s 等级=%d 转生=%d 潜力=%d\n",
        roleId, nid.c_str(), lv, s.reincarn, potential);
    return true;
}

bool SetActive(long long roleId, const std::string& nid, bool active,
               std::string* err)
{
    std::vector<Summon> list;
    if (!LoadAll(roleId, list))
    {
        if (err) *err = "读取召唤表失败";
        return false;
    }
    if (!FindInList(list, nid, nullptr))
    {
        if (err) *err = "召唤兽不存在";
        return false;
    }

    // 通信.lua:57-67：参战时先清旧参战，再设置目标；传 false 时只清目标本身
    for (const auto& s : list)
    {
        if (!active && s.nid != nid) continue;
        const bool want = active && s.nid == nid;
        if (s.active == want) continue;
        std::string e;
        if (!MutateData(roleId, s.nid, [&](LuaValue& d) {
                d.Set(U("是否参战"), LuaValue::Bool(want));
            }, &e))
        {
            if (err) *err = e.empty() ? "写召唤表失败" : e;
            return false;
        }
    }
    Log("[SUMMON] 参战 rid=%lld nid=%s active=%d\n", roleId, nid.c_str(), active ? 1 : 0);
    return true;
}

bool SetWatching(long long roleId, const std::string& nid, bool watching,
                 std::string* err)
{
    std::vector<Summon> list;
    if (!LoadAll(roleId, list))
    {
        if (err) *err = "读取召唤表失败";
        return false;
    }
    if (!FindInList(list, nid, nullptr))
    {
        if (err) *err = "召唤兽不存在";
        return false;
    }

    // 通信.lua:153-170：观看时先删旧观看，再设置新观看；传 false 只清目标
    for (const auto& s : list)
    {
        if (!watching && s.nid != nid) continue;
        const bool want = watching && s.nid == nid;
        if (s.watching == want) continue;
        std::string e;
        if (!MutateData(roleId, s.nid, [&](LuaValue& d) {
                d.Set(U("是否观看"), LuaValue::Bool(want));
            }, &e))
        {
            if (err) *err = e.empty() ? "写召唤表失败" : e;
            return false;
        }
    }
    Log("[SUMMON] 观看 rid=%lld nid=%s watching=%d\n", roleId, nid.c_str(), watching ? 1 : 0);
    return true;
}

bool Train(long long roleId, const std::string& nid, int* outLoyalty, std::string* err)
{
    std::vector<Summon> list;
    if (!LoadAll(roleId, list))
    {
        if (err) *err = "读取召唤表失败";
        return false;
    }
    Summon s;
    if (!FindInList(list, nid, &s))
    {
        if (err) *err = "#Y召唤兽不存在";
        return false;
    }
    if (s.loyalty >= 100)
    {
        if (err) *err = "#Y召唤兽忠诚已满！";
        return false;
    }

    // 通信.lua:181-192：高级 +5，普通 +2；都没有则不扣、不提升
    int add = 0;
    if (Inventory::Get().CountNamed("高级宠物口粮") > 0)
    {
        if (!Inventory::Get().TakeNamed("高级宠物口粮", 1))
        {
            if (err) *err = "#Y扣除高级宠物口粮失败";
            return false;
        }
        add = 5;
    }
    else if (Inventory::Get().CountNamed("宠物口粮") > 0)
    {
        if (!Inventory::Get().TakeNamed("宠物口粮", 1))
        {
            if (err) *err = "#Y扣除宠物口粮失败";
            return false;
        }
        add = 2;
    }
    else
    {
        if (err) *err = "#Y你的包裹里没有宠物口粮";
        return false;
    }

    int loyalty = s.loyalty + add;
    if (loyalty > 100) loyalty = 100;
    if (!MutateData(roleId, nid, [&](LuaValue& d) {
            d.Set(U("忠诚"), LuaValue::Num(loyalty));
        }, err))
        return false;

    if (outLoyalty) *outLoyalty = loyalty;
    Log("[SUMMON] 驯养 rid=%lld nid=%s +%d 忠诚=%d\n", roleId, nid.c_str(), add, loyalty);
    return true;
}

bool Release(long long roleId, const std::string& nid, std::string* err)
{
    std::vector<Summon> list;
    if (!LoadAll(roleId, list))
    {
        if (err) *err = "读取召唤表失败";
        return false;
    }
    Summon s;
    if (!FindInList(list, nid, &s))
    {
        if (err) *err = "#Y召唤兽不存在";
        return false;
    }
    // 通信.lua:136-147
    if (!s.neidan.empty())
    {
        if (err) *err = "#Y拥有内丹的召唤兽无法放生";
        return false;
    }
    if (s.active)
    {
        if (err) *err = "#Y当前召唤兽参战中无法进行此操作";
        return false;
    }

    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        if (err) *err = "数据库打不开: " + db.LastError();
        return false;
    }
    SQLiteDB::Params q;
    q.push_back(nid);
    q.push_back((int64_t)roleId);
    const bool ok = db.Execute("DELETE FROM \"召唤\" WHERE nid = ? AND rid = ?", q);
    if (!ok && err) *err = "删除召唤兽失败: " + db.LastError();
    db.Close();
    if (ok) Log("[SUMMON] 放生 rid=%lld nid=%s 名称=%s\n", roleId, nid.c_str(), s.name.c_str());
    return ok;
}

// ---------------------------------------------------------------------------
//  lua 角色:角色_召唤物品使用(i, 召唤)（2-服务端\lua\对象\角色\物品.lua:632）
//     → item:使用(召唤.接口)；scripts\item\召唤兽\*.lua 各道具的效果在这里按名字落地。
//  可用的道具集合 = 物品脚本里的 对象 & 2（BattleItemDef::summon）。
// ---------------------------------------------------------------------------
static std::string StripMarkup(const std::string& in)
{
    std::string out;
    out.reserve(in.size());
    for (size_t i = 0; i < in.size(); )
    {
        if (in[i] == '#' && i + 1 < in.size())
        {
            const char n = in[i + 1];
            if (n == '#') { out += '#'; i += 2; continue; }
            if (n == 'r') { out += '\n'; i += 2; continue; }
            if (n == 'n' || n == 'b' || n == 'u' || n == 'K' || n == 'k' ||
                n == 'R' || n == 'G' || n == 'B' || n == 'W' || n == 'Y' || n == 'C')
            {
                i += 2;
                continue;
            }
            if (n == 'c' && i + 7 < in.size()) { i += 8; continue; }
            if (n >= '0' && n <= '9')
            {
                size_t j = i + 1;
                while (j < in.size() && in[j] >= '0' && in[j] <= '9' && j - i <= 3) ++j;
                i = j;
                continue;
            }
        }
        out += in[i];
        ++i;
    }
    return out;
}

ItemUseOutcome UseItemOnSummon(long long roleId, const std::string& nid, int bagSlotIndex)
{
    ItemUseOutcome out;

    std::vector<Summon> list;
    if (roleId <= 0 || !LoadAll(roleId, list))
    {
        out.msg = "读取召唤表失败";
        return out;
    }
    Summon s;
    if (!FindInList(list, nid, &s))
    {
        out.msg = "#Y召唤兽不存在";
        return out;
    }

    const std::vector<InvSlot>& slots = Inventory::Get().Slots();
    if (bagSlotIndex < 0 || bagSlotIndex >= (int)slots.size() || slots[bagSlotIndex].count <= 0)
    {
        out.msg = "#R该物品无法使用。";
        return out;
    }
    const InvSlot slot = slots[bagSlotIndex];
    const std::string name = slot.name;

    // 特殊道具的参数/等级/技能等都在物品「数据」blob 里（如 元气丹.参数、神之石.参数）
    LuaValue bagData;
    const bool hasBagData = (!slot.nid.empty()) && ItemStore::LoadItemData(slot.nid, &bagData);
    if (!hasBagData || bagData.type != LuaValue::Type::Table)
        bagData = LuaValue::Tab();
    auto bagStr = [&](const char* key) -> std::string {
        if (!bagData.Has(key)) return std::string();
        const LuaValue& v = bagData[U(key)];
        return (v.type == LuaValue::Type::String) ? v.str : std::string();
    };

    // 服务端口径：只有脚本里 召唤是否可用（对象 & 2）的道具才走 物品:使用(召唤)。
    //   本工程 BattleItemTable 的 summon 字段是兜底值（几乎全 1），所以按 lua 脚本目录
    //   生成的白名单 SummonUsable::Is 判定，等价于 lua 物品:取对象() & 2。
    if (!SummonUsable::Is(name.c_str()))
    {
        out.msg = "#R该物品无法使用。";
        return out;
    }
    const BattleItemDef* d = BattleItemByName(name.c_str());   // 药品/数值从战斗物品表取

    Stats st{};
    ComputeStats(s, &st);
    // lua 召唤:刷新属性 末尾叠坐骑技能后才给药：满血/百分比/封顶都吃刷新后的最大气血魔法
    {
        MountControl::Bonus mb;
        if (MountControl::BonusFor(roleId, 0, nid, &mb))
        {
            double hp = st.maxHp, mp = st.maxMp;
            double atk = st.atk, spd = st.speed;
            MountControl::ApplyToStats(mb, &hp, &mp, &atk, &spd);
            st.maxHp = (int)hp; st.maxMp = (int)mp;
            st.atk = (int)atk;  st.speed = (int)spd;
        }
    }
    const int curHp = (s.hp >= 0) ? s.hp : st.maxHp;
    const int curMp = (s.mp >= 0) ? s.mp : st.maxMp;

    // 具体效果：返回 true 表示已写入 blob
    bool applied = false;
    auto consume = [&]() -> ItemUseOutcome
    {
        const int before = (int)Inventory::Get().Slots().size();
        if (!Inventory::Get().TakeAt(bagSlotIndex, 1))
        {
            out.code = 0;
            out.msg = "#R该物品无法使用。";
            return out;
        }
        out.code = ((int)Inventory::Get().Slots().size() < before) ? 2 : 1;
        return out;
    };

    std::string err;
    std::string effect;

    // ---- scripts\item\召唤兽\宠物口粮.lua（+2）/ 高级宠物口粮.lua（+5）----
    if (name == "宠物口粮" || name == "高级宠物口粮")
    {
        const int add = (name == "高级宠物口粮") ? 5 : 2;
        if (s.loyalty >= 100)
        {
            out.msg = "#Y 当前召唤兽食用数量已达上限！";
            Log("[SUMMON] 使用物品失败 rid=%lld nid=%s 物品=%s 原因=忠诚已满\n",
                roleId, nid.c_str(), name.c_str());
            return out;
        }
        int loyalty = s.loyalty + add;
        if (loyalty > 100) loyalty = 100;
        applied = MutateData(roleId, nid, [&](LuaValue& v) {
            v.Set(U("忠诚"), LuaValue::Num(loyalty));
        }, &err);
        effect = "忠诚+" + std::to_string(loyalty - s.loyalty);
    }
    // ---- 亲密丹.lua（参数缺省 2000）/ 超级亲密丹.lua（参数缺省 100000）----
    else if (name == "亲密丹" || name == "超级亲密丹")
    {
        const double add = (name == "超级亲密丹") ? 100000.0 : 2000.0;
        const double now = s.intimacy + add;
        applied = MutateData(roleId, nid, [&](LuaValue& v) {
            v.Set(U("亲密"), LuaValue::Float(now));
        }, &err);
        // 亲密丹.lua：对象:常规提示('#Y你的%s增加了#G%s#R#Y点亲密。')
        out.msg = "#Y你的" + (s.name.empty() ? s.originName : s.name) +
                  "增加了#G" + std::to_string((long long)add) + "#R#Y点亲密。";
        effect = "亲密+" + std::to_string((long long)add);
    }
    // ---- 混元丹.lua → 对象:洗点()（召唤.lua:344，四维归等级，潜力=等级*4+转生*30）----
    else if (name == "混元丹")
    {
        const int lv = s.level;
        const int potential = lv * 4 + s.reincarn * 30;
        if (s.gugen == lv && s.ling == lv && s.li == lv && s.min == lv && s.potential == potential)
        {
            out.msg = "#Y当前召唤兽尚未加点！";
            Log("[SUMMON] 使用物品失败 rid=%lld nid=%s 物品=%s 原因=尚未加点\n",
                roleId, nid.c_str(), name.c_str());
            return out;
        }
        Summon after = s;
        after.gugen = after.ling = after.li = after.min = lv;
        after.potential = potential;
        Stats st2{};
        ComputeStats(after, &st2);
        applied = MutateData(roleId, nid, [&](LuaValue& v) {
            v.Set(U("根骨"), LuaValue::Num(lv));
            v.Set(U("灵性"), LuaValue::Num(lv));
            v.Set(U("力量"), LuaValue::Num(lv));
            v.Set(U("敏捷"), LuaValue::Num(lv));
            v.Set(U("潜力"), LuaValue::Num(potential));
            ApplyStats(v, st2);
        }, &err);
        effect = "洗点 潜力=" + std::to_string(potential);
    }
    // ---- scripts\item\召唤兽\召唤兽内丹.lua（对象=3，人物/召唤均可；本窗口只走召唤分支）----
    //   lua 物品:初始化 没有 技能 时从 17 个内丹里随机一个；
    //   使用(召唤.接口)：
    //     已有同技能 → 低等级内丹只补元气 150（元气满报错），否则原样返回；
    //     没有同技能 → 转生+1 个上限（最多 3 个）、转生/等级门槛校验 → 添加内丹并删除物品。
    else if (name == "召唤兽内丹")
    {
        static const char* kNeidanSkills[] = {
            "浩然正气", "暗渡陈仓", "借力打力", "凌波微步", "隔山打牛",
            "分光化影", "天魔解体", "小楼夜哭", "青面獠牙", "乘风破浪",
            "霹雳流星", "大海无量", "祝融取火", "红颜白发", "梅花三弄",
            "开天辟地", "万佛朝宗"
        };
        const int kNeidanSkillCount = (int)(sizeof(kNeidanSkills) / sizeof(kNeidanSkills[0]));

        // 物品 数据 blob 里的 技能/等级/转生/点化（lua 物品脚本字段，缺省 等级=1/转生=0/点化=0）
        LuaValue itemData;
        bool hasItemData = false;
        if (!slot.nid.empty())
            hasItemData = ItemStore::LoadItemData(slot.nid, &itemData);
        if (!hasItemData || itemData.type != LuaValue::Type::Table)
            itemData = LuaValue::Tab();

        std::string itemSkill;
        if (itemData.Has("技能") && itemData[U("技能")].type == LuaValue::Type::String)
            itemSkill = itemData[U("技能")].str;
        if (itemSkill.empty())
        {
            // lua 物品:初始化：self.技能 == nil → 随机 17 选 1
            itemSkill = kNeidanSkills[(kNeidanSkillCount > 0) ? (std::rand() % kNeidanSkillCount) : 0];
            itemData.Set(U("技能"), LuaValue::Str(itemSkill));
            // 老存档/新手剧情发放的内丹可能没有数据 blob，补一个，保证后续描述/重读稳定
            if (!slot.nid.empty())
                ItemStore::UpdateData(slot.nid, itemData);
        }

        const int itemLevel    = (int)DataInt(itemData, "等级", 1);
        const int itemReincarn = (int)DataInt(itemData, "转生", 0);
        const int itemDianhua  = (int)DataInt(itemData, "点化", 0);

        // lua 对象:取内丹是否存在(self.技能)
        bool sameSkill = false;
        for (const Neidan& nd : s.neidan)
        {
            if (nd.name == itemSkill)
            {
                sameSkill = true;
                break;
            }
        }

        if (sameSkill)
        {
            // 只有 等级<=30、0转、未点化 的内丹才补元气；否则 lua 直接 return，不消耗
            if (itemLevel <= 30 && itemReincarn == 0 && itemDianhua == 0)
            {
                // 服务端 接口:添加元气(150)：找当前缺口最大的内丹补，全部满则返回 nil
                int  best = -1;
                int  bestGap = 0;
                for (int i = 0; i < (int)s.neidan.size(); ++i)
                {
                    Neidan& nd = s.neidan[i];
                    const int gap = nd.maxYuanqi - nd.yuanqi;
                    if (gap > bestGap)
                    {
                        bestGap = gap;
                        best = i;
                    }
                }
                if (best < 0)
                {
                    out.msg = "#Y元气已满";
                    Log("[SUMMON] 使用物品失败 rid=%lld nid=%s 物品=%s 原因=元气已满\n",
                        roleId, nid.c_str(), name.c_str());
                    return out;
                }
                Neidan& nd = s.neidan[best];
                const int add = (bestGap > 150) ? 150 : bestGap;
                nd.yuanqi += add;

                applied = MutateData(roleId, nid, [&](LuaValue& v) {
                    v.Set(U("内丹"), NeidanArrayValue(s.neidan));
                }, &err);
                out.msg = "#Y" + nd.name + "#W内丹元气获得补充！";
                effect = nd.name + " 元气+" + std::to_string(add);
            }
            else
            {
                // lua 的第 48 行 return：已有同技能、但物品等级过高/已转生/已点化，原样不动
                out.code = 1;
                out.msg.clear();
                effect = "同技能内丹，不消耗";
                return out;
            }
        }
        else
        {
            // 可食用 = 对象.转生 + 1，最高 3（lua:51-57）
            int edible = s.reincarn + 1;
            if (edible > 3) edible = 3;
            if ((int)s.neidan.size() >= edible)
            {
                out.msg = "#Y最多使用" + std::to_string(edible) + "#Y个内丹";
                Log("[SUMMON] 使用物品失败 rid=%lld nid=%s 物品=%s 原因=内丹已满 %d\n",
                    roleId, nid.c_str(), name.c_str(), edible);
                return out;
            }

            // lua:59-63
            if (s.reincarn < itemReincarn ||
                (s.reincarn == itemReincarn && itemLevel > s.level))
            {
                out.msg = "#Y不可服用超过自身等级的内丹";
                Log("[SUMMON] 使用物品失败 rid=%lld nid=%s 物品=%s 原因=内丹等级/转生过高\n",
                    roleId, nid.c_str(), name.c_str());
                return out;
            }

            Neidan nd;
            nd.name      = itemSkill;
            nd.level     = (itemLevel > 0) ? itemLevel : 1;
            nd.reincarn  = itemReincarn;
            nd.dianhua   = itemDianhua;
            nd.maxYuanqi = 6000 + nd.level * 25;                 // 内丹.lua:刷新最大元气
            nd.yuanqi    = (int)DataInt(itemData, "元气", 6000);  // 存档属性_内丹.lua 默认 6000
            if (nd.yuanqi > nd.maxYuanqi) nd.yuanqi = nd.maxYuanqi;
            if (nd.yuanqi < 0) nd.yuanqi = 0;
            s.neidan.push_back(nd);

            applied = MutateData(roleId, nid, [&](LuaValue& v) {
                v.Set(U("内丹"), NeidanArrayValue(s.neidan));
            }, &err);
            out.msg = "#Y这只召唤兽学会了技能#G" + itemSkill + "#Y。";
            effect = "学会内丹 " + itemSkill + "（等级" + std::to_string(nd.level) + "）";
        }
    }
    // ---- scripts\item\召唤兽\九转易筋丸.lua ----
    else if (name == "九转易筋丸")
    {
        if (s.reincarn != 0)
        {
            out.msg = "#Y 转生过的召唤兽无法食用！";
            Log("[SUMMON] 使用物品失败 rid=%lld nid=%s 物品=%s 原因=已转生\n",
                roleId, nid.c_str(), name.c_str());
            return out;
        }
        Summon after = s;
        after.reincarn = 1;
        after.level = 0;
        after.gugen = after.ling = after.li = after.min = 0;
        after.potential = 30;
        after.exp = 0;
        after.maxExp = ExpNeed(0);
        after.grow += 0.1f;
        after.hp0 += 1;
        after.spd0 += 1;
        Stats st2{};
        ComputeStats(after, &st2);
        after.maxHp = st2.maxHp;
        after.maxMp = st2.maxMp;
        after.hp = st2.maxHp;
        after.mp = st2.maxMp;
        applied = MutateData(roleId, nid, [&](LuaValue& v) {
            v.Set(U("转生"), LuaValue::Num(1));
            v.Set(U("等级"), LuaValue::Num(0));
            v.Set(U("根骨"), LuaValue::Num(0));
            v.Set(U("灵性"), LuaValue::Num(0));
            v.Set(U("力量"), LuaValue::Num(0));
            v.Set(U("敏捷"), LuaValue::Num(0));
            v.Set(U("潜力"), LuaValue::Num(30));
            v.Set(U("经验"), LuaValue::Num(0));
            v.Set(U("最大经验"), LuaValue::Num((double)after.maxExp));
            SetGrow(v, after.grow);
            v.Set(U("初血"), LuaValue::Num(after.hp0));
            v.Set(U("初敏"), LuaValue::Num(after.spd0));
            ApplyStats(v, st2);
            v.Set(U("气血"), LuaValue::Num(after.hp));
            v.Set(U("魔法"), LuaValue::Num(after.mp));
        }, &err);
        out.msg = "#Y你的召唤兽已经转生，等级归零，成长率提高了0.1。";
        effect = "九转易筋丸 转生=1 成长+" + std::to_string(0.1f);
    }
    // ---- scripts\item\召唤兽\伐骨洗髓丹.lua ----
    else if (name == "伐骨洗髓丹")
    {
        if (s.dragonBoneCount <= 0)
        {
            out.msg = "#Y 当前召唤兽尚未未食用过龙之骨！";
            Log("[SUMMON] 使用物品失败 rid=%lld nid=%s 物品=%s 原因=没有龙之骨\n",
                roleId, nid.c_str(), name.c_str());
            return out;
        }
        Summon after = s;
        after.grow -= (float)after.dragonBoneCount * 0.01f;
        after.hp0  -= after.dragonBoneHp;
        after.mp0  -= after.dragonBoneMp;
        after.atk0 -= after.dragonBoneAtk;
        after.spd0 -= after.dragonBoneSpd;
        after.dragonBoneCount = 0;
        after.dragonBoneHp = after.dragonBoneMp = after.dragonBoneAtk = after.dragonBoneSpd = 0;
        Stats st2{};
        ComputeStats(after, &st2);
        after.maxHp = st2.maxHp;
        after.maxMp = st2.maxMp;
        if (after.hp > st2.maxHp) after.hp = st2.maxHp;
        if (after.mp > st2.maxMp) after.mp = st2.maxMp;
        applied = MutateData(roleId, nid, [&](LuaValue& v) {
            SetGrow(v, after.grow);
            v.Set(U("初血"), LuaValue::Num(after.hp0));
            v.Set(U("初法"), LuaValue::Num(after.mp0));
            v.Set(U("初攻"), LuaValue::Num(after.atk0));
            v.Set(U("初敏"), LuaValue::Num(after.spd0));
            v.Set(U("龙之骨"), DragonBoneValue(after));
            ApplyStats(v, st2);
            v.Set(U("气血"), LuaValue::Num(after.hp));
            v.Set(U("魔法"), LuaValue::Num(after.mp));
        }, &err);
        out.msg = "#Y你的召唤兽的龙之骨效果已经被洗掉了。";
        effect = "伐骨洗髓丹 清除龙之骨";
    }
    // ---- scripts\item\召唤兽\龙之骨.lua ----
    else if (name == "龙之骨")
    {
        const int maxCount = (s.dianhua != 0) ? 5 : 3;
        if (s.dragonBoneCount >= maxCount)
        {
            out.msg = "#Y 当前召唤兽食用次数已达上限，无法食用！";
            Log("[SUMMON] 使用物品失败 rid=%lld nid=%s 物品=%s 原因=龙之骨上限 %d\n",
                roleId, nid.c_str(), name.c_str(), maxCount);
            return out;
        }
        Summon after = s;
        const int jl = std::rand() % 5 + 1;
        int addHp = 0, addMp = 0, addAtk = 0, addSpd = 0;
        if (jl == 1)      { addHp = addMp = addAtk = addSpd = 2; }
        else if (jl == 2) { addSpd = 6; }
        else if (jl == 3) { addMp = 6; }
        else if (jl == 4) { addAtk = 6; }
        else              { addHp = 6; }
        after.hp0  += addHp;
        after.mp0  += addMp;
        after.atk0 += addAtk;
        after.spd0 += addSpd;
        after.dragonBoneHp  += addHp;
        after.dragonBoneMp  += addMp;
        after.dragonBoneAtk += addAtk;
        after.dragonBoneSpd += addSpd;
        after.dragonBoneCount++;
        after.grow += 0.01f;
        Stats st2{};
        ComputeStats(after, &st2);
        after.maxHp = st2.maxHp;
        after.maxMp = st2.maxMp;
        after.hp = st2.maxHp;
        after.mp = st2.maxMp;
        applied = MutateData(roleId, nid, [&](LuaValue& v) {
            SetGrow(v, after.grow);
            v.Set(U("初血"), LuaValue::Num(after.hp0));
            v.Set(U("初法"), LuaValue::Num(after.mp0));
            v.Set(U("初攻"), LuaValue::Num(after.atk0));
            v.Set(U("初敏"), LuaValue::Num(after.spd0));
            v.Set(U("龙之骨"), DragonBoneValue(after));
            ApplyStats(v, st2);
            v.Set(U("气血"), LuaValue::Num(after.hp));
            v.Set(U("魔法"), LuaValue::Num(after.mp));
        }, &err);
        out.msg = "#Y你的召唤兽吃掉龙之骨后，属性得到了提升。";
        effect = "龙之骨 次数=" + std::to_string(after.dragonBoneCount);
    }
    // ---- scripts\item\召唤兽\龙涎丸.lua（只对类型 4 有效，最多 9 次）----
    else if (name == "龙涎丸")
    {
        if (s.type != 4)
        {
            out.msg = "#Y 当前召唤兽类型无法食用！";
            Log("[SUMMON] 使用物品失败 rid=%lld nid=%s 物品=%s 原因=类型%d\n",
                roleId, nid.c_str(), name.c_str(), s.type);
            return out;
        }
        if (s.longyanCount >= 9)
        {
            out.msg = "#Y 当前召唤兽食用次数已达上限，无法食用！";
            Log("[SUMMON] 使用物品失败 rid=%lld nid=%s 物品=%s 原因=龙涎丸上限\n",
                roleId, nid.c_str(), name.c_str());
            return out;
        }
        Summon after = s;
        after.longyanCount++;
        after.grow += 0.02f;
        if (after.longyanCount >= 9)
        {
            // lua 请求召唤染色方案(外形)：有 .pp 才随机方案，不挑守护专用色。
            uint32_t dye = PpPalette::RandomDye(after.shape, false);
            if (dye) after.dyeColor = dye;
        }
        Stats st2{};
        ComputeStats(after, &st2);
        after.maxHp = st2.maxHp;
        after.maxMp = st2.maxMp;
        applied = MutateData(roleId, nid, [&](LuaValue& v) {
            SetGrow(v, after.grow);
            v.Set(U("龙涎丸"), LuaValue::Num(after.longyanCount));
            v.Set(U("染色"), LuaValue::Num((double)after.dyeColor));
            ApplyStats(v, st2);
        }, &err);
        out.msg = "#Y你的召唤兽吃下龙涎丸，成长率增加了0.02。";
        effect = "龙涎丸 次数=" + std::to_string(after.longyanCount);
    }
    // ---- scripts\item\召唤兽\元气丹.lua / 超级元气丹.lua ----
    else if (name == "元气丹" || name == "超级元气丹")
    {
        std::string tplName;
        if (name == "元气丹")
        {
            tplName = bagStr("参数");
            if (tplName.empty())
            {
                out.msg = "#Y获取元气丹数据失败,无法使用";
                return out;
            }
        }
        else
            tplName = s.originName;

        const SummonTpl* tpl = SummonByName(tplName.c_str());
        if (!tpl)
        {
            out.msg = "#Y获取元气丹数据失败,无法使用";
            return out;
        }
        if (s.type > 2 || s.shape == 2111 || s.shape == 2114 || s.shape == 2203 ||
            s.shape != tpl->shape)
        {
            out.msg = "#Y这只召唤兽无法使用元气丹";
            return out;
        }
        const float gain = SummonYuanqiGain(tplName);
        const float extra = (float)s.dragonBoneCount * 0.01f + (float)s.reincarn * 0.1f;
        if (s.grow >= tpl->grow + gain + extra - 0.0001f)
        {
            out.msg = "#Y你的召唤兽已经是高成长了";
            return out;
        }
        if (s.grow - extra < tpl->grow - 0.0001f)
        {
            out.msg = "#Y你的召唤兽成长率未满,还是不要吃元气丹的好#17";
            return out;
        }
        Summon after = s;
        after.grow += gain;
        const bool colorChanged = ((std::rand() % 100) < 20) &&
                                  (PpPalette::SchemeCount(after.shape) > 0);
        if (colorChanged) after.dyeColor = PpPalette::RandomDye(after.shape);
        Stats st2{};
        ComputeStats(after, &st2);
        applied = MutateData(roleId, nid, [&](LuaValue& v) {
            SetGrow(v, after.grow);
            if (colorChanged) v.Set(U("染色"), LuaValue::Num((double)after.dyeColor));
            ApplyStats(v, st2);
        }, &err);
        out.msg = "#Y你的召唤兽一口吞下元气丹，身体发生了一些奇异的变化。";
        if (colorChanged) out.msg += "#Y你的召唤兽颜色发生了变化。#17";
        effect = "元气丹 成长+" + std::to_string(gain);
    }
    // ---- scripts\item\召唤兽\变色丹.lua / 超级变色丹.lua ----
    else if (name == "变色丹" || name == "超级变色丹")
    {
        std::string tplName;
        if (name == "变色丹")
        {
            tplName = bagStr("参数");
            if (tplName.empty())
            {
                out.msg = "#Y获取变色丹数据失败,无法使用";
                return out;
            }
        }
        else
            tplName = s.originName;

        const SummonTpl* tpl = SummonByName(tplName.c_str());
        if (!tpl)
        {
            out.msg = "#Y获取变色丹数据失败,无法使用";
            return out;
        }
        if (s.type > 2 || s.shape == 2111 || s.shape == 2114 || s.shape == 2203 ||
            s.shape != tpl->shape)
        {
            out.msg = "#Y这只召唤兽无法使用变色丹";
            return out;
        }
        // lua 客户端请求召唤染色方案(外形)：没有 shape/char/<外形>/00.pp 就返回 nil，
        // 服务端 use 变色丹 返回 false → “这类召唤兽无法变色”。
        if (PpPalette::SchemeCount(s.shape) <= 0)
        {
            out.msg = "#Y这类召唤兽无法变色";
            return out;
        }
        const float gain = SummonYuanqiGain(tplName);
        const float extra = (float)s.dragonBoneCount * 0.01f + (float)s.reincarn * 0.1f;
        if (s.grow - extra < tpl->grow + gain - 0.0001f)
        {
            out.msg = "#Y只可以对高成长召唤兽使用变色丹";
            return out;
        }
        Summon after = s;
        after.dyeColor = PpPalette::RandomDye(after.shape);
        applied = MutateData(roleId, nid, [&](LuaValue& v) {
            v.Set(U("染色"), LuaValue::Num((double)after.dyeColor));
        }, &err);
        out.msg = "#Y你的召唤兽颜色发生了奇异的变化。";
        effect = "变色丹 染色=" + std::to_string(after.dyeColor);
    }
    // ---- scripts\item\召唤兽\神之石.lua ----
    else if (name == "神之石")
    {
        const std::string attr = bagStr("参数");
        if (attr != "根骨" && attr != "灵性" && attr != "力量" && attr != "敏捷")
        {
            out.msg = "#Y你的召唤兽没有可扣的属性点了";
            return out;
        }
        Summon after = s;
        int* field = nullptr;
        int  cur = 0;
        if (attr == "根骨") { field = &after.gugen; cur = after.gugen; }
        else if (attr == "灵性") { field = &after.ling; cur = after.ling; }
        else if (attr == "力量") { field = &after.li; cur = after.li; }
        else if (attr == "敏捷") { field = &after.min; cur = after.min; }
        if (!field || cur <= after.level + 10)
        {
            out.msg = "#Y你的召唤兽没有可扣的属性点了";
            return out;
        }
        *field -= 10;
        after.potential += 10;
        Stats st2{};
        ComputeStats(after, &st2);
        after.maxHp = st2.maxHp;
        after.maxMp = st2.maxMp;
        if (after.hp > st2.maxHp) after.hp = st2.maxHp;
        if (after.mp > st2.maxMp) after.mp = st2.maxMp;
        applied = MutateData(roleId, nid, [&](LuaValue& v) {
            v.Set(U("根骨"), LuaValue::Num(after.gugen));
            v.Set(U("灵性"), LuaValue::Num(after.ling));
            v.Set(U("力量"), LuaValue::Num(after.li));
            v.Set(U("敏捷"), LuaValue::Num(after.min));
            v.Set(U("潜力"), LuaValue::Num(after.potential));
            ApplyStats(v, st2);
            v.Set(U("气血"), LuaValue::Num(after.hp));
            v.Set(U("魔法"), LuaValue::Num(after.mp));
        }, &err);
        out.msg = "#Y洗点成功,你的召唤兽减少了10点" + attr;
        effect = "神之石 洗点 " + attr;
    }
    // ---- scripts\item\召唤兽\聚魄丹.lua ----
    // lua 接口:解除技能格子：只在「封印」还有剩余时 封印-1 / 已开+1；
    // 「未开启」不归聚魄丹管（点化/启灵/木息才动它），数量减 1 由调用方按 applied 处理。
    else if (name == "聚魄丹")
    {
        if (s.skillSlots.sealed <= 0)
        {
            out.msg = "#Y 当前召唤兽技能格子已达到上限！";
            Log("[SUMMON] 使用物品失败 rid=%lld nid=%s 物品=聚魄丹 原因=封印=0\n",
                roleId, nid.c_str());
            return out;
        }
        Summon after = s;
        after.skillSlots.sealed--;
        after.skillSlots.opened++;
        applied = MutateData(roleId, nid, [&](LuaValue& v) {
            v.Set(U("技能格子"), SkillSlotsValue(after.skillSlots));
        }, &err);
        out.msg = "#Y你的" + (s.name.empty() ? s.originName : s.name) + "已开启一个技能格子！";
        effect = "聚魄丹 已开=" + std::to_string(after.skillSlots.opened) +
                 " 封印=" + std::to_string(after.skillSlots.sealed);
    }
    // ---- scripts\item\召唤兽\灵兽要诀.lua ----
    else if (name == "灵兽要诀")
    {
        const int opened = s.skillSlots.opened > 0 ? s.skillSlots.opened : 1;
        if ((int)s.learnedSkills.size() >= opened)
        {
            out.msg = "#Y你的召唤兽没有空闲的技能格子。";
            return out;
        }
        static const char* kLearn[] = { "神工鬼力", "倍道兼行", "源泉万斛", "帐饮东都" };
        const int kLearnCount = (int)(sizeof(kLearn) / sizeof(kLearn[0]));
        std::string pick;
        for (int attempt = 0; attempt < 8; ++attempt)
        {
            const char* cand = kLearn[std::rand() % kLearnCount];
            if (std::find(s.learnedSkills.begin(), s.learnedSkills.end(), cand) == s.learnedSkills.end())
            {
                pick = cand;
                break;
            }
        }
        if (pick.empty())
        {
            out.msg = "#Y你的召唤兽已经学会了所有灵兽要诀技能。";
            return out;
        }
        Summon after = s;
        after.learnedSkills.push_back(pick);
        after.skills.push_back(pick); // 战斗构建读 技能，领悟技能同时写入保证参战可用
        applied = MutateData(roleId, nid, [&](LuaValue& v) {
            v.Set(U("领悟技能"), StrArrayValue(after.learnedSkills));
            v.Set(U("技能"), StrArrayValue(after.skills));
        }, &err);
        out.msg = "#Y你的召唤兽学会了#G" + pick + "#Y。";
        effect = "灵兽要诀 " + pick;
    }
    // ---- scripts\item\召唤兽\内丹精华.lua（补 50 元气）----
    else if (name == "内丹精华")
    {
        int best = -1, bestGap = 0;
        for (int i = 0; i < (int)s.neidan.size(); ++i)
        {
            const int gap = s.neidan[i].maxYuanqi - s.neidan[i].yuanqi;
            if (gap > bestGap) { bestGap = gap; best = i; }
        }
        if (best < 0)
        {
            out.msg = "#Y当前召唤兽的内丹元气已满。";
            return out;
        }
        Summon after = s;
        const int add = std::min(50, bestGap);
        after.neidan[best].yuanqi += add;
        applied = MutateData(roleId, nid, [&](LuaValue& v) {
            v.Set(U("内丹"), NeidanArrayValue(after.neidan));
        }, &err);
        out.msg = "#Y" + after.neidan[best].name + "#W内丹元气获得补充！";
        effect = "内丹精华 元气+" + std::to_string(add);
    }
    // ---- scripts\item\召唤兽\凝精聚气丹.lua（内丹 +500000 经验）----
    else if (name == "凝精聚气丹")
    {
        std::vector<int> candidates;
        for (int i = 0; i < (int)s.neidan.size(); ++i)
        {
            const Neidan& nd = s.neidan[i];
            bool okCap = true;
            if (nd.reincarn == 0 && nd.level >= 100) okCap = false;
            if (nd.reincarn == 1 && nd.level >= 120) okCap = false;
            if (nd.reincarn == 2 && nd.level >= 140) okCap = false;
            if (nd.reincarn == 3 && nd.level >= 170) okCap = false;
            bool okLevel = false;
            if (s.reincarn == 0) okLevel = nd.level <= s.level;
            else if (s.reincarn == 1)
                okLevel = (nd.level <= s.level && nd.reincarn == 1) || (nd.level <= 120 && nd.reincarn < 1);
            else if (s.reincarn == 2)
                okLevel = (nd.level <= s.level && nd.reincarn == 2) || (nd.level <= 140 && nd.reincarn < 2);
            else
                okLevel = (nd.level <= s.level && nd.reincarn == 3) || (nd.level <= 170 && nd.reincarn < 3);
            if (okCap && okLevel) candidates.push_back(i);
        }
        if (candidates.empty())
        {
            out.msg = "#Y召唤兽内丹等级已达上限或身上没有内丹。";
            return out;
        }
        Summon after = s;
        const int idx = candidates[std::rand() % (int)candidates.size()];
        Neidan& nd = after.neidan[idx];
        nd.exp += 500000;
        while (true)
        {
            const long long need = NeidanExpNeed(nd.level);
            if (nd.exp < need) break;
            nd.exp -= need;
            nd.level++;
            nd.maxYuanqi = 6000 + nd.level * 25;
            if (nd.yuanqi > nd.maxYuanqi) nd.yuanqi = nd.maxYuanqi;
        }
        applied = MutateData(roleId, nid, [&](LuaValue& v) {
            v.Set(U("内丹"), NeidanArrayValue(after.neidan));
        }, &err);
        out.msg = "#Y" + after.neidan[idx].name + "#W内丹获得了500000点经验！";
        effect = "凝精聚气丹 内丹经验+500000 等级=" + std::to_string(after.neidan[idx].level);
    }
    // ---- scripts\item\召唤兽\神兽丹.lua / 超级神兽丹.lua ----
    else if (name == "神兽丹" || name == "超级神兽丹")
    {
        const long long addExp = (name == "超级神兽丹") ? 8880000LL : 100000LL;
        int cap = 100;
        if (s.reincarn == 1) cap = 120;
        else if (s.reincarn == 2) cap = 140;
        else if (s.reincarn >= 3) cap = 170;
        if (s.level >= cap && s.exp >= s.maxExp)
        {
            out.msg = "#Y你的召唤兽等级已达上限，无法使用。";
            return out;
        }
        Summon after = s;
        if (after.maxExp <= 0) after.maxExp = ExpNeed(after.level);
        after.exp += addExp;
        int levels = 0;
        while (after.level < cap && after.exp >= after.maxExp)
        {
            after.exp -= after.maxExp;
            after.level++;
            after.gugen++;
            after.ling++;
            after.li++;
            after.min++;
            after.potential += 4;
            after.loyalty = 100;
            after.maxExp = ExpNeed(after.level);
            after.intimacy += after.level * 15;
            levels++;
        }
        if (after.level >= cap && after.exp > after.maxExp) after.exp = after.maxExp;
        Stats st2{};
        ComputeStats(after, &st2);
        after.maxHp = st2.maxHp;
        after.maxMp = st2.maxMp;
        after.hp = st2.maxHp;
        after.mp = st2.maxMp;
        applied = MutateData(roleId, nid, [&](LuaValue& v) {
            v.Set(U("等级"), LuaValue::Num(after.level));
            v.Set(U("经验"), LuaValue::Num((double)after.exp));
            v.Set(U("最大经验"), LuaValue::Num((double)after.maxExp));
            v.Set(U("根骨"), LuaValue::Num(after.gugen));
            v.Set(U("灵性"), LuaValue::Num(after.ling));
            v.Set(U("力量"), LuaValue::Num(after.li));
            v.Set(U("敏捷"), LuaValue::Num(after.min));
            v.Set(U("潜力"), LuaValue::Num(after.potential));
            v.Set(U("忠诚"), LuaValue::Num(after.loyalty));
            v.Set(U("亲密"), LuaValue::Float(after.intimacy));
            ApplyStats(v, st2);
            v.Set(U("气血"), LuaValue::Num(after.hp));
            v.Set(U("魔法"), LuaValue::Num(after.mp));
        }, &err);
        out.msg = "#Y你的召唤兽获得了" + std::to_string(addExp) + "点经验";
        if (levels > 0) out.msg += "，升了" + std::to_string(levels) + "级。";
        effect = "神兽丹 经验+" + std::to_string(addExp) + " 等级=" + std::to_string(after.level);
    }
    // ---- 药品（scripts\item\药物\加血|加蓝）：对象:增减气血/魔法 ----

    //   BattleItemTable 里 kind 1/2 且描述带 +HP/+MP 的才是药；
    //   宠物口粮等在表里被兜底成 kind=1/200，靠描述区分。
    else if (d && (d->kind == 1 || d->kind == 2))
    {
        const char* esc = "该物品无法使用。";
        const bool addHpTag = d->desc && std::strstr(d->desc, "+HP");
        const bool addMpTag = d->desc && std::strstr(d->desc, "+MP");
        const bool looksDrug = addHpTag || addMpTag;
        if (!looksDrug)
        {
            out.msg = "#Y该物品暂未支持。";
            Log("[SUMMON] 使用物品失败 rid=%lld nid=%s 物品=%s 原因=无药品描述\n",
                roleId, nid.c_str(), name.c_str());
            return out;
        }
        const bool percent = (d->desc && std::strchr(d->desc, '%'));
        auto addValue = [&](int maxV, int curV) -> int {
            if (maxV <= 0) return curV;
            long long add = d->value;
            if (add <= 0) add = 0;
            if (percent) add = (long long)((double)maxV * (double)d->value / 100.0 + 0.5);
            int now = curV + (int)add;
            if (now > maxV) now = maxV;
            return now;
        };

        // lua 双加药品（五龙圣丹/华韵流光/太乙玄黄丹…）：同时增减气血和魔法。
        if (addHpTag && addMpTag)
        {
            if ((st.maxHp > 0 && curHp >= st.maxHp) && (st.maxMp > 0 && curMp >= st.maxMp))
            {
                out.msg = "#Y你的召唤已经满血满魔！";
                Log("[SUMMON] 使用物品失败 rid=%lld nid=%s 物品=%s 原因=满血满魔\n",
                    roleId, nid.c_str(), name.c_str());
                return out;
            }
            const int newHp = addValue(st.maxHp, curHp);
            const int newMp = addValue(st.maxMp, curMp);
            applied = MutateData(roleId, nid, [&](LuaValue& v) {
                v.Set(U("气血"), LuaValue::Num(newHp));
                v.Set(U("魔法"), LuaValue::Num(newMp));
            }, &err);
            effect = "气血+" + std::to_string(newHp - curHp) + " 魔法+" + std::to_string(newMp - curMp);
            out.msg = "#Y你的召唤气血和魔法都得到了恢复。";
        }
        else
        {
            const bool isHp = addHpTag;
            const int maxV = isHp ? st.maxHp : st.maxMp;
            const int curV = isHp ? curHp : curMp;
            if (maxV > 0 && curV >= maxV)
            {
                out.msg = isHp ? "#Y你的召唤已经满血！" : "#Y你的召唤已经满魔！";
                Log("[SUMMON] 使用物品失败 rid=%lld nid=%s 物品=%s 原因=%s\n",
                    roleId, nid.c_str(), name.c_str(), isHp ? "满血" : "满魔");
                return out;
            }
            if (d->value <= 0)
            {
                out.msg = esc;
                return out;
            }
            const int now = addValue(maxV, curV);
            const char* key = isHp ? "气血" : "魔法";
            applied = MutateData(roleId, nid, [&](LuaValue& v) {
                v.Set(U(key), LuaValue::Num(now));
            }, &err);
            effect = std::string(isHp ? "气血" : "魔法") + "+" + std::to_string(now - curV);
        }
    }
    else
    {
        // 元气丹/神兽丹/龙之骨/九转易筋丸/聚魄丹/灵兽要诀/内丹… 这些效果依赖本工程
        // 还没有的字段（成长率重算、技能格、内丹、龙之骨）→ 不假装成功，明确提示。
        out.msg = "#Y该物品暂未支持。";
        Log("[SUMMON] 使用物品失败 rid=%lld nid=%s 物品=%s 原因=暂未支持\n",
            roleId, nid.c_str(), name.c_str());
        return out;
    }

    if (!applied)
    {
        out.msg = err.empty() ? "#R该物品无法使用。" : StripMarkup(err);
        Log("[SUMMON] 使用物品失败 rid=%lld nid=%s 物品=%s 原因=%s\n",
            roleId, nid.c_str(), name.c_str(), out.msg.c_str());
        return out;
    }

    out.msg = StripMarkup(out.msg);
    out.effect = effect;
    Log("[SUMMON] 使用物品 rid=%lld nid=%s 物品=%s 效果=%s\n",
        roleId, nid.c_str(), name.c_str(), effect.c_str());
    return consume();
}

// lua 对象/召唤/通信.lua:326 召唤:召唤_炼妖(q)
SummonStore::RefineOutcome Refine(long long roleId, const std::string& nid,
                                                int bagSlotIndex)
{
    RefineOutcome out;
    std::vector<Summon> list;
    if (roleId <= 0 || !LoadAll(roleId, list))
    {
        out.msg = "#R读取召唤表失败";
        return out;
    }

    Summon s;
    if (!FindInList(list, nid, &s))
    {
        out.msg = "#R召唤兽不存在";
        return out;
    }

    const std::vector<InvSlot>& slots = Inventory::Get().Slots();
    if (bagSlotIndex < 0 || bagSlotIndex >= (int)slots.size() || slots[bagSlotIndex].count <= 0)
    {
        out.msg = "#R请先选择炼妖物品。";
        return out;
    }

    const InvSlot slot = slots[bagSlotIndex];
    const std::string name = slot.name;

    LuaValue data;
    if (!slot.nid.empty()) ItemStore::LoadItemData(slot.nid, &data);
    if (data.type != LuaValue::Type::Table) data = LuaValue::Tab();
    const LuaValue* param = data.Has("参数") ? &data[U("参数")] : nullptr;

    // 卧龙丹：清空炼妖（通信.lua 先判卧龙丹，不受次数上限限制）
    if (name == "卧龙丹")
    {
        bool ok = MutateData(roleId, nid, [&](LuaValue& v) {
            v.Set(U("炼妖"), LuaValue::Arr());
        }, nullptr);
        if (!ok)
        {
            out.msg = "#R炼妖数据写入失败。";
            return out;
        }
        if (!Inventory::Get().TakeAt(bagSlotIndex, 1))
        {
            out.msg = "#R该物品无法使用。";
            return out;
        }
        out.code = 2;
        out.msg = "#Y炼妖属性已清除。";
        out.effect = "卧龙丹 清空炼妖";
        Log("[SUMMON] 炼妖 rid=%lld nid=%s 卧龙丹 清空\n", roleId, nid.c_str());
        return out;
    }

    // 金柳露系：等级归零 / 经验归零 / 按极品率重掷成长与初值（通信.lua:386-427）
    if (name == "金柳露" || name == "高级金柳露" || name == "超级金柳露")
    {
        const SummonTpl* tpl = SummonByName((s.originName.empty() ? s.name : s.originName).c_str());
        if (!tpl)
        {
            out.msg = "#R找不到该召唤兽的初始数据。";
            return out;
        }
        struct Rate { double all, grow, init, crit; };
        Rate rate = { 0.10, 0.20, 0.15, 0.00 };
        if (name == "高级金柳露") rate = { 0.15, 0.30, 0.20, 0.03 };
        if (name == "超级金柳露") rate = { 0.40, 0.20, 0.20, 0.12 };
        const double r = (double)std::rand() / (double)RAND_MAX;

        float  grow = tpl->grow;
        int    hp0 = tpl->hp0, mp0 = tpl->mp0, atk0 = tpl->atk0, spd0 = tpl->spd0;
        auto randRange = [](double lo, double hi) {
            const double u = (double)std::rand() / (double)RAND_MAX;
            return lo + (hi - lo) * u;
        };
        if (r <= rate.all)
        {
            // 全满：成长、初值全满
        }
        else if (r <= rate.all + rate.grow)
        {
            // 满成长：成长满，初值 80%~100%
            hp0 = (int)(tpl->hp0 * randRange(0.8, 1.0));
            mp0 = (int)(tpl->mp0 * randRange(0.8, 1.0));
            atk0 = (int)(tpl->atk0 * randRange(0.8, 1.0));
            spd0 = (int)(tpl->spd0 * randRange(0.8, 1.0));
        }
        else if (r <= rate.all + rate.grow + rate.init)
        {
            // 满初值：初值满，成长 80%~100%
            grow = (float)randRange(tpl->grow * 0.8, tpl->grow);
        }
        else
        {
            grow = (float)randRange(tpl->grow * 0.8, tpl->grow);
            hp0 = (int)(tpl->hp0 * randRange(0.8, 1.0));
            mp0 = (int)(tpl->mp0 * randRange(0.8, 1.0));
            atk0 = (int)(tpl->atk0 * randRange(0.8, 1.0));
            spd0 = (int)(tpl->spd0 * randRange(0.8, 1.0));
        }
        if (r > rate.all && r <= rate.all + rate.grow + rate.init + rate.crit)
        {
            // 暴成长：成长在原基础上再随机 0~100%
            grow = (float)(tpl->grow + tpl->grow * randRange(0.0, 1.0));
        }
        // lua 速度是 随机数(0.8,1.0) 再按 1000 取整
        spd0 = (int)(spd0 * randRange(0.8, 1.0));

        // 洗点：等级 0，四维 0，潜力 0
        const long long maxExp = ExpNeed(0);
        Summon after = s;
        after.level = 0;
        after.exp = 0;
        after.maxExp = maxExp;
        after.grow = grow;
        after.hp0 = hp0; after.mp0 = mp0; after.atk0 = atk0; after.spd0 = spd0;
        after.gugen = after.ling = after.li = after.min = 0;
        after.potential = 0;
        Stats st{};
        ComputeStats(after, &st);

        std::string err;
        bool ok = MutateData(roleId, nid, [&](LuaValue& v) {
            v.Set(U("等级"), LuaValue::Num(0));
            v.Set(U("经验"), LuaValue::Num(0));
            v.Set(U("最大经验"), LuaValue::Num((long long)maxExp));
            SetGrow(v, grow);
            v.Set(U("初血"), LuaValue::Num(hp0));
            v.Set(U("初法"), LuaValue::Num(mp0));
            v.Set(U("初攻"), LuaValue::Num(atk0));
            v.Set(U("初敏"), LuaValue::Num(spd0));
            v.Set(U("根骨"), LuaValue::Num(0));
            v.Set(U("灵性"), LuaValue::Num(0));
            v.Set(U("力量"), LuaValue::Num(0));
            v.Set(U("敏捷"), LuaValue::Num(0));
            v.Set(U("潜力"), LuaValue::Num(0));
            v.Set(U("气血"), LuaValue::Num(st.maxHp));
            v.Set(U("魔法"), LuaValue::Num(st.maxMp));
            ApplyStats(v, st);
        }, &err);
        if (!ok)
        {
            out.msg = "#R炼妖写入失败：" + StripMarkup(err);
            return out;
        }
        if (!Inventory::Get().TakeAt(bagSlotIndex, 1))
        {
            out.msg = "#R该物品无法使用。";
            return out;
        }
        out.code = 2;
        {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%.3f", grow);
            out.msg = "#Y你的召唤兽已洗成 0 级，成长 " + std::string(buf) + "。";
        }
        out.effect = name + " 重洗 成长=" + std::to_string(grow);
        Log("[SUMMON] 炼妖 rid=%lld nid=%s 物品=%s 成长=%.3f 初值=%d/%d/%d/%d\n",
            roleId, nid.c_str(), name.c_str(), grow, hp0, mp0, atk0, spd0);
        return out;
    }

    // 盘古石：参数必须是 4 个值的表，追加 抗风/抗水/抗雷/抗火 各 1 项
    if (name == "盘古石")
    {
        if (!param || param->type != LuaValue::Type::Array || !param->arr || param->arr->size() != 4)
        {
            out.msg = "#R盘古石参数错误。";
            return out;
        }
        const int limit = 5 + s.reincarn * 3;
        if ((int)s.refine.size() >= limit)
        {
            out.msg = "#Y炼妖次数已满。";
            return out;
        }
        std::map<std::string, double> one;
        const char* keys[4] = { "抗风", "抗水", "抗雷", "抗火" };
        for (int i = 0; i < 4; ++i)
        {
            const LuaValue& e = param->arr->at(i);
            double val = e.type == LuaValue::Type::Number ? (e.isfloat ? e.fval : (double)e.num) : 0.0;
            one[keys[i]] = val;
        }
        s.refine.push_back(one);
        std::string err;
        bool ok = MutateData(roleId, nid, [&](LuaValue& v) {
            v.Set(U("炼妖"), RefineArrayValue(s.refine));
        }, &err);
        if (!ok)
        {
            out.msg = "#R炼妖写入失败：" + StripMarkup(err);
            return out;
        }
        if (!Inventory::Get().TakeAt(bagSlotIndex, 1))
        {
            out.msg = "#R该物品无法使用。";
            return out;
        }
        out.code = 2;
        out.msg = "#Y炼妖成功，抗性已增加。";
        out.effect = "盘古石 抗风/抗水/抗雷/抗火";
        return out;
    }

    // 11 种法抗物品：灵犀角/云罗帐/五溪散/雪蟾蜍/沧海珠/蓝田玉/烈焰砂/霄汉鼎/忆梦符/辟邪珠/武帝袍
    static const struct { const char* name; const char* key; } kResistItems[] = {
        { "灵犀角", "抗混乱" }, { "云罗帐", "抗封印" }, { "五溪散", "抗昏睡" },
        { "雪蟾蜍", "抗中毒" }, { "沧海珠", "抗水" },   { "蓝田玉", "抗雷" },
        { "烈焰砂", "抗火" },   { "霄汉鼎", "抗风" },   { "忆梦符", "抗遗忘" },
        { "辟邪珠", "抗鬼火" }, { "武帝袍", "物理吸收" }
    };
    const char* resistKey = nullptr;
    for (const auto& e : kResistItems)
        if (name == e.name) { resistKey = e.key; break; }
    if (resistKey)
    {
        if (!param || param->type != LuaValue::Type::Number)
        {
            out.msg = "#R该物品没有炼妖参数。";
            return out;
        }
        const int limit = 5 + s.reincarn * 3;
        if ((int)s.refine.size() >= limit)
        {
            out.msg = "#Y炼妖次数已满。";
            return out;
        }
        std::map<std::string, double> one;
        one[resistKey] = param->isfloat ? param->fval : (double)param->num;
        s.refine.push_back(one);
        std::string err;
        bool ok = MutateData(roleId, nid, [&](LuaValue& v) {
            v.Set(U("炼妖"), RefineArrayValue(s.refine));
        }, &err);
        if (!ok)
        {
            out.msg = "#R炼妖写入失败：" + StripMarkup(err);
            return out;
        }
        if (!Inventory::Get().TakeAt(bagSlotIndex, 1))
        {
            out.msg = "#R该物品无法使用。";
            return out;
        }
        out.code = 2;
        out.msg = "#Y炼妖成功，" + std::string(resistKey) + " 已增加。";
        out.effect = name + " " + resistKey;
        return out;
    }

    out.msg = "#Y这个物品不能用来炼妖。";
    return out;
}

// ---------------------------------------------------------------------------
// lua 对象\召唤\接口.lua:637 接口:转生处理 —— 灵兽仙 1|我要转生召唤兽
//   潜力 = 转生*30；lua 额外：飞升==3 再 +60、化形 再 +60（接口.lua:661-666）
// ---------------------------------------------------------------------------
ReincarnOutcome Reincarnate(long long roleId, const std::string& nid)
{
    ReincarnOutcome out;
    std::vector<Summon> list;
    if (!LoadAll(roleId, list))
    {
        out.msg = "#R读不到召唤兽存档";
        return out;
    }
    const Summon* hit = nullptr;
    for (const auto& s : list)
        if (s.nid == nid) { hit = &s; break; }
    if (!hit)
    {
        out.msg = "#R找不到该召唤兽";
        return out;
    }
    const Summon& s = *hit;

    if (s.reincarn >= 3)
    {
        out.msg = "#Y目前最高转生3转";
        return out;
    }
    const int kLevel[3] = { 100, 120, 140 };
    if (s.level < kLevel[s.reincarn])
    {
        out.msg = "#Y等级不满足转生条件";
        return out;
    }
    const double kIntimacy[3] = { 100000.0, 200000.0, 300000.0 };
    if (s.intimacy < kIntimacy[s.reincarn])
    {
        out.msg = "#Y亲密不满足转生条件";
        return out;
    }

    Summon after = s;
    after.intimacy -= kIntimacy[s.reincarn];
    after.reincarn += 1;
    after.level = 0;
    after.gugen = after.ling = after.li = after.min = 0;
    after.potential = after.reincarn * 30;
    if (after.feisheng == 3) after.potential += 60;
    if (after.huaxing)       after.potential += 60;
    after.grow += 0.1f;

    Stats st{};
    ComputeStats(after, &st);
    after.maxHp = st.maxHp;
    after.maxMp = st.maxMp;
    after.hp = st.maxHp;
    after.mp = st.maxMp;

    std::string err;
    const bool ok = MutateData(roleId, nid, [&](LuaValue& v) {
        v.Set(U("转生"), LuaValue::Num(after.reincarn));
        v.Set(U("等级"), LuaValue::Num(0));
        v.Set(U("根骨"), LuaValue::Num(0));
        v.Set(U("灵性"), LuaValue::Num(0));
        v.Set(U("力量"), LuaValue::Num(0));
        v.Set(U("敏捷"), LuaValue::Num(0));
        v.Set(U("潜力"), LuaValue::Num(after.potential));
        v.Set(U("亲密"), LuaValue::Float(after.intimacy));
        SetGrow(v, after.grow);
        ApplyStats(v, st);
        v.Set(U("气血"), LuaValue::Num(after.hp));
        v.Set(U("魔法"), LuaValue::Num(after.mp));
    }, &err);
    if (!ok)
    {
        out.msg = "#R转生写入失败：" + StripMarkup(err);
        return out;
    }

    out.code = 1;
    out.msg = "#Y转生成功！";
    out.effect = "转生=" + std::to_string(after.reincarn) +
                 " 成长=" + std::to_string(after.grow) +
                 " 亲密余=" + std::to_string((long long)after.intimacy) +
                 " 潜力=" + std::to_string(after.potential);
    Log("[SUMMON] 转生 rid=%lld nid=%s %s\n", roleId, nid.c_str(), out.effect.c_str());
    return out;
}

bool SetFeishengHuaxing(long long roleId, const std::string& nid,
                        int feisheng, bool huaxing, std::string* err)
{
    if (feisheng < 0) feisheng = 0;
    if (feisheng > 3) feisheng = 3;
    return MutateData(roleId, nid, [&](LuaValue& d) {
        d.Set(U("飞升"), LuaValue::Num(feisheng));
        d.Set(U("化形"), LuaValue::Bool(huaxing));
    }, err);
}

// ---------------------------------------------------------------------------
// lua 对象\召唤\接口.lua:738 接口:飞升处理
// ---------------------------------------------------------------------------
FeishengOutcome Feisheng(long long roleId, const std::string& nid)
{
    FeishengOutcome out;
    std::vector<Summon> list;
    if (!LoadAll(roleId, list)) { out.msg = "#R读不到召唤兽存档"; return out; }
    const Summon* hit = nullptr;
    for (const auto& s : list) if (s.nid == nid) { hit = &s; break; }
    if (!hit) { out.msg = "#R找不到该召唤兽"; return out; }
    const Summon& s = *hit;

    if (s.type < 5)
    {
        out.msg = "#Y只有神兽才可以飞升！";
        return out;
    }
    if (s.feisheng >= 3)
    {
        out.msg = "#Y一只召唤兽最多只能飞升3次";
        return out;
    }

    // _飞升 = { {lv=50,zs=0},{lv=100,zs=0},{lv=100,zs=1} }
    static const struct { int lv, zs; } kGate[3] = { {50, 0}, {100, 0}, {100, 1} };
    const auto& g = kGate[s.feisheng];
    if (s.reincarn < g.zs || s.level < g.lv)
    {
        out.msg = "#Y" + std::to_string(g.zs) + "转" + std::to_string(g.lv) +
                  "级才能飞升" + std::to_string(s.feisheng + 1) + "次";
        return out;
    }

    if (s.feisheng == 2)
    {
        if (NpcCare::SilverOf(roleId) < 5000000)
        {
            out.msg = "你身上的银两不足！";
            return out;
        }
        if (!NpcCare::SpendSilver(roleId, 5000000))
        {
            out.msg = "你身上的银两不足！";
            return out;
        }
    }

    // 外形表 → 进阶表（接口.lua:758-759）
    static const int kOldShape[6] = { 2030, 2031, 2032, 2035, 2036, 2037 };
    static const int kNewShape[6] = { 2011, 2070, 2071, 2065, 2064, 2023 };
    int shape = 0;
    for (int i = 0; i < 6; ++i)
        if (s.shape == kOldShape[i]) { shape = kNewShape[i]; break; }

    Summon after = s;
    after.feisheng += 1;
    int oldShape = 0;
    if (after.feisheng == 1)
    {
        after.grow += 0.1f;
        if (shape)
        {
            oldShape = after.shape;
            after.shape = shape;
            after.originShape = oldShape;
        }
    }
    else if (after.feisheng == 2)
    {
        after.grow += 0.05f;
        if (shape) after.shape = shape;
    }
    // 第3次：只置飞升，成长不变，随后由 NPC 弹「请选择一项你想要提升的初值」

    Stats st{};
    ComputeStats(after, &st);
    after.maxHp = st.maxHp;
    after.maxMp = st.maxMp;
    after.hp = st.maxHp;
    after.mp = st.maxMp;

    std::string err;
    const bool ok = MutateData(roleId, nid, [&](LuaValue& v) {
        v.Set(U("飞升"), LuaValue::Num(after.feisheng));
        v.Set(U("外形"), LuaValue::Num(after.shape));
        v.Set(U("原型"), LuaValue::Num(after.originShape));
        SetGrow(v, after.grow);
        if (after.feisheng != 3)
        {
            ApplyStats(v, st);
            v.Set(U("气血"), LuaValue::Num(after.hp));
            v.Set(U("魔法"), LuaValue::Num(after.mp));
        }
    }, &err);
    if (!ok)
    {
        out.msg = "#R飞升写入失败：" + StripMarkup(err);
        return out;
    }

    out.code = (after.feisheng == 3) ? 2 : 1;
    out.newShape = after.shape;
    out.effect = "飞升=" + std::to_string(after.feisheng) +
                 " 外形=" + std::to_string(after.shape) +
                 " 原形=" + std::to_string(after.originShape) +
                 " 成长=" + std::to_string(after.grow);
    Log("[SUMMON] 飞升 rid=%lld nid=%s %s\n", roleId, nid.c_str(), out.effect.c_str());
    out.msg = "#Y你的召唤兽" + s.name + "已成功飞升！";
    return out;
}

// ---------------------------------------------------------------------------
// lua 对象\召唤\接口.lua:803 接口:飞升3处理
// ---------------------------------------------------------------------------
FeishengOutcome FeishengChoose(long long roleId, const std::string& nid,
                               const std::string& which)
{
    FeishengOutcome out;
    std::vector<Summon> list;
    if (!LoadAll(roleId, list)) { out.msg = "#R读不到召唤兽存档"; return out; }
    const Summon* hit = nullptr;
    for (const auto& s : list) if (s.nid == nid) { hit = &s; break; }
    if (!hit) { out.msg = "#R找不到该召唤兽"; return out; }
    const Summon& s = *hit;

    if (s.type < 5) { out.msg = "#Y只有神兽才可以飞升！"; return out; }
    if (s.feisheng != 3) { out.msg = "#Y你的召唤兽并没有飞升3次！"; return out; }
    if (!s.feishengInit.empty())
    {
        out.msg = "#Y你的召唤兽已经提升过初值！";
        return out;
    }

    Summon after = s;
    // lua self[初值] 是 召唤库 的初始值；本工程只有 hasInitial 时才存了初值，否则取模板
    if (!after.hasInitial)
    {
        const SummonTpl* tpl = SummonByShapeType(after.shape, after.type);
        if (!tpl) tpl = SummonByShape(after.shape);
        if (!tpl) tpl = SummonByName(after.originName.c_str());
        if (!tpl) { out.msg = "#R召唤库找不到该外形"; return out; }
        after.hasInitial = true;
        after.hp0 = tpl->hp0; after.mp0 = tpl->mp0;
        after.atk0 = tpl->atk0; after.spd0 = tpl->spd0;
        if (after.grow <= 0.0f) after.grow = tpl->grow;
    }

    if (which == "初血")      after.hp0 += 60;
    else if (which == "初法") after.mp0 += 60;
    else if (which == "初攻") after.atk0 += 60;
    else if (which == "初敏") after.spd0 += 60;
    else { out.msg = "#R获取选择失败" + which; return out; }

    after.feishengInit = which;
    Stats st{};
    ComputeStats(after, &st);

    std::string err;
    const bool ok = MutateData(roleId, nid, [&](LuaValue& v) {
        v.Set(U("飞升初值"), LuaValue::Str(which));
        v.Set(U(which.c_str()), LuaValue::Num(which == "初血" ? after.hp0
                                        : which == "初法" ? after.mp0
                                        : which == "初攻" ? after.atk0 : after.spd0));
        v.Set(U("初血"), LuaValue::Num(after.hp0));
        v.Set(U("初法"), LuaValue::Num(after.mp0));
        v.Set(U("初攻"), LuaValue::Num(after.atk0));
        v.Set(U("初敏"), LuaValue::Num(after.spd0));
        SetGrow(v, after.grow);
        ApplyStats(v, st);
        if (after.hp >= 0) v.Set(U("气血"), LuaValue::Num(after.hp));
        if (after.mp >= 0) v.Set(U("魔法"), LuaValue::Num(after.mp));
    }, &err);
    if (!ok)
    {
        out.msg = "#R飞升初值写入失败：" + StripMarkup(err);
        return out;
    }

    out.code = 1;
    out.msg = "#Y你的召唤兽" + which + "提高了60点！";
    out.effect = "飞升初值=" + which + " 血/法/攻/敏=" + std::to_string(after.hp0) + "/" +
                 std::to_string(after.mp0) + "/" + std::to_string(after.atk0) + "/" +
                 std::to_string(after.spd0);
    Log("[SUMMON] 飞升初值 rid=%lld nid=%s %s\n", roleId, nid.c_str(), out.effect.c_str());
    return out;
}

// ---------------------------------------------------------------------------
// lua 对象\召唤\接口.lua:675 接口:神兽更换造型
// ---------------------------------------------------------------------------
FeishengOutcome ChangeShape(long long roleId, const std::string& nid,
                            const std::string& variant)
{
    FeishengOutcome out;
    std::vector<Summon> list;
    if (!LoadAll(roleId, list)) { out.msg = "#R读不到召唤兽存档"; return out; }
    const Summon* hit = nullptr;
    for (const auto& s : list) if (s.nid == nid) { hit = &s; break; }
    if (!hit) { out.msg = "#R找不到该召唤兽"; return out; }
    const Summon& s = *hit;

    if (s.type < 5)
    {
        out.msg = "#Y只有旧版神兽才可以更换造型！";
        return out;
    }

    int seq = 1;
    if (variant == "一飞外观") seq = 2;
    else if (variant == "二飞外观") seq = 3;
    else if (variant != "原始外观") { out.msg = "#R获取选择失败" + variant; return out; }

    static const int kShapes[6][3] = {
        {2030, 2011, 2109}, {2031, 2070, 2107}, {2032, 2071, 2107},
        {2035, 2065, 2106}, {2036, 2064, 2108}, {2037, 2023, 2110}
    };
    const int* row = nullptr;
    for (int i = 0; i < 6; ++i)
        if (s.originShape == kShapes[i][0]) { row = kShapes[i]; break; }

    if (s.feisheng + 1 < seq)
    {
        out.msg = "#Y你的神兽还没有解锁这个造型！";
        return out;
    }
    if (!row)
    {
        out.msg = "#Y只有旧版神兽才可以更换造型！";
        return out;
    }
    if (NpcCare::SilverOf(roleId) < 1000000)
    {
        out.msg = "#Y你身上的银两不足1000000";
        return out;
    }
    if (!NpcCare::SpendSilver(roleId, 1000000))
    {
        out.msg = "#Y你身上的银两不足1000000";
        return out;
    }

    const int newShape = row[seq - 1];
    std::string err;
    const bool ok = MutateData(roleId, nid, [&](LuaValue& v) {
        v.Set(U("外形"), LuaValue::Num(newShape));
    }, &err);
    if (!ok)
    {
        out.msg = "#R写外形失败：" + StripMarkup(err);
        return out;
    }

    out.code = 1;
    out.newShape = newShape;
    out.msg = "#Y你的召唤兽已更换造型";
    out.effect = "换造型=" + variant + " 外形=" + std::to_string(newShape);
    Log("[SUMMON] 更换造型 rid=%lld nid=%s %s\n", roleId, nid.c_str(), out.effect.c_str());
    return out;
}

bool GmDivineBeastReady(long long roleId, std::string* outNid, std::string* outName,
                        std::string* err)
{
    std::vector<Summon> list;
    if (!LoadAll(roleId, list)) { if (err) *err = "读不到召唤兽存档"; return false; }

    std::string nid;
    std::string name;
    for (const auto& s : list)
        if (s.type >= 5) { nid = s.nid; name = s.name; break; }

    if (nid.empty())
    {
        Capture c;
        c.name = "超级蝙蝠";
        c.shape = 2030;
        c.type = 5;
        c.level = 100;
        c.grow = 1.3f;
        c.hp0 = 70; c.mp0 = 0; c.atk0 = 160; c.spd0 = 70;
        Summon added;
        if (AddCaptured(roleId, c, err, &added) <= 0) return false;
        nid = added.nid;
        name = added.name;
    }

    const int lv = 100;
    std::string e;
    if (!MutateData(roleId, nid, [&](LuaValue& v) {
        v.Set(U("等级"), LuaValue::Num(lv));
        v.Set(U("经验"), LuaValue::Num(0));
        v.Set(U("最大经验"), LuaValue::Num(ExpNeed(lv + 1)));
        v.Set(U("转生"), LuaValue::Num(0));
        v.Set(U("飞升"), LuaValue::Num(0));
        v.Set(U("飞升初值"), LuaValue::Num(0));
        v.Set(U("根骨"), LuaValue::Num(lv));
        v.Set(U("灵性"), LuaValue::Num(lv));
        v.Set(U("力量"), LuaValue::Num(lv));
        v.Set(U("敏捷"), LuaValue::Num(lv));
        v.Set(U("潜力"), LuaValue::Num(lv * 4));
        v.Set(U("亲密"), LuaValue::Num(100000));
        v.Set(U("忠诚"), LuaValue::Num(100));
    }, &e))
    {
        if (err) *err = e;
        return false;
    }

    SetActive(roleId, nid, true, nullptr);
    std::vector<Summon> reload;
    LoadAll(roleId, reload);
    Summon* hit = nullptr;
    for (auto& s : reload) if (s.nid == nid) { hit = &s; break; }
    if (hit)
    {
        Stats st{};
        ComputeStats(*hit, &st);
        SaveBattleState(roleId, nid, st.maxHp, st.maxHp, st.maxMp, st.maxMp, 100);
    }

    if (outNid) *outNid = nid;
    if (outName) *outName = name;
    Log("[SUMMON] GM 神兽就绪 rid=%lld nid=%s 名称=%s 等级=%d\n",
        roleId, nid.c_str(), name.c_str(), lv);
    return true;
}

bool SetReincarnLevel(long long roleId, const std::string& nid, int reincarn, int level,
                      std::string* err)
{
    if (reincarn < 0) reincarn = 0;
    if (reincarn > 3) reincarn = 3;
    if (level < 0) level = 0;
    std::string e;
    if (!MutateData(roleId, nid, [&](LuaValue& v) {
        v.Set(U("转生"), LuaValue::Num(reincarn));
        v.Set(U("等级"), LuaValue::Num(level));
        v.Set(U("经验"), LuaValue::Num(0));
        v.Set(U("最大经验"), LuaValue::Num(ExpNeed(level + 1)));
        v.Set(U("根骨"), LuaValue::Num(level));
        v.Set(U("灵性"), LuaValue::Num(level));
        v.Set(U("力量"), LuaValue::Num(level));
        v.Set(U("敏捷"), LuaValue::Num(level));
    }, &e))
    {
        if (err) *err = e;
        return false;
    }
    Log("[SUMMON] GM 设置 转生=%d 等级=%d rid=%lld nid=%s\n",
        reincarn, level, roleId, nid.c_str());
    return true;
}

// 接口.lua:1419 玩家:兑换神兽
//   顺序 1:1 —— 先查召唤兽携带上限（满了 return 字符串），再查「神兽碎片」数量
//   （没有 → 你没有神兽碎片；<90 → 你拥有的神兽碎片似乎不够），
//   然后 random(#列表) 抽一只、扣 90 个、召唤_添加，提示「你获得了神兽」。
int ExchangeDivineBeast(long long roleId,
                        std::string* outBeast, std::string* outMsg)
{
    if (Count(roleId) >= CarryLimitOf(roleId))
    {
        if (outMsg) *outMsg = "你可携带的召唤兽数量已满";
        return 2;
    }
    const int have = Inventory::Get().CountNamed("神兽碎片");
    if (have <= 0)
    {
        if (outMsg) *outMsg = "#Y你没有神兽碎片";
        return 3;
    }
    if (have < 90)
    {
        if (outMsg) *outMsg = "#Y你拥有的神兽碎片似乎不够";
        return 3;
    }

    // lua 列表原样：18 项，含重复（超级飞鱼/超级毒蛇/超级蜘蛛/垂云叟/浪淘沙 各 2~3 次）
    static const char* kBeasts[] = {
        "超级飞鱼", "超级蜘蛛", "超级海龟", "超级蝙蝠", "超级蟾蜍", "超级毒蛇",
        "超级飞鱼", "超级毒蛇", "超级蜘蛛", "范式之魂", "垂云叟",  "浪淘沙",
        "垂云叟",   "超级蟾蜍", "五叶",     "颜如玉",   "浪淘沙",  "垂云叟",
    };
    const int n = (int)(sizeof(kBeasts) / sizeof(kBeasts[0]));
    const std::string beast = kBeasts[std::rand() % n];

    if (!Inventory::Get().TakeNamed("神兽碎片", 90))
    {
        if (outMsg) *outMsg = "#Y你拥有的神兽碎片似乎不够";
        return 4;
    }

    Summon added;
    std::string e;
    if (AddNamed(roleId, beast, 0, &e, &added) <= 0)
    {
        // 落库失败：把碎片退回去，避免白扣
        Inventory::Get().AddNamed("神兽碎片", 90);
        if (outMsg) *outMsg = e.empty() ? "兑换失败" : e;
        return 4;
    }

    if (outBeast) *outBeast = beast;
    if (outMsg) *outMsg = "#Y你获得了神兽#G" + beast;
    Log("[SUMMON] 兑换神兽 rid=%lld 名称=%s nid=%s 碎片余=%d\n",
        roleId, beast.c_str(), added.nid.c_str(),
        Inventory::Get().CountNamed("神兽碎片"));
    return 1;
}

} // namespace SummonStore
