#include "core/GangStore.hpp"

#include "core/DatabaseInit.hpp"
#include "core/ItemStore.hpp"
#include "core/LuaValue.hpp"
#include "core/SQLiteDB.h"
#include "utils.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <set>

namespace
{

using GangStore::Member;
using GangStore::Application;

// ============================================================================
//  LuaValue 小工具（不要用 operator[]，查不到的字段会往 stdout 打日志）
// ============================================================================
const LuaValue* Find(const LuaValue& d, const char* key)
{
    if (!d.tab) return nullptr;
    auto it = d.tab->find(U(key));
    return it == d.tab->end() ? nullptr : &it->second;
}

long long DNum(const LuaValue& d, const char* key, long long def = 0)
{
    const LuaValue* v = Find(d, key);
    if (!v) return def;
    if (v->type == LuaValue::Type::Number) return v->num;
    if (v->type == LuaValue::Type::String) return std::atoll(v->str.c_str());
    if (v->type == LuaValue::Type::Bool) return v->b ? 1 : 0;
    return def;
}

std::string DStr(const LuaValue& d, const char* key, const std::string& def = {})
{
    const LuaValue* v = Find(d, key);
    if (!v) return def;
    if (v->type == LuaValue::Type::String) return v->str;
    if (v->type == LuaValue::Type::Number) return std::to_string(v->num);
    return def;
}

void SetNum(LuaValue& d, const char* key, long long v)
{
    if (!d.tab) d = LuaValue::Tab();
    (*d.tab)[U(key)] = LuaValue::Num(v);
}

void SetStr(LuaValue& d, const char* key, const std::string& v)
{
    if (!d.tab) d = LuaValue::Tab();
    (*d.tab)[U(key)] = LuaValue::Str(v);
}

LuaValue& TableField(LuaValue& d, const char* key)
{
    if (!d.tab) d = LuaValue::Tab();
    auto& out = (*d.tab)[U(key)];
    if (out.type != LuaValue::Type::Table)
        out = LuaValue::Tab();
    return out;
}

LuaValue& ArrayField(LuaValue& d, const char* key)
{
    if (!d.tab) d = LuaValue::Tab();
    auto& out = (*d.tab)[U(key)];
    if (out.type != LuaValue::Type::Array)
        out = LuaValue::Arr();
    return out;
}

void SetArrayEmpty(LuaValue& d, const char* key)
{
    if (!d.tab) d = LuaValue::Tab();
    (*d.tab)[U(key)] = LuaValue::Arr();
}

std::vector<unsigned char> UnpackBlob(const SQLiteDB::Row& row, const char* key)
{
    auto it = row.find(U(key));
    if (it == row.end()) return {};
    return SQLiteDB::ToBlob(it->second);
}

std::string RowStr(const SQLiteDB::Row& row, const char* key)
{
    auto it = row.find(U(key));
    return it == row.end() ? std::string() : SQLiteDB::ToString(it->second);
}

long long RowNum(const SQLiteDB::Row& row, const char* key)
{
    auto it = row.find(U(key));
    return it == row.end() ? 0 : SQLiteDB::ToInt64(it->second);
}

LuaValue UnpackOf(const SQLiteDB::Row& row, const char* key)
{
    const auto blob = UnpackBlob(row, key);
    if (blob.empty()) return LuaValue::Tab();
    LuaValue v = LuaValue::Unpack(blob);
    if (v.type != LuaValue::Type::Table) v = LuaValue::Tab();
    return v;
}

// ============================================================================
//  角色字段
// ============================================================================
std::string RoleNid(const RoleInfo& role)
{
    std::string nid = role.DBStr("nid");
    if (nid.empty()) nid = std::to_string(role.DBNum("id"));
    return nid;
}

std::string RoleName(const RoleInfo& role)
{
    std::string name = DStr(role.data, "名称");
    if (name.empty()) name = role.DBStr("名称");
    return name;
}

long long RoleId(const RoleInfo& role)
{
    return role.DBNum("id");
}

long long RoleLevel(const RoleInfo& role)
{
    long long v = DNum(role.data, "等级");
    return v > 0 ? v : role.DBNum("等级");
}

long long RoleRebirth(const RoleInfo& role)
{
    return DNum(role.data, "转生", role.DBNum("转生"));
}

long long RoleRace(const RoleInfo& role)
{
    long long v = DNum(role.data, "种族");
    return v > 0 ? v : role.DBNum("种族");
}

long long RoleSex(const RoleInfo& role)
{
    return DNum(role.data, "性别", role.DBNum("性别"));
}

long long RoleModel(const RoleInfo& role)
{
    long long v = DNum(role.data, "原形");
    if (v <= 0) v = role.DBNum("原形");
    if (v <= 0) v = DNum(role.data, "外形", role.DBNum("外形"));
    return v;
}

std::string RoleGang(const RoleInfo& role)
{
    return DStr(role.data, "帮派");
}

void SetRoleGang(RoleInfo& role, const std::string& gang)
{
    if (!role.data.tab) role.data = LuaValue::Tab();
    (*role.data.tab)[U("帮派")] = LuaValue::Str(gang);
}

void EnsureRoleTable(RoleInfo& role)
{
    if (!role.data.tab) role.data = LuaValue::Tab();
}

void InitRoleGangData(RoleInfo& role)
{
    EnsureRoleTable(role);
    LuaValue& gd = TableField(role.data, "帮派数据");
    if (!Find(gd, "帮派成就")) SetNum(gd, "帮派成就", 0);
    if (!Find(gd, "帮派贡献")) SetNum(gd, "帮派贡献", 0);
    LuaValue& guard = TableField(gd, "守护神");
    if (!Find(guard, "主守护")) SetStr(guard, "主守护", "");
    if (!Find(guard, "副守护")) SetStr(guard, "副守护", "");
}

void ResetRoleGuard(RoleInfo& role)
{
    InitRoleGangData(role);
    LuaValue& gd = TableField(role.data, "帮派数据");
    LuaValue& guard = TableField(gd, "守护神");
    SetStr(guard, "主守护", "");
    SetStr(guard, "副守护", "");
}

long long RoleContribution(const RoleInfo& role)
{
    const LuaValue* gd = Find(role.data, "帮派数据");
    return gd ? DNum(*gd, "帮派贡献") : 0;
}

long long RoleAchievement(const RoleInfo& role)
{
    const LuaValue* gd = Find(role.data, "帮派数据");
    return gd ? DNum(*gd, "帮派成就") : 0;
}

// 帮派称谓 = 帮派名 + 职务；清除全部帮派称谓
void RemoveGangTitles(RoleInfo& role, const std::string& gang)
{
    LuaValue* titles = nullptr;
    if (role.data.tab)
    {
        auto it = role.data.tab->find(U("称谓列表"));
        if (it != role.data.tab->end() && it->second.type == LuaValue::Type::Array && it->second.arr)
            titles = &it->second;
    }
    const char* kTitles[] = { "帮主", "副帮主", "左护法", "右护法", "长老", "堂主", "香主", "精英", "帮众" };
    if (titles)
    {
        auto& a = *titles->arr;
        a.erase(std::remove_if(a.begin(), a.end(), [&](const LuaValue& v) {
            if (v.type != LuaValue::Type::String) return false;
            for (const char* t : kTitles)
            {
                if (v.str == gang + t) return true;
            }
            return false;
        }), a.end());
    }
    const LuaValue* cur = Find(role.data, "称谓");
    if (cur && cur->type == LuaValue::Type::String)
    {
        for (const char* t : kTitles)
        {
            if (cur->str == gang + t)
            {
                SetStr(role.data, "称谓", "");
                break;
            }
        }
    }
}

void AddGangTitle(RoleInfo& role, const std::string& title)
{
    EnsureRoleTable(role);
    LuaValue& titles = ArrayField(role.data, "称谓列表");
    bool exists = false;
    for (const auto& v : *titles.arr)
    {
        if (v.type == LuaValue::Type::String && v.str == title)
        {
            exists = true;
            break;
        }
    }
    if (!exists) titles.arr->push_back(LuaValue::Str(title));
    SetStr(role.data, "称谓", title);
}

// ============================================================================
//  帮派表
// ============================================================================
struct Gang
{
    std::string nid;
    std::string name;
    std::string leader;
    int         level = 1;
    LuaValue    data;
    std::string err;
};

void FillDefaultGangData(Gang& g, const std::string& founder, const std::string& purpose,
                         long long createTime)
{
    LuaValue d = LuaValue::Tab();
    SetStr(d, "编号", g.nid);
    SetStr(d, "名称", g.name);
    SetStr(d, "创始人", founder);
    SetStr(d, "帮主", g.leader);
    SetNum(d, "等级", g.level);
    SetNum(d, "帮派资金", 0);
    SetNum(d, "成员数量", 0);
    SetNum(d, "战绩值", 0);
    SetNum(d, "建设度", 0);
    SetNum(d, "名望值", 0);
    SetNum(d, "威望值", 0);
    SetNum(d, "帮战次数", 0);
    SetNum(d, "帮战胜利", 0);
    SetNum(d, "帮战失败", 0);
    SetStr(d, "帮战等级", "辛级");

    LuaValue& hire = TableField(d, "雇佣信息");
    LuaValue& hirePet = TableField(hire, "召唤兽");
    SetNum(hirePet, "雇佣", 0);
    SetNum(hirePet, "期限", 0);
    LuaValue& hireMount = TableField(hire, "坐骑");
    SetNum(hireMount, "雇佣", 0);
    SetNum(hireMount, "期限", 0);

    TableField(d, "成员列表");
    SetNum(d, "最大成员数量", 150);
    SetArrayEmpty(d, "核心成员");
    TableField(d, "战队");
    SetArrayEmpty(d, "响应列表");
    TableField(d, "帮派仓库");
    SetArrayEmpty(d, "申请列表");
    SetStr(d, "宗旨", purpose.empty() ? "帮主很懒，什么也没写" : purpose);
    SetNum(d, "创建时间", createTime);
    SetNum(d, "贸易金库", 0);
    SetNum(d, "响应", 1);
    SetArrayEmpty(d, "守护");

    g.data = std::move(d);
}

bool LoadGangByName(const std::string& name, Gang& out, std::string* err = nullptr)
{
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str(), true))
    {
        if (err) *err = "打开数据库失败";
        return false;
    }
    SQLiteDB::Row row;
    bool found = false;
    if (!db.QueryOne("SELECT nid,名称,帮主,等级,数据 FROM \"帮派\" WHERE 名称=?", { name }, row, found))
    {
        if (err) *err = "查询帮派失败: " + db.LastError();
        return false;
    }
    if (!found)
    {
        if (err) *err = "帮派不存在";
        return false;
    }
    out.nid = RowStr(row, "nid");
    out.name = RowStr(row, "名称");
    out.leader = RowStr(row, "帮主");
    out.level = (int)RowNum(row, "等级");
    out.data = UnpackOf(row, "数据");
    if (out.level <= 0) out.level = (int)DNum(out.data, "等级", 1);
    if (out.name.empty()) out.name = name;
    if (out.leader.empty()) out.leader = DStr(out.data, "帮主");
    return true;
}

