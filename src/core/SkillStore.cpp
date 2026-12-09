// SkillStore.cpp
//  对齐 lua：对象\角色\技能.lua 的 角色:添加技能 / 技能_初始化，以及 数据库\存档.lua 的「技能」表。
#include "core/SkillStore.hpp"

#include "DatabaseInit.hpp"
#include "LuaValue.hpp"
#include "SQLiteDB.h"
#include "core/ItemStore.hpp"
#include "utils.hpp"
#include "war/SkillData.h"

#include <string>

namespace {

const char* kSkillCols = "nid, rid, 名称, 熟练度, 数据";

} // namespace

bool SkillStore::Add(long long roleId, const std::string& name, long long prof,
                     std::string* err, bool* added)
{
    if (added) *added = false;
    if (roleId <= 0)
    {
        if (err) *err = "角色未就绪";
        return false;
    }
    if (name.empty())
    {
        if (err) *err = "技能名不合法";
        return false;
    }
    if (prof < 1) prof = 1;

    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        if (err) *err = "数据库打不开: " + db.LastError();
        return false;
    }

    // lua 角色:添加技能：遍历技能，名称相同直接 return false
    SQLiteDB::Params q;
    q.push_back((int64_t)roleId);
    q.push_back(name);
    SQLiteDB::Rows rows;
    if (!db.Query("SELECT nid FROM \"技能\" WHERE rid = ? AND 名称 = ?", q, rows))
    {
        if (err) *err = "读技能表失败: " + db.LastError();
        db.Close();
        return false;
    }
    if (!rows.empty())
    {
        db.Close();
        return false;      // 已学会，调用方按 lua 的 false 处理
    }

    // 数据 blob：lua 技能:取存档数据 写 self.数据；新技能没有额外字段 → 空表
    LuaValue data = LuaValue::Tab();
    mp::Packer packer;
    data.PackTo(packer);

    const std::string nid = ItemStore::NewNid();
    SQLiteDB::Params ins;
    ins.push_back(nid);
    ins.push_back((int64_t)roleId);
    ins.push_back(name);
    ins.push_back(prof);
    ins.push_back(SQLiteDB::Blob(packer.buf.begin(), packer.buf.end()));

    if (!db.Execute("INSERT INTO \"技能\"(nid, rid, 名称, 熟练度, 数据) VALUES(?,?,?,?,?)", ins))
    {
        if (err) *err = "写技能表失败: " + db.LastError();
        db.Close();
        return false;
    }

    if (added) *added = true;
    Log("[SKILL] 添加技能 rid=%lld nid=%s 名称=%s 熟练度=%lld\n",
        roleId, nid.c_str(), name.c_str(), prof);
    db.Close();
    return true;
}

bool SkillStore::Has(long long roleId, const std::string& name)
{
    if (roleId <= 0) return false;

    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str(), true)) return false;

    SQLiteDB::Params q;
    q.push_back((int64_t)roleId);
    q.push_back(name);
    SQLiteDB::Rows rows;
    const bool ok = db.Query("SELECT nid FROM \"技能\" WHERE rid = ? AND 名称 = ?", q, rows);
    db.Close();
    return ok && !rows.empty();
}

bool SkillStore::LoadAll(long long roleId, std::vector<Skill>& out)
{
    out.clear();
    if (roleId <= 0) return false;

    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str(), true)) return false;

    SQLiteDB::Params q;
    q.push_back((int64_t)roleId);
    SQLiteDB::Rows rows;
    if (!db.Query(std::string("SELECT ") + kSkillCols + " FROM \"技能\" WHERE rid = ? ORDER BY rowid", q, rows))
    {
        db.Close();
        return false;
    }
    out.reserve(rows.size());
    for (const auto& r : rows)
    {
        Skill s;
        auto it = r.find(U("nid"));
        if (it != r.end()) s.nid = SQLiteDB::ToString(it->second);
        it = r.find(U("rid"));
        if (it != r.end()) s.rid = SQLiteDB::ToInt64(it->second);
        it = r.find(U("名称"));
        if (it != r.end()) s.name = SQLiteDB::ToString(it->second);
        it = r.find(U("熟练度"));
        if (it != r.end()) s.prof = SQLiteDB::ToInt64(it->second);
        if (s.prof < 1) s.prof = 1;
        out.push_back(s);
    }
    db.Close();
    return true;
}

int SkillStore::Count(long long roleId)
{
    if (roleId <= 0) return 0;

    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str(), true)) return 0;

    SQLiteDB::Params q;
    q.push_back((int64_t)roleId);
    SQLiteDB::Rows rows;
    if (!db.Query("SELECT COUNT(*) AS n FROM \"技能\" WHERE rid = ?", q, rows) || rows.empty())
    {
        db.Close();
        return 0;
    }
    auto it = rows[0].find(U("n"));
    const int n = (it == rows[0].end()) ? 0 : (int)SQLiteDB::ToInt64(it->second);
    db.Close();
    return n;
}

