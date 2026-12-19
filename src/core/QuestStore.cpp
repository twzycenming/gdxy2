#include "core/QuestStore.hpp"

#include "core/DatabaseInit.hpp"
#include "core/QuestCatalog.h"
#include "core/SQLiteDB.h"
#include "core/LuaValue.hpp"
#include "core/MapNameTable.hpp"
#include "core/TaskDaily.hpp"        // 详情里的「当前第N次」= 数据.其它.<xx>次数
#include "utils.hpp"

#include <cstdio>
#include <ctime>

namespace
{

bool OpenDb(SQLiteDB& db)
{
    if (!db.Open(ResDbPath().c_str()))
    {
        Log("[QUEST] 打开 game.db 失败：%s\n", db.LastError().c_str());
        return false;
    }
    return true;
}

// lua 初始化.lua:494 获取剩余时间(seconds) → "%02d:%02d:%02d"
std::string LeftTimeText(long long expireAt)
{
    long long left = expireAt - (long long)time(nullptr);
    if (left < 0) left = 0;
    char buf[32];
    snprintf(buf, sizeof(buf), "%02lld:%02lld:%02lld",
             left / 3600, (left % 3600) / 60, left % 60);
    return std::string(buf);
}

// lua 的存档 数据 blob（对象\任务\任务.lua:109 加载存档 → self.数据）
// 本工程只放 lua 会用到的进度字段，按 LuaValue 打包成 blob
SQLiteDB::Blob PackQuestData(const LuaValue& data)
{
    mp::Packer p;
    data.PackTo(p);
    return SQLiteDB::Blob(p.buf.begin(), p.buf.end());
}

}   // namespace