bool SaveGang(Gang& g, std::string* err = nullptr)
{
    g.level = (int)DNum(g.data, "等级", g.level);
    g.name = DStr(g.data, "名称", g.name);
    g.leader = DStr(g.data, "帮主", g.leader);
    SetStr(g.data, "编号", g.nid);
    SetStr(g.data, "名称", g.name);
    SetStr(g.data, "帮主", g.leader);
    SetNum(g.data, "等级", g.level);

    mp::Packer packer;
    g.data.PackTo(packer);

    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        if (err) *err = "打开数据库失败";
        return false;
    }
    SQLiteDB::Params p;
    p.push_back(SQLiteDB::Blob(packer.buf.begin(), packer.buf.end()));
    p.push_back(g.name);
    p.push_back(g.leader);
    p.push_back((int64_t)g.level);
    p.push_back(g.nid);
    if (!db.Execute("UPDATE \"帮派\" SET 数据=?, 名称=?, 帮主=?, 等级=? WHERE nid=?", p))
    {
        if (err) *err = "写帮派表失败: " + db.LastError();
        return false;
    }
    return true;
}

bool InsertGang(Gang& g, std::string* err = nullptr)
{
    g.nid = ItemStore::NewNid();
    g.level = (int)DNum(g.data, "等级", g.level);
    SetStr(g.data, "编号", g.nid);
    SetStr(g.data, "名称", g.name);
    SetStr(g.data, "帮主", g.leader);
    SetNum(g.data, "等级", g.level);

    mp::Packer packer;
    g.data.PackTo(packer);

    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        if (err) *err = "打开数据库失败";
        return false;
    }
    SQLiteDB::Params p;
    p.push_back(g.nid);
    p.push_back(g.name);
    p.push_back(g.leader);
    p.push_back((int64_t)g.level);
    p.push_back(SQLiteDB::Blob(packer.buf.begin(), packer.buf.end()));
    if (!db.Execute("INSERT INTO \"帮派\"(nid,名称,帮主,等级,数据) VALUES(?,?,?,?,?)", p))
    {
        if (err) *err = "写帮派表失败: " + db.LastError();
        return false;
    }
    return true;
}

