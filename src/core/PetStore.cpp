// PetStore.cpp
//  对齐 lua：对象\角色\宠物.lua 的 宠物_添加 / 宠物_初始化，以及 数据库\存档.lua 的「宠物」表写法：
//    · 主键 nid（nanoid 21 位，与物品一致）
//    · 外形/名称/等级/耐力/最大耐力/经验/最大经验 用列
//    · 名称颜色/是否选中/是否观看/获得时间 用 数据 blob（cmsgpack）
#include "core/PetStore.hpp"

#include "DatabaseInit.hpp"
#include "LuaValue.hpp"
#include "SQLiteDB.h"
#include "core/ItemStore.hpp"
#include "utils.hpp"

#include <ctime>

namespace {

LuaValue UnpackOf(const SQLiteDB::Row& r, const char* k)
{
    auto it = r.find(U(k));
    if (it == r.end()) return LuaValue::Nil();
    const SQLiteDB::Blob blob = SQLiteDB::ToBlob(it->second);
    if (blob.empty()) return LuaValue::Nil();
    return LuaValue::Unpack(blob);
}

void ReadPetRow(const SQLiteDB::Row& r, PetStore::Pet& p)
{
    p.nid    = SQLiteDB::ToString(r.at(U("nid")));
    p.rid    = SQLiteDB::ToInt64(r.at(U("rid")));
    p.shape  = (int)SQLiteDB::ToInt64(r.at(U("外形")));
    p.name   = SQLiteDB::ToString(r.at(U("名称")));
    p.level  = (int)SQLiteDB::ToInt64(r.at(U("等级")));
    p.stamina = (int)SQLiteDB::ToInt64(r.at(U("耐力")));
    p.maxStamina = (int)SQLiteDB::ToInt64(r.at(U("最大耐力")));
    p.exp    = SQLiteDB::ToInt64(r.at(U("经验")));
    p.maxExp = SQLiteDB::ToInt64(r.at(U("最大经验")));

    LuaValue d = UnpackOf(r, "数据");
    if (d.Has(U("名称颜色"))) p.nameColor = d[U("名称颜色")].AsNum();
    if (d.Has(U("是否选中"))) p.selected  = d[U("是否选中")].AsBool();
    if (d.Has(U("是否观看"))) p.watching  = d[U("是否观看")].AsBool();
}

const char* kPetCols =
    "nid, rid, 外形, 名称, 等级, 耐力, 最大耐力, 经验, 最大经验, 数据";

} // namespace

long long PetStore::NameColorOfTurn(int turn)
{
    // lua 接口:领养时间宠 的 _名称颜色[转生+1]
    static const long long kColors[5] = {
        0xFF8C00FFLL, // 0 转：橙
        0xEE82EEFFLL, // 1 转：粉
        0x7B68EEFFLL, // 2 转：紫
        0x0000CDFFLL, // 3 转：深蓝
        0x4B0082FFLL  // 4 转：深紫
    };
    if (turn < 0) turn = 0;
    if (turn > 4) turn = 4;
    return kColors[turn];
}