namespace QuestStore
{

bool HasQuest(long long roleId, const std::string& name)
{
    if (roleId <= 0 || name.empty()) return false;
    SQLiteDB db;
    if (!OpenDb(db)) return false;

    SQLiteDB::Params params;
    params.push_back(static_cast<int64_t>(roleId));
    params.push_back(name);
    SQLiteDB::Rows rows;
    bool has = false;
    if (db.Query("SELECT COUNT(*) AS c FROM \"任务\" WHERE rid = ?1 AND 名称 = ?2", params, rows))
    {
        if (!rows.empty())
        {
            auto it = rows[0].find("c");
            if (it != rows[0].end()) has = (SQLiteDB::ToInt64(it->second) > 0);
        }
    }
    db.Close();
    return has;
}

int AddQuest(long long roleId, const std::string& name, std::string* err, int progress)
{
    if (err) err->clear();
    if (roleId <= 0) { if (err) *err = "角色未就绪"; return 0; }
    if (progress < 0) progress = 1;

    // lua 生成任务 { 名称 = 'xxx' } 走任务脚本表，本工程从 QuestCatalog 取
    const QuestDef* def = QuestCatalog::FindByName(name);
    if (!def)
    {
        if (err) *err = "任务目录里没有「" + name + "」";
        Log("[QUEST] 生成任务失败：目录里没有「%s」\n", name.c_str());
        return 0;
    }

    // lua 任务_添加(T)：`and not self:任务_获取(T.名称)` —— 同名任务不重复给
    if (HasQuest(roleId, def->name))
    {
        Log("[QUEST] 任务已存在，跳过：%s\n", def->name);
        if (err) *err = "已存在该任务";
        return 0;
    }

    SQLiteDB db;
    if (!OpenDb(db)) { if (err) *err = "打开数据库失败"; return 0; }

    // lua 任务:取存档数据 —— rid / nid / 名称 / 获得时间 / 数据
    // lua 任务初始化时 self.进度 = 1（新手剧情.lua:309-311）；
    // 若 生成任务 里带了 `进度=N`（如 日常_情花任务 进度=1、日常_降魔任务 进度=1），用它的初值
    LuaValue data = LuaValue::Tab();
    data.Set(U("进度"), LuaValue::Num(progress));

    SQLiteDB::Params params;
    // nid 是「任务」表主键（全表唯一）：lua 是运行期 _生成ID() 每条任务一个随机串，
    // 所以同一任务名在不同角色身上是不同 nid。本工程用 角色id*1000000 + 目录号 编码，
    // 既唯一又能反解出目录任务（目录号 < 1000000，角色 id 是自增小整数）。
    // 不能用目录号裸当 nid：那样第二个角色写同名任务会把第一个角色的行 REPLACE 掉。
    const long long questNid = roleId * 1000000LL + (long long)def->nid;
    params.push_back(std::to_string(questNid));                 // nid
    params.push_back(static_cast<int64_t>(roleId));             // rid
    params.push_back(def->name);                                // 名称（存档用真实名称，显示名是 别名）
    params.push_back(static_cast<int64_t>(std::time(nullptr))); // 获得时间（lua os.time()）
    params.push_back(PackQuestData(data));                      // 数据

    const bool ok = db.Execute(
        "INSERT OR REPLACE INTO \"任务\"(nid, rid, 名称, 获得时间, 数据) VALUES(?1, ?2, ?3, ?4, ?5)",
        params);
    const std::string dbErr = db.LastError();
    db.Close();

    if (!ok)
    {
        if (err) *err = "写入任务表失败：" + dbErr;
        Log("[QUEST] 写入任务失败 %s：%s\n", def->name, dbErr.c_str());
        return 0;
    }
    Log("[QUEST] 添加任务 nid=%lld 名称=%s 类型=%s 可取消=%d 时间=%lld\n",
        questNid, def->name, (def->type && *def->type) ? def->type : "其它任务",
        def->canCancel ? 1 : 0, (long long)std::time(nullptr));
    return 1;
}

bool ReadData(long long roleId, const std::string& name, LuaValue* out)
{
    if (roleId <= 0 || name.empty() || !out) return false;
    SQLiteDB db;
    if (!OpenDb(db)) return false;

    SQLiteDB::Params params;
    params.push_back(static_cast<int64_t>(roleId));
    params.push_back(name);
    SQLiteDB::Rows rows;
    bool ok = false;
    if (db.Query("SELECT 数据 FROM \"任务\" WHERE rid = ?1 AND 名称 = ?2 LIMIT 1", params, rows)
        && !rows.empty())
    {
        auto it = rows[0].find("数据");
        if (it != rows[0].end())
        {
            SQLiteDB::Blob blob = SQLiteDB::ToBlob(it->second);
            if (!blob.empty())
            {
                *out = LuaValue::Unpack(blob);
                ok = true;
            }
        }
    }
    db.Close();
    return ok;
}

bool WriteData(long long roleId, const std::string& name, const LuaValue& data)
{
    if (roleId <= 0 || name.empty()) return false;
    SQLiteDB db;
    if (!OpenDb(db)) return false;

    SQLiteDB::Params params;
    params.push_back(PackQuestData(data));
    params.push_back(static_cast<int64_t>(roleId));
    params.push_back(name);
    const bool ok = db.Execute("UPDATE \"任务\" SET 数据 = ?1 WHERE rid = ?2 AND 名称 = ?3", params);
    if (!ok) Log("[QUEST] 写任务数据失败 %s：%s\n", name.c_str(), db.LastError().c_str());
    // UPDATE 命中 0 行 = 该角色根本没有这条任务（行没建过）：
    //   以前这里静默成功，buff（摄妖香/双倍时间）就变成「写进去了、回读是 0」，
    //   现在显式记一条日志，方便从 debug.txt 一眼看出是「没建行」而不是「时间算错」
    else if (db.Changes() == 0)
        Log("[QUEST] 写任务数据未命中任何行 rid=%lld 名称=%s（该角色没有这条任务，需要先 添加任务）\n",
            roleId, name.c_str());
    db.Close();
    return ok;
}

// lua 任务:生成怪物 把 MAP / 位置 / 怪名 记在任务对象上（self.MAP、self.位置、self.怪名），
// 随任务存档一起走；这里同样写进「数据」blob，键名照 lua 的字段名
bool SetMonsterInfo(long long roleId, const std::string& name, const MonsterInfo& info)
{
    if (roleId <= 0 || name.empty()) return false;
    LuaValue data = LuaValue::Tab();
    if (!ReadData(roleId, name, &data) || data.type != LuaValue::Type::Table)
        data = LuaValue::Tab();
    data.Set(U("MAP"),   LuaValue::Num(info.mapId));
    data.Set(U("位置"),  LuaValue::Str(info.loc));
    data.Set(U("怪名"),  LuaValue::Str(info.name));
    data.Set(U("X"),     LuaValue::Num(info.gx));
    data.Set(U("Y"),     LuaValue::Num(info.gy));
    if (info.shape > 0) data.Set(U("外形"), LuaValue::Num(info.shape));
    // lua 打海盗.lua: self.时间 = os.time() + ttl —— 任务取详情 用它算「剩余%d分钟」
    if (info.expireAt > 0) data.Set(U("时间"), LuaValue::Num((double)info.expireAt));
    return WriteData(roleId, name, data);
}

bool GetMonsterInfo(long long roleId, const std::string& name, MonsterInfo* out)
{
    if (!out) return false;
    *out = MonsterInfo();
    LuaValue data;
    if (!ReadData(roleId, name, &data) || data.type != LuaValue::Type::Table) return false;

    auto get = [&](const char* k) -> const LuaValue* {
        if (!data.tab) return nullptr;
        auto it = data.tab->find(std::string(k));
        return it == data.tab->end() ? nullptr : &it->second;
    };
    const LuaValue* vMap  = get("MAP");
    const LuaValue* vLoc  = get("位置");
    const LuaValue* vName = get("怪名");
    const LuaValue* vX    = get("X");
    const LuaValue* vY    = get("Y");
    if (!vLoc || !vName) return false;

    out->mapId = (vMap && vMap->type == LuaValue::Type::Number) ? (int)vMap->num : 0;
    out->loc   = vLoc->str;
    out->name  = vName->str;
    out->gx    = (vX && vX->type == LuaValue::Type::Number) ? (int)vX->num : 0;
    out->gy    = (vY && vY->type == LuaValue::Type::Number) ? (int)vY->num : 0;
    const LuaValue* vShape = get("外形");
    out->shape = (vShape && vShape->type == LuaValue::Type::Number) ? (int)vShape->num : 0;
    const LuaValue* vTime = get("时间");
    out->expireAt = (vTime && vTime->type == LuaValue::Type::Number) ? (long long)vTime->num : 0;
    out->valid = !out->name.empty();
    return out->valid;
}

// 任务详情：目录里存的是「lua 任务取详情 的 format 模板」，这里按脚本语义填参数。
//   lua 打海盗.lua:11   string.format('#Y任务目的:#r#W去#Y%s#W击退#G#u%s#W#u(剩余%d分钟)',
//                                    self.位置, self.怪名, (self.时间 - os.time()) // 60)
//   lua 日常_情花任务.lua:27  string.format('情花种在了#G%s#W,请速去呵护情花长大。', self.位置)
// 其它任务的模板参数更多（例如 抓鬼 要 9 个），没有对应数据就原样返回，避免填错位。
std::string DetailText(long long roleId, const std::string& name)
{
    const QuestDef* def = QuestCatalog::FindByName(name);
    std::string tpl = (def && def->detail && *def->detail) ? def->detail : "无详情";
    if (tpl.find('%') == std::string::npos) return tpl;

    MonsterInfo mi;
    const bool hasMi = GetMonsterInfo(roleId, name, &mi);
    std::vector<std::string> args;
    if (name == "打海盗" && hasMi && !mi.name.empty())
    {
        int mins = 0;
        if (mi.expireAt > 0)
        {
            const long long now = (long long)time(nullptr);
            mins = (int)((mi.expireAt - now) / 60);
            if (mins < 0) mins = 0;
        }
        else
        {
            // 老存档的「数据」里没有 lua 的 self.时间：整段倒计时去掉，
            // 免得永远显示「剩余 0 分钟」
            const std::string seg = "(剩余%d分钟)";
            const std::size_t p = tpl.find(seg);
            if (p != std::string::npos) tpl.erase(p, seg.size());
        }
        args.push_back(mi.loc.empty() ? mi.name : mi.loc);   // self.位置
        args.push_back(mi.name);                             // self.怪名
        if (mi.expireAt > 0) args.push_back(std::to_string(mins));   // 剩余分钟
    }
    else if (name == "日常_情花任务" && hasMi && !mi.loc.empty())
    {
        args.push_back(mi.loc);                              // self.位置
    }
    // lua 日常打怪类（抓鬼/五环/修罗/鬼王）的详情模板是 9 槽：
    //   '去#G%s(%s,%s)#W寻找#u#G#m({%s,%s,%s})%s#m#u#W[#G%s/10#W]#r#W剩余时间:%s'
    // 参数顺序照 lua 脚本：地图名,坐标x,坐标y, 地图名,坐标x,坐标y, 怪名, 当前第N次, 剩余时间(HH:MM:SS)
    else if (hasMi && !mi.name.empty() && tpl.find("#m({") != std::string::npos
             && tpl.find("%s(%s,%s)") != std::string::npos)
    {
        const std::string mapName = MapNameTable::NameOf(mi.mapId);
        const std::string sx = std::to_string(mi.gx), sy = std::to_string(mi.gy);
        args.push_back(mapName); args.push_back(sx); args.push_back(sy);
        args.push_back(mapName); args.push_back(sx); args.push_back(sy);
        args.push_back(mi.name);
        // 当前第N次：lua 取的是 玩家.其它.<xx>次数（存档在 角色.数据.其它，缺键当 0）
        std::string nth = "1";
        if (const TaskDaily::Def* d = TaskDaily::Find(name))
        {
            RoleInfo role;
            if (LoadRole(roleId, role))
            {
                const int c = TaskDaily::Counter(role, *d);
                nth = std::to_string(c > 0 ? c : 1);
            }
        }
        args.push_back(nth);
        args.push_back(LeftTimeText(mi.expireAt));            // lua 获取剩余时间 → HH:MM:SS
    }
    // 打图任务：6 槽 '前往#Y%s#W场景，捉拿#m({%s,%s,%s})%s#m(剩余%d分钟)'
    // 参数顺序照 lua：位置, 地图名, 坐标x, 坐标y, 怪名, 剩余分钟
    // （只在正好 6 槽时填：天庭任务那种 4 段链接 + 17 槽的模板不能套这个顺序）
    else if (hasMi && !mi.name.empty() && tpl.find("#m({") != std::string::npos
             && [&tpl]() { int n = 0; for (std::size_t i = 0; i + 1 < tpl.size(); ++i)
                              if (tpl[i] == '%' && (tpl[i+1] == 's' || tpl[i+1] == 'd' || tpl[i+1] == 'u')) ++n;
                          return n; }() == 6)
    {
        int mins = 0;
        if (mi.expireAt > 0)
        {
            const long long now = (long long)time(nullptr);
            mins = (int)((mi.expireAt - now) / 60);
            if (mins < 0) mins = 0;
        }
        args.push_back(mi.loc);                               // self.位置
        args.push_back(MapNameTable::NameOf(mi.mapId));       // map.名称
        args.push_back(std::to_string(mi.gx));
        args.push_back(std::to_string(mi.gy));
        args.push_back(mi.name);
        args.push_back(std::to_string(mins));
    }
    // 参数一个都没取到：槽位少（1~3 个，如情花任务缺位置）就填「未知」，
    // 槽位很多的复杂模板（抓鬼要 9 个）保持原样，避免整段都是「未知」。
    if (args.empty())
    {
        int slots = 0;
        for (std::size_t i = 0; i + 1 < tpl.size(); ++i)
            if (tpl[i] == '%' && (tpl[i + 1] == 's' || tpl[i + 1] == 'd' || tpl[i + 1] == 'u'))
                ++slots;
        if (slots > 3) return tpl;
    }

    // 简易 string.format：只认 %s / %d / %u，按出现顺序吃参数；参数不够就留空
    std::string out;
    std::size_t ai = 0;
    for (std::size_t i = 0; i < tpl.size(); ++i)
    {
        if (tpl[i] == '%' && i + 1 < tpl.size())
        {
            const char c = tpl[i + 1];
            if (c == '%') { out += '%'; ++i; continue; }
            if (c == 's' || c == 'd' || c == 'u')
            {
                // 参数没准备好（例如老存档缺任务怪位置）：给「未知」而不是露出 %s
                out += (ai < args.size()) ? args[ai] : std::string("未知");
                ++ai;
                ++i;
                continue;
            }
        }
        out += tpl[i];
    }
    return out;
}

bool DeleteQuest(long long roleId, const std::string& name)
{
    if (roleId <= 0 || name.empty()) return false;
    SQLiteDB db;
    if (!OpenDb(db)) return false;

    SQLiteDB::Params params;
    params.push_back(static_cast<int64_t>(roleId));
    params.push_back(name);
    const bool ok = db.Execute("DELETE FROM \"任务\" WHERE rid = ?1 AND 名称 = ?2", params);
    if (!ok) Log("[QUEST] 删除任务失败 %s：%s\n", name.c_str(), db.LastError().c_str());
    db.Close();
    if (ok) Log("[QUEST] 删除任务 rid=%lld 名称=%s（已走完）\n", roleId, name.c_str());
    return ok;
}

int GrantNewbieQuests(RoleInfo& role, std::string* err)
{
    if (err) err->clear();
    const long long rid = role.DBNum("id");
    if (rid <= 0) { if (err) *err = "角色未就绪"; return 0; }

    // lua 角色.lua:65  `if not self.新手剧情 then`
    if (role.DataHas("新手剧情") && role.data[U("新手剧情")].AsBool())
    {
        // 标志已经有了：lua 里不会再给。但存档标志在而任务行丢了（例如被别的角色
        // 用同名 nid REPLACE 覆盖过），这里自愈补回，避免玩家的新手任务凭空消失
        if (HasQuest(rid, "新手剧情"))
        {
            Log("[QUEST] rid=%lld 新手剧情已初始化过，跳过\n", rid);
            return 0;
        }
        Log("[QUEST] rid=%lld 标志在但任务行缺失 → 补回新手任务\n", rid);
        int fixed = 0;
        fixed += AddQuest(rid, "新手剧情", err);
        fixed += AddQuest(rid, "引导_升级检测", err);
        return fixed;
    }

    int added = 0;
    // lua:67-68  新手剧情（进任务栏）
    added += AddQuest(rid, "新手剧情", err);
    // lua:69-70  引导_升级检测（脚本里 是否隐藏 = true，任务窗口过滤掉，所以任务栏只看到 1 条）
    added += AddQuest(rid, "引导_升级检测", err);

    // lua:66  self.新手剧情 = true
    if (!role.HasData()) role.data = LuaValue::Tab();
    role.data.Set(U("新手剧情"), LuaValue::Bool(true));
    if (!SaveRoleData(rid, role.data))
    {
        if (err) *err = "保存角色数据失败";
        Log("[QUEST] rid=%lld 新手剧情 标志保存失败\n", rid);
    }

    Log("[QUEST] 建号初始化任务 rid=%lld 新增=%d 条（新手剧情 + 引导_升级检测，lua 角色.lua:65-71）\n",
        rid, added);
    return added;
}

}   // namespace QuestStore