int MemberCount(const LuaValue& data)
{
    const LuaValue* list = Find(data, "成员列表");
    if (!list || list->type != LuaValue::Type::Table || !list->tab) return 0;
    return (int)list->tab->size();
}

LuaValue& MembersTable(Gang& g)
{
    return TableField(g.data, "成员列表");
}

Member ReadMember(const std::string& nid, const LuaValue& v)
{
    Member m;
    m.nid = nid;
    if (v.type == LuaValue::Type::Table)
    {
        m.id = DNum(v, "ID");
        m.name = DStr(v, "名字");
        m.title = DStr(v, "职务", "帮众");
        m.adminLevel = (int)DNum(v, "管理级别", GangStore::AdminLevelOfTitle(m.title));
        m.level = (int)DNum(v, "等级");
        m.rebirth = (int)DNum(v, "转生");
        m.race = (int)DNum(v, "种族");
        m.sex = (int)DNum(v, "性别");
        m.model = (int)DNum(v, "模型");
        m.achievement = DNum(v, "成就");
        m.contribution = DNum(v, "贡献");
        m.status = DStr(v, "状态", "离线");
        m.online = (m.status == "在线");
    }
    return m;
}

LuaValue BuildMember(const RoleInfo& role, const std::string& title)
{
    LuaValue v = LuaValue::Tab();
    SetStr(v, "名字", RoleName(role));
    SetNum(v, "ID", RoleId(role));
    SetStr(v, "NID", RoleNid(role));
    SetNum(v, "等级", RoleLevel(role));
    SetNum(v, "转生", RoleRebirth(role));
    SetNum(v, "种族", RoleRace(role));
    SetNum(v, "性别", RoleSex(role));
    SetNum(v, "模型", RoleModel(role));
    SetNum(v, "成就", RoleAchievement(role));
    SetNum(v, "贡献", RoleContribution(role));
    SetStr(v, "职务", title);
    SetNum(v, "管理级别", GangStore::AdminLevelOfTitle(title));
    SetStr(v, "状态", "在线");
    return v;
}

void RefreshMemberFromRole(LuaValue& v, const RoleInfo& role, bool online)
{
    SetStr(v, "名字", RoleName(role));
    SetNum(v, "ID", RoleId(role));
    SetStr(v, "NID", RoleNid(role));
    SetNum(v, "等级", RoleLevel(role));
    SetNum(v, "转生", RoleRebirth(role));
    SetNum(v, "种族", RoleRace(role));
    SetNum(v, "性别", RoleSex(role));
    SetNum(v, "模型", RoleModel(role));
    SetNum(v, "成就", RoleAchievement(role));
    SetNum(v, "贡献", RoleContribution(role));
    SetStr(v, "状态", online ? "在线" : "离线");
}

void AddMember(Gang& g, const RoleInfo& role, const std::string& title)
{
    LuaValue& members = MembersTable(g);
    const std::string nid = RoleNid(role);
    (*members.tab)[nid] = BuildMember(role, title);
    SetNum(g.data, "成员数量", MemberCount(g.data));
}