int SkillStore::LoadBattle(long long roleId, std::vector<int>& ids, double* prof,
                           std::vector<double>* profs)
{
    ids.clear();
    if (profs) profs->clear();
    if (prof) *prof = 1.0;

    std::vector<Skill> list;
    if (!LoadAll(roleId, list)) return 0;

    double sum = 0.0;
    int used = 0;
    for (const auto& s : list)
    {
        // lua 技能脚本按名称加载；C++ 侧对应 SkillData 的 143 个技能表
        const SkillDef* sd = FindSkillByName(s.name.c_str());
        if (!sd)
        {
            Log("[SKILL] 技能 %s 没有对应 C++ 技能定义（未移植），不参与战斗\n", s.name.c_str());
            continue;
        }
        if (sd->kind != SKK_DMG && sd->kind != SKK_STATE)
        {
            Log("[SKILL] 技能 %s kind=%d（未移植战斗效果），不参与战斗\n", s.name.c_str(), sd->kind);
            continue;
        }
        ids.push_back(sd->id);
        if (profs) profs->push_back((double)s.prof);
        sum += (double)s.prof;
        ++used;
    }

    if (prof && used > 0) *prof = sum / (double)used;
    Log("[SKILL] 英雄已学技能 %d 个，可进战斗 %d 个，平均熟练度 %.0f\n",
        (int)list.size(), used, prof ? *prof : 0.0);
    return used;
}

long long SkillStore::ProfCap(int turn)
{
    // lua 对象\法术\技能.lua:73
    static const long long kCap[] = { 10000, 15000, 20000, 25000 };
    if (turn < 0) turn = 0;
    if (turn > 3) turn = 3;
    return kCap[turn];
}

long long SkillStore::AddProficiency(long long roleId, const std::string& name,
                                     long long delta, long long cap)
{
    if (roleId <= 0 || name.empty()) return -1;

    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        Log("[SKILL] 加熟练度失败：数据库打不开：%s\n", db.LastError().c_str());
        return -1;
    }

    SQLiteDB::Params q;
    q.push_back((int64_t)roleId);
    q.push_back(name);
    SQLiteDB::Rows rows;
    if (!db.Query("SELECT nid, 熟练度 FROM \"技能\" WHERE rid = ? AND 名称 = ? LIMIT 1", q, rows)
        || rows.empty())
    {
        db.Close();
        return -1;
    }

    std::string nid;
    long long prof = 0;
    auto it = rows[0].find(U("nid"));
    if (it != rows[0].end()) nid = SQLiteDB::ToString(it->second);
    it = rows[0].find(U("熟练度"));
    if (it != rows[0].end()) prof = SQLiteDB::ToInt64(it->second);
    if (prof < 1) prof = 1;

    long long next = prof + delta;
    if (next < 1) next = 1;
    if (cap > 0 && next > cap) next = cap;

    SQLiteDB::Params u;
    u.push_back(next);
    u.push_back(nid);
    if (!db.Execute("UPDATE \"技能\" SET 熟练度 = ? WHERE nid = ?", u))
    {
        Log("[SKILL] 加熟练度失败：%s 熟练度 %lld→%lld：%s\n",
            name.c_str(), prof, next, db.LastError().c_str());
        db.Close();
        return -1;
    }

    db.Close();
    Log("[SKILL] 加熟练度 %s %lld→%lld（上限 %lld）\n", name.c_str(), prof, next, cap);
    return next;
}

// lua 对象\法术\技能.lua:59 技能:转换(name) —— 转生换门派时改技能名
bool SkillStore::Rename(long long roleId, const std::string& oldName, const std::string& newName,
                        std::string* err)
{
    if (roleId <= 0 || oldName.empty() || newName.empty()) return false;
    if (oldName == newName) return true;

    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        if (err) *err = "数据库打不开: " + db.LastError();
        return false;
    }
    SQLiteDB::Params u;
    u.push_back(newName);
    u.push_back((int64_t)roleId);
    u.push_back(oldName);
    if (!db.Execute("UPDATE \"技能\" SET 名称 = ? WHERE rid = ? AND 名称 = ?", u))
    {
        if (err) *err = db.LastError();
        db.Close();
        return false;
    }
    db.Close();
    Log("[SKILL] 转换 %s → %s（rid=%lld）\n", oldName.c_str(), newName.c_str(), roleId);
    return true;
}