int PetStore::AddTimePet(long long roleId, const std::string& name, int shape,
                         int turn, std::string* err, Pet* out)
{
    if (roleId <= 0)
    {
        if (err) *err = "角色未就绪";
        return 0;
    }
    if (name.empty() || shape <= 0)
    {
        if (err) *err = "宠物名称/外形不合法";
        return 0;
    }

    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        if (err) *err = "数据库打不开: " + db.LastError();
        return 0;
    }

    SQLiteDB::Params q;
    q.push_back((int64_t)roleId);
    SQLiteDB::Rows rows;
    if (!db.Query(std::string("SELECT ") + kPetCols + " FROM \"宠物\" WHERE rid = ? ORDER BY rowid", q, rows))
    {
        if (err) *err = "读宠物表失败: " + db.LastError();
        db.Close();
        return 0;
    }

    const long long now = (long long)std::time(nullptr);
    const long long color = NameColorOfTurn(turn);

    if (rows.empty())
    {
        // lua 角色:宠物_添加：P.rid=self.id；没有当前宠物 → 是否选中=true
        LuaValue data = LuaValue::Tab();
        data.Set(U("名称颜色"), LuaValue::Num(color));
        data.Set(U("是否选中"), LuaValue::Bool(true));
        data.Set(U("是否观看"), LuaValue::Bool(false));
        data.Set(U("获得时间"), LuaValue::Num(now));
        mp::Packer packer;
        data.PackTo(packer);

        const std::string nid = ItemStore::NewNid();
        SQLiteDB::Params ins;
        ins.push_back(nid);
        ins.push_back((int64_t)roleId);
        ins.push_back((long long)shape);
        ins.push_back(name);
        ins.push_back((long long)0);              // 等级：lua 新宠物 0
        ins.push_back((long long)0);              // 耐力
        ins.push_back((long long)0);              // 最大耐力 = 等级*10
        ins.push_back((long long)0);              // 经验
        ins.push_back((long long)0);              // 最大经验 = 等级*等级*6
        ins.push_back(SQLiteDB::Blob(packer.buf.begin(), packer.buf.end()));

        if (!db.Execute("INSERT INTO \"宠物\"(" + std::string(kPetCols) + ") VALUES(?,?,?,?,?,?,?,?,?,?)", ins))
        {
            if (err) *err = "写宠物表失败: " + db.LastError();
            db.Close();
            return 0;
        }

        if (out)
        {
            *out = Pet();
            out->nid = nid;
            out->rid = roleId;
            out->shape = shape;
            out->name = name;
            out->nameColor = color;
            out->selected = true;
            out->watching = false;
        }
        Log("[PET] 宠物_添加 rid=%lld nid=%s 名称=%s 外形=%d（新增）\n",
            roleId, nid.c_str(), name.c_str(), shape);
        db.Close();
        return 1;
    }

    // 已有宠物：lua 接口:领养时间宠 走 else 分支 → 改第一只的 名称/名称颜色/外形，不新建
    Pet first;
    ReadPetRow(rows[0], first);
    LuaValue data = UnpackOf(rows[0], "数据");
    if (data.type == LuaValue::Type::Nil)
        data = LuaValue::Tab();
    data.Set(U("名称颜色"), LuaValue::Num(color));

    mp::Packer packer;
    data.PackTo(packer);

    SQLiteDB::Params up;
    up.push_back(name);
    up.push_back((long long)shape);
    up.push_back(SQLiteDB::Blob(packer.buf.begin(), packer.buf.end()));
    up.push_back(first.nid);
    if (!db.Execute("UPDATE \"宠物\" SET 名称 = ?, 外形 = ?, 数据 = ? WHERE nid = ?", up))
    {
        if (err) *err = "更新宠物表失败: " + db.LastError();
        db.Close();
        return 0;
    }

    if (out)
    {
        *out = first;
        out->name = name;
        out->shape = shape;
        out->nameColor = color;
    }
    Log("[PET] 宠物_添加 rid=%lld nid=%s 名称=%s 外形=%d（替换第一只）\n",
        roleId, first.nid.c_str(), name.c_str(), shape);
    db.Close();
    return 2;
}

bool PetStore::LoadAll(long long roleId, std::vector<Pet>& out)
{
    out.clear();
    if (roleId <= 0) return false;

    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str(), true)) return false;

    SQLiteDB::Params q;
    q.push_back((int64_t)roleId);
    SQLiteDB::Rows rows;
    if (!db.Query(std::string("SELECT ") + kPetCols + " FROM \"宠物\" WHERE rid = ? ORDER BY rowid", q, rows))
    {
        db.Close();
        return false;
    }
    out.reserve(rows.size());
    for (const auto& r : rows)
    {
        Pet p;
        ReadPetRow(r, p);
        out.push_back(p);
    }
    db.Close();
    return true;
}

bool PetStore::LoadCurrent(long long roleId, Pet* out)
{
    std::vector<Pet> pets;
    if (!LoadAll(roleId, pets) || pets.empty()) return false;

    // lua 角色:宠物_初始化：宠物.是否选中 → 当前宠物
    for (const auto& p : pets)
    {
        if (p.selected)
        {
            if (out) *out = p;
            return true;
        }
    }
    if (out) *out = pets.front();
    return true;
}

int PetStore::Count(long long roleId)
{
    if (roleId <= 0) return 0;

    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str(), true)) return 0;

    SQLiteDB::Params q;
    q.push_back((int64_t)roleId);
    SQLiteDB::Rows rows;
    if (!db.Query("SELECT COUNT(*) AS n FROM \"宠物\" WHERE rid = ?", q, rows) || rows.empty())
    {
        db.Close();
        return 0;
    }
    const int n = (int)SQLiteDB::ToInt64(rows[0].at(U("n")));
    db.Close();
    return n;
}