bool FindMember(Gang& g, const std::string& nid, Member* out = nullptr)
{
    LuaValue& members = MembersTable(g);
    auto it = members.tab->find(nid);
    if (it == members.tab->end()) return false;
    if (out) *out = ReadMember(it->first, it->second);
    return true;
}

void RemoveMember(Gang& g, const std::string& nid)
{
    LuaValue& members = MembersTable(g);
    members.tab->erase(nid);
    SetNum(g.data, "成员数量", MemberCount(g.data));
}

void SetMemberTitle(Gang& g, const std::string& nid, const std::string& title)
{
    LuaValue& members = MembersTable(g);
    auto it = members.tab->find(nid);
    if (it == members.tab->end() || it->second.type != LuaValue::Type::Table) return;
    SetStr(it->second, "职务", title);
    SetNum(it->second, "管理级别", GangStore::AdminLevelOfTitle(title));
}

int CountTitle(Gang& g, const std::string& title)
{
    int n = 0;
    LuaValue& members = MembersTable(g);
    for (const auto& kv : *members.tab)
    {
        if (kv.second.type != LuaValue::Type::Table) continue;
        if (DStr(kv.second, "职务") == title) ++n;
    }
    return n;
}

std::vector<GangStore::Application> ReadApplications(const LuaValue& data)
{
    std::vector<GangStore::Application> out;
    const LuaValue* arr = Find(data, "申请列表");
    if (!arr || arr->type != LuaValue::Type::Array || !arr->arr) return out;
    for (const auto& v : *arr->arr)
    {
        if (v.type != LuaValue::Type::Table) continue;
        GangStore::Application a;
        a.nid = DStr(v, "nid");
        a.name = DStr(v, "名字");
        a.level = (int)DNum(v, "等级");
        a.rebirth = (int)DNum(v, "转生");
        a.race = (int)DNum(v, "种族");
        a.sex = (int)DNum(v, "性别");
        out.push_back(std::move(a));
    }
    return out;
}

int FindApplication(const LuaValue& data, const std::string& nid)
{
    const LuaValue* arr = Find(data, "申请列表");
    if (!arr || arr->type != LuaValue::Type::Array || !arr->arr) return -1;
    for (size_t i = 0; i < arr->arr->size(); ++i)
    {
        const LuaValue& v = (*arr->arr)[i];
        if (v.type == LuaValue::Type::Table && DStr(v, "nid") == nid) return (int)i;
    }
    return -1;
}

void RemoveApplication(Gang& g, int index)
{
    LuaValue& arr = ArrayField(g.data, "申请列表");
    if (index < 0 || index >= (int)arr.arr->size()) return;
    arr.arr->erase(arr.arr->begin() + index);
}

bool LoadRoleByNid(const std::string& nid, RoleInfo& out)
{
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str(), true)) return false;
    SQLiteDB::Row row;
    bool found = false;
    if (!db.QueryOne("SELECT id FROM \"角色\" WHERE nid=?", { nid }, row, found)) return false;
    if (!found) return false;
    return LoadRole(RowNum(row, "id"), out);
}

bool SaveRole(RoleInfo& role, std::string* err = nullptr)
{
    if (!SaveRoleData(RoleId(role), role.data))
    {
        if (err) *err = "保存角色数据失败";
        return false;
    }
    return true;
}

bool IsLeader(const RoleInfo& role, const Gang& g)
{
    Member m;
    if (!FindMember(const_cast<Gang&>(g), RoleNid(role), &m)) return false;
    return m.adminLevel == 1 || m.title == "帮主";
}

bool IsManager(const RoleInfo& role, const Gang& g)
{
    Member m;
    if (!FindMember(const_cast<Gang&>(g), RoleNid(role), &m)) return false;
    return m.adminLevel < 7;
}

// ============================================================================
//  lua 职位表
// ============================================================================
struct TitleDef
{
    const char* name;
    int limit;
    int admin;
    long long salary;
};

const TitleDef kTitles[] = {
    { "帮主",   1,     1, 1225000 },
    { "副帮主", 1,     2, 1109000 },
    { "左护法", 1,     3,  900000 },
    { "右护法", 1,     3,  900000 },
    { "长老",   4,     4,  625000 },
    { "堂主",   6,     5,  400000 },
    { "香主",   6,     6,  225000 },
    { "精英",   24,    7,  100000 },
    { "帮众",   99999, 8,   60000 },
};

}   // namespace

namespace GangStore
{

int TitleLimit(const std::string& title)
{
    for (const auto& t : kTitles)
        if (title == t.name) return t.limit;
    return 0;
}

int AdminLevelOfTitle(const std::string& title)
{
    for (const auto& t : kTitles)
        if (title == t.name) return t.admin;
    return 8;
}

long long SalaryOfTitle(const std::string& title)
{
    for (const auto& t : kTitles)
        if (title == t.name) return t.salary;
    return 0;
}

int MapIdForLevel(int level)
{
    if (level > 1 && level < 4) return 1219;
    if (level > 4) return 1226;
    return 1218;
}

bool HasGang(const RoleInfo& role, std::string* name)
{
    std::string g = RoleGang(role);
    if (name) *name = g;
    return !g.empty();
}

void EnsureRoleDefaults(RoleInfo& role)
{
    EnsureRoleTable(role);
    if (!Find(role.data, "帮派")) SetStr(role.data, "帮派", "");
    if (!Find(role.data, "称谓")) SetStr(role.data, "称谓", "");
    if (!Find(role.data, "称谓列表")) SetArrayEmpty(role.data, "称谓列表");
    InitRoleGangData(role);
}

bool ListForRespond(std::vector<Brief>& out)
{
    out.clear();
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str(), true)) return false;
    SQLiteDB::Rows rows;
    if (!db.Query("SELECT nid,名称,帮主,等级,数据 FROM \"帮派\"", rows)) return false;
    for (const auto& row : rows)
    {
        Brief b;
        b.name = RowStr(row, "名称");
        if (b.name.empty()) continue;
        b.leader = RowStr(row, "帮主");
        b.level = (int)RowNum(row, "等级");
        LuaValue data = UnpackOf(row, "数据");
        b.founder = DStr(data, "创始人", b.leader);
        b.leader = DStr(data, "帮主", b.leader);
        b.purpose = DStr(data, "宗旨", "帮主很懒，什么也没写");
        b.response = (int)DNum(data, "响应", 1);
        b.level = (int)DNum(data, "等级", b.level);
        b.members = MemberCount(data);
        if (b.response < 10) out.push_back(std::move(b));
    }
    return true;
}

bool ListForApply(std::vector<Brief>& out)
{
    out.clear();
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str(), true)) return false;
    SQLiteDB::Rows rows;
    if (!db.Query("SELECT nid,名称,帮主,等级,数据 FROM \"帮派\"", rows)) return false;
    for (const auto& row : rows)
    {
        Brief b;
        b.name = RowStr(row, "名称");
        if (b.name.empty()) continue;
        b.leader = RowStr(row, "帮主");
        b.level = (int)RowNum(row, "等级");
        LuaValue data = UnpackOf(row, "数据");
        b.founder = DStr(data, "创始人", b.leader);
        b.leader = DStr(data, "帮主", b.leader);
        b.purpose = DStr(data, "宗旨", "帮主很懒，什么也没写");
        b.response = (int)DNum(data, "响应", 1);
        b.level = (int)DNum(data, "等级", b.level);
        b.members = MemberCount(data);
        if (b.response == 10) out.push_back(std::move(b));
    }
    return true;
}

bool LoadInfo(long long roleId, Info& out, std::string* err)
{
    RoleInfo role;
    if (!LoadRole(roleId, role))
    {
        if (err) *err = "读取角色失败";
        return false;
    }
    std::string gangName = RoleGang(role);
    if (gangName.empty())
    {
        if (err) *err = "你还没有加入任何帮派";
        return false;
    }

    Gang g;
    std::string loadErr;
    if (!LoadGangByName(gangName, g, &loadErr))
    {
        if (err) *err = loadErr.empty() ? "并没有找到你的帮派哦！" : loadErr;
        return false;
    }

    out.nid = g.nid;
    out.name = g.name;
    out.founder = DStr(g.data, "创始人");
    out.leader = DStr(g.data, "帮主", g.leader);
    out.purpose = DStr(g.data, "宗旨", "帮主很懒，什么也没写");
    out.level = (int)DNum(g.data, "等级", g.level);
    out.maxMembers = (int)DNum(g.data, "最大成员数量", 150);
    out.response = (int)DNum(g.data, "响应", 1);
    out.battleScore = DNum(g.data, "战绩值");
    out.funds = DNum(g.data, "帮派资金");
    out.construction = DNum(g.data, "建设度");
    out.fame = DNum(g.data, "名望值");
    out.prestige = DNum(g.data, "威望值");

    const std::string selfNid = RoleNid(role);
    const LuaValue* members = Find(g.data, "成员列表");
    if (members && members->type == LuaValue::Type::Table && members->tab)
    {
        for (const auto& kv : *members->tab)
        {
            Member m = ReadMember(kv.first, kv.second);
            if (m.nid == selfNid)
            {
                m.id = RoleId(role);
                m.name = RoleName(role);
                m.level = (int)RoleLevel(role);
                m.rebirth = (int)RoleRebirth(role);
                m.race = (int)RoleRace(role);
                m.sex = (int)RoleSex(role);
                m.model = (int)RoleModel(role);
                m.achievement = RoleAchievement(role);
                m.contribution = RoleContribution(role);
                m.status = "在线";
                m.online = true;
            }
            else
            {
                m.online = false;
                m.status = "离线";
            }
            out.memberList.push_back(std::move(m));
        }
    }
    std::stable_sort(out.memberList.begin(), out.memberList.end(),
                     [](const Member& a, const Member& b) {
                         if (a.online != b.online) return a.online > b.online;
                         if (a.adminLevel != b.adminLevel) return a.adminLevel < b.adminLevel;
                         return a.name < b.name;
                     });

    out.applications = ReadApplications(g.data);
    out.members = (int)out.memberList.size();
    return true;
}

bool Create(RoleInfo& role, const std::string& name, const std::string& purpose,
            std::string* err)
{
    const std::string gangName = name;
    if (gangName.empty())
    {
        if (err) *err = "请输入帮派名称";
        return false;
    }
    if (HasGang(role))
    {
        if (err) *err = "你已经有帮派了！";
        return false;
    }

    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str(), true))
    {
        if (err) *err = "打开数据库失败";
        return false;
    }
    SQLiteDB::Row row;
    bool found = false;
    if (!db.QueryOne("SELECT nid FROM \"帮派\" WHERE 名称=?", { gangName }, row, found))
    {
        if (err) *err = "查询帮派名称失败: " + db.LastError();
        return false;
    }
    if (found)
    {
        if (err) *err = "这个帮派名称已被占用,重新取个名字吧！";
        return false;
    }

    Gang g;
    g.name = gangName;
    g.leader = RoleName(role);
    g.level = 1;
    FillDefaultGangData(g, RoleName(role), purpose, (long long)std::time(nullptr));
    SetNum(g.data, "响应", 10);

    LuaValue& guards = ArrayField(g.data, "守护");
    guards.arr->clear();
    guards.arr->push_back(LuaValue::Str("大力战神"));
    guards.arr->push_back(LuaValue::Str("混乱战神"));

    AddMember(g, role, "帮主");
    if (!InsertGang(g, err)) return false;

    SetRoleGang(role, gangName);
    InitRoleGangData(role);
    RemoveGangTitles(role, gangName);
    AddGangTitle(role, gangName + "帮主");
    if (!SaveRole(role, err)) return false;

    Log("[GANG] 创建帮派 %s nid=%s 帮主=%s\n", gangName.c_str(), g.nid.c_str(), RoleName(role).c_str());
    return true;
}

bool Apply(RoleInfo& role, const std::string& gangName, std::string* err)
{
    Gang g;
    std::string loadErr;
    if (!LoadGangByName(gangName, g, &loadErr))
    {
        if (err) *err = loadErr.empty() ? "该帮派已经解散！#24" : loadErr;
        return false;
    }
    if (HasGang(role))
    {
        if (err) *err = "你已经加入了帮派，请先退出现在的帮派！#24";
        return false;
    }

    const std::string nid = RoleNid(role);
    if (FindApplication(g.data, nid) >= 0)
    {
        if (err) *err = "你已存在申请列表中";
        return false;
    }

    LuaValue& apps = ArrayField(g.data, "申请列表");
    LuaValue a = LuaValue::Tab();
    SetStr(a, "nid", nid);
    SetStr(a, "名字", RoleName(role));
    SetNum(a, "种族", RoleRace(role));
    SetNum(a, "性别", RoleSex(role));
    SetNum(a, "转生", RoleRebirth(role));
    SetNum(a, "等级", RoleLevel(role));
    apps.arr->push_back(std::move(a));
    if (!SaveGang(g, err)) return false;

    Log("[GANG] %s 申请加入 %s\n", RoleName(role).c_str(), gangName.c_str());
    return true;
}

bool Respond(RoleInfo& role, const std::string& gangName, std::string* err)
{
    Gang g;
    std::string loadErr;
    if (!LoadGangByName(gangName, g, &loadErr))
    {
        if (err) *err = loadErr.empty() ? "你相应的这个帮派不存在！" : loadErr;
        return false;
    }
    if (HasGang(role))
    {
        if (RoleGang(role) == gangName)
        {
            if (err) *err = "创建者或已经响应过的无法再次相应！";
        }
        else
        {
            if (err) *err = "你已经有帮派了！";
        }
        return false;
    }
    const int response = (int)DNum(g.data, "响应", 1);
    if (response > 10)
    {
        if (err) *err = "该帮派已经建成，无需响应";
        return false;
    }
    SetNum(g.data, "响应", response + 9);
    AddMember(g, role, "帮众");

    LuaValue& rl = ArrayField(g.data, "响应列表");
    bool exists = false;
    for (const auto& v : *rl.arr)
        if (v.type == LuaValue::Type::String && v.str == RoleNid(role)) exists = true;
    if (!exists) rl.arr->push_back(LuaValue::Str(RoleNid(role)));

    if (!SaveGang(g, err)) return false;

    SetRoleGang(role, gangName);
    InitRoleGangData(role);
    if (!SaveRole(role, err)) return false;

    Log("[GANG] %s 响应帮派 %s，响应=%d\n",
        RoleName(role).c_str(), gangName.c_str(), (int)DNum(g.data, "响应"));
    return true;
}

bool Approve(RoleInfo& admin, const std::string& gangName, const std::string& applicantNid,
             std::string* err)
{
    Gang g;
    std::string loadErr;
    if (!LoadGangByName(gangName, g, &loadErr))
    {
        if (err) *err = loadErr.empty() ? "该帮派已经解散！#24" : loadErr;
        return false;
    }
    if (!IsManager(admin, g))
    {
        if (err) *err = "没有管理权限";
        return false;
    }
    const int count = MemberCount(g.data);
    const int maxMembers = (int)DNum(g.data, "最大成员数量", 150);
    if (count >= maxMembers)
    {
        if (err) *err = "帮派人数已满,无法继续添加玩家";
        return false;
    }
    const int appIndex = FindApplication(g.data, applicantNid);
    if (appIndex < 0)
    {
        if (err) *err = "列表中不存在此玩家";
        return false;
    }

    RoleInfo target;
    if (!LoadRoleByNid(applicantNid, target))
    {
        if (err) *err = "读取申请玩家数据失败";
        return false;
    }
    if (HasGang(target))
    {
        RemoveApplication(g, appIndex);
        SaveGang(g, nullptr);
        if (err) *err = "目标已加入其他帮派";
        return false;
    }

    SetRoleGang(target, gangName);
    InitRoleGangData(target);
    AddGangTitle(target, gangName + "帮众");
    if (!SaveRole(target, err)) return false;

    AddMember(g, target, "帮众");
    RemoveApplication(g, appIndex);
    if (!SaveGang(g, err)) return false;

    Log("[GANG] %s 同意 %s 加入 %s\n", RoleName(admin).c_str(),
        RoleName(target).c_str(), gangName.c_str());
    return true;
}

bool Reject(RoleInfo& admin, const std::string& gangName, const std::string& applicantNid,
            std::string* err)
{
    Gang g;
    std::string loadErr;
    if (!LoadGangByName(gangName, g, &loadErr))
    {
        if (err) *err = loadErr.empty() ? "该帮派已经解散！#24" : loadErr;
        return false;
    }
    if (!IsManager(admin, g))
    {
        if (err) *err = "没有管理权限";
        return false;
    }
    const int idx = FindApplication(g.data, applicantNid);
    if (idx < 0)
    {
        if (err) *err = "列表中不存在此玩家";
        return false;
    }
    RemoveApplication(g, idx);
    if (!SaveGang(g, err)) return false;
    Log("[GANG] 拒绝 %s 加入 %s\n", applicantNid.c_str(), gangName.c_str());
    return true;
}

bool ClearApplications(RoleInfo& admin, const std::string& gangName, std::string* err)
{
    Gang g;
    std::string loadErr;
    if (!LoadGangByName(gangName, g, &loadErr))
    {
        if (err) *err = loadErr.empty() ? "该帮派已经解散！#24" : loadErr;
        return false;
    }
    if (!IsManager(admin, g))
    {
        if (err) *err = "没有管理权限";
        return false;
    }
    SetArrayEmpty(g.data, "申请列表");
    if (!SaveGang(g, err)) return false;
    Log("[GANG] 清空 %s 的入帮申请\n", gangName.c_str());
    return true;
}

bool Promote(RoleInfo& admin, const std::string& gangName, const std::string& targetNid,
             const std::string& title, std::string* err)
{
    Gang g;
    std::string loadErr;
    if (!LoadGangByName(gangName, g, &loadErr))
    {
        if (err) *err = loadErr.empty() ? "该帮派已经解散！#24" : loadErr;
        return false;
    }
    Member self;
    if (!FindMember(g, RoleNid(admin), &self))
    {
        if (err) *err = "你不是这个帮派的成员";
        return false;
    }
    if (self.adminLevel == 2 && title == "副帮主")
    {
        if (err) *err = "副帮主职位只能由帮主任命！";
        return false;
    }
    if (self.adminLevel != 1 && self.adminLevel != 2)
    {
        if (err) *err = "没有管理权限";
        return false;
    }
    if (self.nid == targetNid)
    {
        if (err) *err = "无法任命自己。";
        return false;
    }

    Member target;
    if (!FindMember(g, targetNid, &target))
    {
        if (err) *err = "不存在这位成员";
        return false;
    }
    if (target.title == title)
    {
        if (err) *err = "职务并没有变动";
        return false;
    }
    if (CountTitle(g, title) >= TitleLimit(title))
    {
        if (err) *err = "当前职位已达上限,无法继续任命";
        return false;
    }

    SetMemberTitle(g, targetNid, title);
    if (!SaveGang(g, err)) return false;

    RoleInfo targetRole;
    std::string targetErr;
    if (RoleNid(admin) == targetNid)
    {
        SetStr(admin.data, "帮派", gangName);
        RemoveGangTitles(admin, gangName);
        AddGangTitle(admin, gangName + title);
        if (!SaveRole(admin, &targetErr)) { if (err) *err = targetErr; return false; }
    }
    else if (LoadRoleByNid(targetNid, targetRole))
    {
        RemoveGangTitles(targetRole, gangName);
        AddGangTitle(targetRole, gangName + title);
        if (!SaveRole(targetRole, &targetErr)) { if (err) *err = targetErr; return false; }
    }

    Log("[GANG] %s 任命 %s 为 %s\n", RoleName(admin).c_str(), target.name.c_str(), title.c_str());
    return true;
}

bool Kick(RoleInfo& admin, const std::string& gangName, const std::string& targetNid,
          std::string* err)
{
    Gang g;
    std::string loadErr;
    if (!LoadGangByName(gangName, g, &loadErr))
    {
        if (err) *err = loadErr.empty() ? "该帮派已经解散！#24" : loadErr;
        return false;
    }
    Member self;
    if (!FindMember(g, RoleNid(admin), &self))
    {
        if (err) *err = "你不是这个帮派的成员";
        return false;
    }
    if (self.adminLevel != 1)
    {
        if (err) *err = "只有帮主才有踢人的权利";
        return false;
    }
    if (self.nid == targetNid) return false;
    Member target;
    if (!FindMember(g, targetNid, &target)) return false;
    if (target.adminLevel < 7)
    {
        if (err) *err = "这位成员在帮里拥有职位,请免除职位后踢出。";
        return false;
    }

    RemoveMember(g, targetNid);
    if (!SaveGang(g, err)) return false;

    RoleInfo targetRole;
    if (LoadRoleByNid(targetNid, targetRole))
    {
        SetRoleGang(targetRole, "");
        InitRoleGangData(targetRole);
        LuaValue* gd = nullptr;
        if (targetRole.data.tab)
        {
            auto it = targetRole.data.tab->find(U("帮派数据"));
            if (it != targetRole.data.tab->end()) gd = &it->second;
        }
        if (gd)
        {
            const long long c = DNum(*gd, "帮派贡献");
            SetNum(*gd, "帮派贡献", (long long)std::floor(c * 0.7));
        }
        ResetRoleGuard(targetRole);
        RemoveGangTitles(targetRole, gangName);
        if (!SaveRole(targetRole, err)) return false;
    }

    Log("[GANG] %s 踢出 %s\n", RoleName(admin).c_str(), target.name.c_str());
    return true;
}

bool Leave(RoleInfo& role, std::string* err)
{
    std::string gangName = RoleGang(role);
    if (gangName.empty())
    {
        if (err) *err = "你并没有帮派！";
        return false;
    }
    Gang g;
    std::string loadErr;
    if (!LoadGangByName(gangName, g, &loadErr))
    {
        if (err) *err = loadErr.empty() ? "并没有找到你的帮派哦！" : loadErr;
        return false;
    }
    Member self;
    if (!FindMember(g, RoleNid(role), &self))
    {
        SetRoleGang(role, "");
        SaveRole(role, nullptr);
        if (err) *err = "你已成功脱离帮派";
        return false;
    }

    if (self.title == "帮主")
    {
        Member deputy;
        bool hasDeputy = false;
        LuaValue& members = MembersTable(g);
        for (const auto& kv : *members.tab)
        {
            if (kv.second.type != LuaValue::Type::Table) continue;
            if (DStr(kv.second, "职务") == "副帮主")
            {
                deputy = ReadMember(kv.first, kv.second);
                hasDeputy = true;
                break;
            }
        }
        if (!hasDeputy)
        {
            if (err) *err = "由于你是帮主,帮派内没有可以继任的副帮主,无法退出！#R如需解散帮派,请联系管理处理。";
            return false;
        }
        SetMemberTitle(g, deputy.nid, "帮主");
        SetStr(g.data, "帮主", deputy.name);
        g.leader = deputy.name;

        RoleInfo deputyRole;
        if (LoadRoleByNid(deputy.nid, deputyRole))
        {
            RemoveGangTitles(deputyRole, gangName);
            AddGangTitle(deputyRole, gangName + "帮主");
            SaveRole(deputyRole, nullptr);
        }
    }

    const long long contribution = RoleContribution(role);
    LuaValue* gd = nullptr;
    if (role.data.tab)
    {
        auto it = role.data.tab->find(U("帮派数据"));
        if (it != role.data.tab->end()) gd = &it->second;
    }
    if (gd) SetNum(*gd, "帮派贡献", (long long)std::floor(contribution * 0.7));
    ResetRoleGuard(role);
    RemoveGangTitles(role, gangName);
    SetRoleGang(role, "");
    RemoveMember(g, self.nid);
    if (!SaveGang(g, err)) return false;
    if (!SaveRole(role, err)) return false;

    Log("[GANG] %s 退出帮派 %s\n", RoleName(role).c_str(), gangName.c_str());
    return true;
}

bool Upgrade(RoleInfo& role, std::string* err)
{
    std::string gangName = RoleGang(role);
    if (gangName.empty())
    {
        if (err) *err = "你并没有帮派！";
        return false;
    }
    Gang g;
    if (!LoadGangByName(gangName, g, nullptr))
    {
        if (err) *err = "并没有找到你的帮派哦！";
        return false;
    }
    if (!IsLeader(role, g))
    {
        if (err) *err = "去去去,少来消遣我。";
        return false;
    }
    const int level = (int)DNum(g.data, "等级", 1);
    static const long long kNeed[] = { 20000, 60000, 120000, 200000 };
    if (level < 1 || level > 4 || DNum(g.data, "建设度") < kNeed[level - 1])
    {
        if (err) *err = "建设度不足，无法升级帮派";
        return false;
    }
    const int newLevel = level + 1;
    SetNum(g.data, "等级", newLevel);
    static const int kMax[] = { 150, 200, 225, 1000, 2000 };
    if (newLevel >= 1 && newLevel <= 5) SetNum(g.data, "最大成员数量", kMax[newLevel - 1]);
    g.level = newLevel;
    if (!SaveGang(g, err)) return false;
    Log("[GANG] %s 升级到 %d 级\n", gangName.c_str(), newLevel);
    return true;
}

bool AddConstruction(RoleInfo& role, long long n, std::string* err)
{
    // lua 接口:添加帮派建设：没有帮派 / 帮派不存在 → 直接返回
    if (n <= 0) return false;
    const std::string gangName = RoleGang(role);
    if (gangName.empty())
    {
        if (err) *err = "你并没有帮派";
        return false;
    }
    Gang g;
    if (!LoadGangByName(gangName, g, nullptr))
    {
        if (err) *err = "并没有找到你的帮派哦！";
        return false;
    }
    SetNum(g.data, "建设度", DNum(g.data, "建设度", 0) + n);
    if (!SaveGang(g, err)) return false;
    Log("[GANG] %s 建设度 +%lld\n", gangName.c_str(), n);
    return true;
}

bool SetPurpose(RoleInfo& role, const std::string& purpose, std::string* err)
{    std::string gangName = RoleGang(role);
    if (gangName.empty())
    {
        if (err) *err = "你并没有帮派！";
        return false;
    }
    Gang g;
    if (!LoadGangByName(gangName, g, nullptr))
    {
        if (err) *err = "并没有找到你的帮派哦！";
        return false;
    }
    if (!IsLeader(role, g))
    {
        if (err) *err = "去去去,少来消遣我。";
        return false;
    }
    SetStr(g.data, "宗旨", purpose.empty() ? "帮主很懒，什么也没写" : purpose);
    if (!SaveGang(g, err)) return false;
    return true;
}

}   // namespace GangStore
