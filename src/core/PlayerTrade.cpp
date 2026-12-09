// ============================================================================
//  PlayerTrade.cpp -- 单机「玩家之间交易」（多开进程互通，见 PlayerTrade.h）
//
//  为什么用文件当会话通道：两个客户端进程各写各的报价文件，谁也不用锁谁；
//  读方靠「临时文件 + 改名」保证不会读到写了一半的内容。真正的物品/银子只
//  在双方都「确定」之后，由发起方进程在一个 SQLite 事务里一次改完。
// ============================================================================

#include "core/PlayerTrade.h"

#include "core/DatabaseInit.hpp"
#include "core/ItemLibrary.hpp"
#include "core/ItemStore.hpp"
#include "core/MoneySignal.hpp"
#include "core/SQLiteDB.h"
#include "core/utils.hpp"
#include "PlayerNet.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace
{

PlayerTrade::LocalRole g_local;
std::string             g_sid;                 // 当前会话目录名（空=没在交易）
bool                    g_host = false;
bool                    g_acceptedNotified = false;
std::string             g_peerSig;             // 对方报价文件的签名（变化才发事件）
std::set<std::string>   g_prompted;            // 已经弹过确认框的会话，避免重复弹
std::string             g_lastError;

std::string RowStr(const SQLiteDB::Row& r, const char* k)
{
    auto it = r.find(U(k));
    return it == r.end() ? std::string() : SQLiteDB::ToString(it->second);
}
long long RowNum(const SQLiteDB::Row& r, const char* k)
{
    auto it = r.find(U(k));
    return it == r.end() ? 0 : SQLiteDB::ToInt64(it->second);
}

const int kPending = 0;
const int kActive  = 1;
const int kDone    = 2;
const int kDeclined = 3;
const int kCancelled = 4;
const int kFailed  = 5;

std::string StateToString(int st)
{
    switch (st)
    {
    case kPending:   return "pending";
    case kActive:    return "active";
    case kDone:      return "done";
    case kDeclined:  return "declined";
    case kCancelled: return "cancelled";
    case kFailed:    return "failed";
    default:         return "pending";
    }
}

int StateFromString(const std::string& s)
{
    if (s == "active")    return kActive;
    if (s == "done")      return kDone;
    if (s == "declined")  return kDeclined;
    if (s == "cancelled") return kCancelled;
    if (s == "failed")    return kFailed;
    return kPending;
}

std::string TradeDirGbk()
{
    const std::string dir = ResDataPathGbk("trade");
    CreateDirectoryA(dir.c_str(), nullptr);
    return dir;
}

std::string SessionPath(const std::string& sid)
{
    return TradeDirGbk() + "\\" + sid;
}

std::string MetaPath(const std::string& sid)
{
    return SessionPath(sid) + "\\meta.ini";
}

std::string OfferPath(const std::string& sid, long long rid)
{
    char buf[64];
    _snprintf(buf, sizeof(buf), "offer_%lld.ini", rid);
    buf[sizeof(buf) - 1] = 0;
    return SessionPath(sid) + "\\" + buf;
}

bool ReadTextFile(const std::string& path, std::string* out)
{
    std::ifstream in(path.c_str(), std::ios::binary);
    if (!in) return false;
    std::ostringstream oss;
    oss << in.rdbuf();
    *out = oss.str();
    return true;
}

bool WriteTextFileAtomic(const std::string& path, const std::string& body)
{
    const std::string tmp = path + ".tmp";
    {
        std::FILE* f = std::fopen(tmp.c_str(), "wb");
        if (!f) return false;
        std::fwrite(body.data(), 1, body.size(), f);
        std::fclose(f);
    }
    if (!MoveFileExA(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING))
    {
        DeleteFileA(tmp.c_str());
        return false;
    }
    return true;
}

std::map<std::string, std::string> ParseIni(const std::string& body)
{
    std::map<std::string, std::string> kv;
    std::istringstream in(body);
    std::string line;
    while (std::getline(in, line))
    {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        const size_t p = line.find('=');
        if (p == std::string::npos) continue;
        kv[line.substr(0, p)] = line.substr(p + 1);
    }
    return kv;
}

std::string Kv(const std::map<std::string, std::string>& kv, const char* k,
               const std::string& def = std::string())
{
    auto it = kv.find(k);
    return it == kv.end() ? def : it->second;
}

long long KvNum(const std::map<std::string, std::string>& kv, const char* k)
{
    return std::atoll(Kv(kv, k, "0").c_str());
}

bool WriteMeta(const PlayerTrade::Session& s)
{
    std::ostringstream oss;
    oss << "from=" << s.fromRid << "\n";
    oss << "to=" << s.toRid << "\n";
    oss << "fromname=" << s.fromName << "\n";
    oss << "toname=" << s.toName << "\n";
    oss << "fromlevel=" << s.fromLevel << "\n";
    oss << "tolevel=" << s.toLevel << "\n";
    oss << "state=" << StateToString(s.state) << "\n";
    oss << "reason=" << s.reason << "\n";
    return WriteTextFileAtomic(MetaPath(s.id), oss.str());
}

bool LoadMeta(const std::string& sid, PlayerTrade::Session* out)
{
    std::string body;
    if (!ReadTextFile(MetaPath(sid), &body)) return false;
    const auto kv = ParseIni(body);
    out->id         = sid;
    out->fromRid    = KvNum(kv, "from");
    out->toRid      = KvNum(kv, "to");
    out->fromName   = Kv(kv, "fromname");
    out->toName     = Kv(kv, "toname");
    out->fromLevel  = (int)KvNum(kv, "fromlevel");
    out->toLevel    = (int)KvNum(kv, "tolevel");
    out->state      = StateFromString(Kv(kv, "state", "pending"));
    out->reason     = Kv(kv, "reason");
    out->host       = (out->fromRid == g_local.rid);
    return true;
}

std::string OfferSignature(const PlayerTrade::PeerOffer& o)
{
    std::ostringstream oss;
    oss << o.silver << '|' << (int)o.locked << '|' << (int)o.confirmed << '|';
    for (const auto& it : o.items)
        oss << it.itemId << ':' << it.count << ':' << it.name << ';';
    return oss.str();
}

bool LoadOffer(const std::string& sid, long long rid, PlayerTrade::PeerOffer* out)
{
    *out = PlayerTrade::PeerOffer();
    std::string body;
    if (!ReadTextFile(OfferPath(sid, rid), &body)) return false;

    std::istringstream in(body);
    std::string line;
    while (std::getline(in, line))
    {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        if (line.compare(0, 7, "silver=") == 0)
        {
            out->silver = std::atoll(line.c_str() + 7);
            continue;
        }
        if (line.compare(0, 7, "locked=") == 0)
        {
            out->locked = (line[7] == '1');
            continue;
        }
        if (line.compare(0, 10, "confirmed=") == 0)
        {
            out->confirmed = (line[10] == '1');
            continue;
        }
        if (line.compare(0, 5, "item\t") == 0)
        {
            std::vector<std::string> f;
            std::istringstream ls(line);
            std::string tok;
            while (std::getline(ls, tok, '\t')) f.push_back(tok);
            if (f.size() >= 4)
            {
                PlayerTrade::OfferItem it;
                it.itemId = std::atoi(f[1].c_str());
                it.count  = std::atoi(f[2].c_str());
                it.name   = f[3];
                if (it.count > 0) out->items.push_back(it);
            }
        }
    }
    return true;
}

bool WriteOffer(const std::string& sid, long long rid, long long silver,
                bool locked, bool confirmed, const std::vector<PlayerTrade::OfferItem>& items)
{
    std::ostringstream oss;
    oss << "silver=" << silver << "\n";
    oss << "locked=" << (locked ? 1 : 0) << "\n";
    oss << "confirmed=" << (confirmed ? 1 : 0) << "\n";
    for (const auto& it : items)
        oss << "item\t" << it.itemId << "\t" << it.count << "\t" << it.name << "\n";
    return WriteTextFileAtomic(OfferPath(sid, rid), oss.str());
}

bool IsBagPos(int pos)
{
    return pos > 0 && (pos & ItemStore::kEquipFlag) == 0 &&
           (pos & 512) == 0 && (pos & 1024) == 0;
}

struct BagRow
{
    std::string nid;
    std::string name;
    int count = 0;
    int pos   = 0;
};

bool LoadRows(SQLiteDB& db, long long rid, std::vector<BagRow>* out)
{
    out->clear();
    SQLiteDB::Rows rows;
    if (!db.Query("SELECT nid, 名称, 数量, 位置 FROM \"物品\" WHERE rid = ?",
                  { (int64_t)rid }, rows))
        return false;
    for (const auto& r : rows)
    {
        BagRow b;
        b.nid   = RowStr(r, "nid");
        b.name  = RowStr(r, "名称");
        b.count = (int)RowNum(r, "数量");
        b.pos   = (int)RowNum(r, "位置");
        out->push_back(b);
    }
    return true;
}

// 按名字从背包里扣（只动 1..max 的普通背包行）
bool RemoveItems(SQLiteDB& db, std::vector<BagRow>& rows,
                 const std::vector<PlayerTrade::OfferItem>& items, std::string* err)
{
    for (const auto& it : items)
    {
        int remain = it.count;
        for (auto& row : rows)
        {
            if (remain <= 0) break;
            if (!IsBagPos(row.pos) || row.name != it.name || row.count <= 0) continue;

            if (row.count >= remain)
            {
                const int left = row.count - remain;
                if (left == 0)
                {
                    if (!db.Execute("DELETE FROM \"物品\" WHERE nid = ?", { row.nid }))
                    {
                        if (err) *err = "扣除物品失败";
                        return false;
                    }
                }
                else if (!db.Execute("UPDATE \"物品\" SET 数量 = ? WHERE nid = ?",
                                     { (int64_t)left, row.nid }))
                {
                    if (err) *err = "扣除物品失败";
                    return false;
                }
                row.count = left;
                remain = 0;
            }
            else
            {
                if (!db.Execute("DELETE FROM \"物品\" WHERE nid = ?", { row.nid }))
                {
                    if (err) *err = "扣除物品失败";
                    return false;
                }
                remain -= row.count;
                row.count = 0;
            }
        }
        if (remain > 0)
        {
            if (err) *err = std::string("背包里没有足够的「") + it.name + "」";
            return false;
        }
    }
    return true;
}

// 入库（同 lua 物品_添加：先并同类叠放，再找空位）；事务内直接写 SQL，不走新连接
bool AddItems(SQLiteDB& db, std::vector<BagRow>& rows, long long rid, int maxSlots,
              const std::vector<PlayerTrade::OfferItem>& items, std::string* err)
{
    const long long now = (long long)std::time(nullptr);

    for (const auto& it : items)
    {
        const ItemDef* def = ItemByName(it.name.c_str());
        const int stack = (def && def->stack > 0) ? def->stack : 1;

        int remain = it.count;

        // ① 并到已有同类行
        for (auto& row : rows)
        {
            if (remain <= 0) break;
            if (!IsBagPos(row.pos) || row.name != it.name || row.count <= 0) continue;
            if (row.count >= stack) continue;

            const int put = std::min(stack - row.count, remain);
            const int next = row.count + put;
            if (!db.Execute("UPDATE \"物品\" SET 数量 = ? WHERE nid = ?",
                            { (int64_t)next, row.nid }))
            {
                if (err) *err = "写入物品数量失败";
                return false;
            }
            row.count = next;
            remain -= put;
        }

        // ② 找空位新插入
        while (remain > 0)
        {
            std::set<int> used;
            for (const auto& row : rows)
                if (IsBagPos(row.pos)) used.insert(row.pos);

            int slot = 1;
            while (slot <= maxSlots && used.count(slot)) ++slot;
            if (slot > maxSlots)
            {
                if (err) *err = std::string("「") + it.name + "」放不下：对方背包空间不足";
                return false;
            }

            const int put = std::min(stack, remain);
            const std::string nid = ItemStore::NewNid();

            LuaValue data = LuaValue::Tab();
            data.Set(U("名称"), LuaValue::Str(it.name));
            if (stack > 1) data.Set(U("叠加"), LuaValue::Num(stack));
            mp::Packer packer;
            data.PackTo(packer);

            SQLiteDB::Params ins;
            ins.push_back(nid);
            ins.push_back((int64_t)rid);
            ins.push_back(it.name);
            ins.push_back((int64_t)put);
            ins.push_back(now);
            ins.push_back((int64_t)0);
            ins.push_back((int64_t)slot);
            ins.push_back(SQLiteDB::Blob(packer.buf.begin(), packer.buf.end()));
            if (!db.Execute("INSERT INTO \"物品\"(nid, rid, 名称, 数量, 获得时间, 丢弃时间, 位置, 数据) "
                            "VALUES(?,?,?,?,?,?,?,?)", ins))
            {
                if (err) *err = "写入物品表失败";
                return false;
            }

            BagRow nr;
            nr.nid = nid; nr.name = it.name; nr.count = put; nr.pos = slot;
            rows.push_back(nr);
            remain -= put;
        }
    }
    return true;
}

bool GetSilver(SQLiteDB& db, long long rid, long long* out)
{
    SQLiteDB::Row row;
    bool found = false;
    if (!db.QueryOne("SELECT 银子 FROM \"角色\" WHERE id = ?", { (int64_t)rid }, row, found))
        return false;
    if (!found) return false;
    auto it = row.find(U("银子"));
    *out = (it == row.end()) ? 0 : SQLiteDB::ToInt64(it->second);
    return true;
}

bool TakeSilver(SQLiteDB& db, long long rid, long long amount)
{
    if (amount <= 0) return true;
    if (!db.Execute("UPDATE \"角色\" SET 银子 = 银子 - ? WHERE id = ? AND 银子 >= ?",
                    { (int64_t)amount, (int64_t)rid, (int64_t)amount }))
        return false;
    if (db.Changes() > 0) MoneySignal::Touch();
    return db.Changes() > 0;
}

bool GiveSilver(SQLiteDB& db, long long rid, long long amount)
{
    if (amount <= 0) return true;
    if (!db.Execute("UPDATE \"角色\" SET 银子 = 银子 + ? WHERE id = ?",
                    { (int64_t)amount, (int64_t)rid }))
        return false;
    if (db.Changes() > 0) MoneySignal::Touch();
    return db.Changes() > 0;
}

bool BothReady(const PlayerTrade::Session& s,
               PlayerTrade::PeerOffer* a, PlayerTrade::PeerOffer* b)
{
    if (!LoadOffer(s.id, s.fromRid, a)) return false;
    if (!LoadOffer(s.id, s.toRid, b)) return false;
    return a->locked && a->confirmed && b->locked && b->confirmed;
}

// 发起方执行结算：校验 → 单事务双向改库 → meta 标记 done/failed
bool ExecSettle(const PlayerTrade::Session& s)
{
    PlayerTrade::PeerOffer a, b;
    if (!BothReady(s, &a, &b)) return true;       // 还没双方确认，等下一次轮询

    std::string reason;
    {
        // 只允许执行一次（两个进程都可能轮询，锁文件 CREATE_NEW 是原子的）
        const std::string lockPath = SessionPath(s.id) + "\\settled.lock";
        HANDLE h = CreateFileA(lockPath.c_str(), GENERIC_WRITE, 0, nullptr,
                               CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return true;
        CloseHandle(h);
    }

    // 背包格数要在事务外算（ItemStore 内部会另开连接）
    const int maxA = ItemStore::BagMaxSlotsForRole(s.fromRid);
    const int maxB = ItemStore::BagMaxSlotsForRole(s.toRid);

    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        reason = "存档库打不开";
    }
    else
    {
        std::vector<BagRow> rowsA, rowsB;
        if (!LoadRows(db, s.fromRid, &rowsA) || !LoadRows(db, s.toRid, &rowsB))
        {
            reason = "读取背包失败";
        }
        else if (!db.BeginImmediate())
        {
            reason = "存档库正忙，请稍后再试";
        }
        else
        {
            long long silverA = 0, silverB = 0;
            if (!GetSilver(db, s.fromRid, &silverA) || !GetSilver(db, s.toRid, &silverB))
            {
                reason = "读取银子失败";
            }
            else if (a.silver > silverA)
            {
                reason = std::string("「") + s.fromName + "」银子不够";
            }
            else if (b.silver > silverB)
            {
                reason = std::string("「") + s.toName + "」银子不够";
            }
            else
            {
                std::string err;
                // 先各自扣掉要给出的物品，再各自收对方的（避免同格冲突）
                if (!RemoveItems(db, rowsA, a.items, &err))
                    reason = err;
                else if (!RemoveItems(db, rowsB, b.items, &err))
                    reason = err;
                else if (!AddItems(db, rowsB, s.toRid, maxB, a.items, &err))
                    reason = err;
                else if (!AddItems(db, rowsA, s.fromRid, maxA, b.items, &err))
                    reason = err;
                else if (!TakeSilver(db, s.fromRid, a.silver))
                    reason = std::string("「") + s.fromName + "」银子不够";
                else if (!TakeSilver(db, s.toRid, b.silver))
                    reason = std::string("「") + s.toName + "」银子不够";
                else if (!GiveSilver(db, s.toRid, a.silver) || !GiveSilver(db, s.fromRid, b.silver))
                    reason = "银子写入失败";
            }

            if (reason.empty())
            {
                if (!db.Commit())
                    reason = "提交事务失败";
            }
            else
            {
                db.Rollback();
            }
        }
        db.Close();
    }

    PlayerTrade::Session done = s;
    if (reason.empty())
    {
        done.state = kDone;
        done.reason = "ok";
    }
    else
    {
        done.state = kFailed;
        done.reason = reason;
    }
    WriteMeta(done);

    if (reason.empty())
        Log("[TRADE] 结算成功 %lld(%s) <-> %lld(%s)：银子 %lld/%lld，物品 %d/%d 件\n",
            s.fromRid, s.fromName.c_str(), s.toRid, s.toName.c_str(),
            a.silver, b.silver, (int)a.items.size(), (int)b.items.size());
    else
        Log("[TRADE] 结算失败：%s\n", reason.c_str());
    return reason.empty();
}

} // namespace

namespace PlayerTrade
{

void SetLocal(const LocalRole& me)
{
    g_local = me;
}

void ClearLocal()
{
    g_local = LocalRole();
    g_sid.clear();
    g_host = false;
    g_acceptedNotified = false;
    g_peerSig.clear();
}

bool HasLocal()
{
    return g_local.rid > 0;
}

long long LocalRid()
{
    return g_local.rid;
}

bool InSession()
{
    return !g_sid.empty();
}

void CurrentSession(Session* out)
{
    if (!out) return;
    if (g_sid.empty() || !LoadMeta(g_sid, out))
            *out = Session();
}

const char* StateName(int state)
{
    switch (state)
    {
    case 0: return "pending";
    case 1: return "active";
    case 2: return "done";
    case 3: return "declined";
    case 4: return "cancelled";
    case 5: return "failed";
    default: return "pending";
    }
}

std::string LastError()
{
    return g_lastError;
}

bool FindRoleInfo(long long rid, std::string* name, int* level, long long* silver)
{
    if (rid <= 0) return false;
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str(), true)) return false;
    SQLiteDB::Row row;
    bool found = false;
    if (!db.QueryOne("SELECT 名称, 等级, 银子 FROM \"角色\" WHERE id = ?",
                     { (int64_t)rid }, row, found) || !found)
        return false;
    if (name)   *name   = RowStr(row, "名称");
    if (level)  *level  = (int)RowNum(row, "等级");
    if (silver) *silver = RowNum(row, "银子");
    return true;
}

bool IsRoleOnline(long long rid)
{
    if (rid <= 0) return false;
    NetAvatar peers[24];
    const int n = PlayerWorld::Peers(peers, 24);
    for (int i = 0; i < n; ++i)
        if (peers[i].roleId == rid) return true;
    return false;
}

bool Request(long long targetRid, const std::string& targetName, int targetLevel,
             std::string* err)
{
    if (g_local.rid <= 0)          { if (err) *err = "角色未就绪"; return false; }
    if (targetRid <= 0)            { if (err) *err = "对方角色不存在"; return false; }
    if (targetRid == g_local.rid)  { if (err) *err = "不能和自己交易"; return false; }
    if (!g_sid.empty())            { if (err) *err = "你已经在交易中"; return false; }
    if (!IsRoleOnline(targetRid))  { if (err) *err = "对方不在线（没有开客户端）"; return false; }

    char sid[96];
    _snprintf(sid, sizeof(sid), "%lld_%lld_%llu", g_local.rid, targetRid,
              (unsigned long long)GetTickCount64());
    sid[sizeof(sid) - 1] = 0;

    if (!CreateDirectoryA(SessionPath(sid).c_str(), nullptr))
    {
        if (err) *err = "创建交易会话失败";
        return false;
    }

    Session s;
    s.id        = sid;
    s.fromRid   = g_local.rid;
    s.toRid     = targetRid;
    s.fromName  = g_local.name;
    s.toName    = targetName;
    s.fromLevel = g_local.level;
    s.toLevel   = targetLevel;
    s.state     = kPending;
    s.host      = true;
    if (!WriteMeta(s))
    {
        if (err) *err = "创建交易会话失败";
        return false;
    }
    WriteOffer(sid, g_local.rid, 0, false, false, std::vector<PlayerTrade::OfferItem>());

    g_sid = sid;
    g_host = true;
    g_acceptedNotified = false;
    g_peerSig.clear();
    Log("[TRADE] 发起交易 → %lld(%s) 会话=%s\n", targetRid, targetName.c_str(), sid);
    return true;
}

bool Decline(const std::string& sid)
{
    Session s;
    if (!LoadMeta(sid, &s)) return false;
    if (s.state != kPending) return false;
    s.state = kDeclined;
    s.reason = "对方拒绝交易";
    WriteMeta(s);
    g_prompted.insert(sid);
    Log("[TRADE] 拒绝交易 会话=%s\n", sid.c_str());
    return true;
}

bool Accept(const std::string& sid, std::string* err)
{
    if (g_local.rid <= 0) { if (err) *err = "角色未就绪"; return false; }
    Session s;
    if (!LoadMeta(sid, &s) || s.toRid != g_local.rid)
    {
        if (err) *err = "交易会话不存在";
        return false;
    }
    if (s.state != kPending)
    {
        if (err) *err = "交易已经被取消";
        return false;
    }
    s.state = kActive;
    s.reason.clear();
    if (!WriteMeta(s))
    {
        if (err) *err = "接受交易失败";
        return false;
    }

    g_sid = sid;
    g_host = false;
    g_acceptedNotified = true;
    g_peerSig.clear();
    WriteOffer(sid, g_local.rid, 0, false, false, std::vector<PlayerTrade::OfferItem>());
    Log("[TRADE] 接受交易 会话=%s 对方=%lld(%s)\n", sid.c_str(), s.fromRid, s.fromName.c_str());
    return true;
}

bool Cancel(const std::string& reason)
{
    if (g_sid.empty()) return false;
    Session s;
    if (LoadMeta(g_sid, &s) && (s.state == kPending || s.state == kActive))
    {
        s.state = kCancelled;
        s.reason = reason.empty() ? "交易已取消" : reason;
        WriteMeta(s);
    }
    g_sid.clear();
    g_host = false;
    g_acceptedNotified = false;
    g_peerSig.clear();
    return true;
}

bool PublishOffer(long long silver, const std::vector<OfferItem>& items,
                  bool locked, std::string* err)
{
    if (g_sid.empty()) { if (err) *err = "不在交易中"; return false; }
    if (silver < 0)    { if (err) *err = "银两数量不合法"; return false; }

    PeerOffer old;
    if (LoadOffer(g_sid, g_local.rid, &old) && old.locked)
    {
        if (err) *err = "已经确认，不能再改";
        return false;
    }
    if (!WriteOffer(g_sid, g_local.rid, silver, locked, false, items))
    {
        if (err) *err = "写入交易报价失败";
        return false;
    }
    return true;
}

bool ConfirmSettle(std::string* err)
{
    if (g_sid.empty()) { if (err) *err = "不在交易中"; return false; }
    PeerOffer mine;
    if (!LoadOffer(g_sid, g_local.rid, &mine))
    {
        if (err) *err = "读取我方报价失败";
        return false;
    }
    if (!mine.locked)
    {
        if (err) *err = "请先点「确认」锁定物品和银两";
        return false;
    }
    if (!WriteOffer(g_sid, g_local.rid, mine.silver, true, true, mine.items))
    {
        if (err) *err = "写入确认状态失败";
        return false;
    }
    return true;
}

bool ReadPeerOffer(PeerOffer* out)
{
    if (!out) return false;
    if (g_sid.empty()) { *out = PeerOffer(); return false; }
    Session s;
    if (!LoadMeta(g_sid, &s)) return false;
    const long long other = (s.fromRid == g_local.rid) ? s.toRid : s.fromRid;
    return LoadOffer(g_sid, other, out);
}

bool ReadMyOffer(PeerOffer* out)
{
    if (!out) return false;
    if (g_sid.empty()) { *out = PeerOffer(); return false; }
    return LoadOffer(g_sid, g_local.rid, out);
}

// 清理已经结束且超过 60 秒的会话目录（成功/失败/取消/拒绝），
// 避免 data\trade 越积越多；双方都有 60 秒时间读到最终状态。
static void PurgeTerminalSessions()
{
    static unsigned long long lastPurge = 0;
    const unsigned long long now = GetTickCount64();
    if (now - lastPurge < 15000) return;
    lastPurge = now;

    const std::string dir = TradeDirGbk();
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((dir + "\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do
    {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) continue;
        if (fd.cFileName[0] == '.') continue;

        Session s;
        if (!LoadMeta(fd.cFileName, &s)) continue;
        if (!(s.state == kDone || s.state == kFailed ||
              s.state == kCancelled || s.state == kDeclined)) continue;

        WIN32_FILE_ATTRIBUTE_DATA fad;
        if (!GetFileAttributesExA(MetaPath(s.id).c_str(), GetFileExInfoStandard, &fad)) continue;
        FILETIME nowFt;
        GetSystemTimeAsFileTime(&nowFt);
        ULARGE_INTEGER fa, fb;
        fa.LowPart  = fad.ftLastWriteTime.dwLowDateTime;
        fa.HighPart = fad.ftLastWriteTime.dwHighDateTime;
        fb.LowPart  = nowFt.dwLowDateTime;
        fb.HighPart = nowFt.dwHighDateTime;
        if (fb.QuadPart - fa.QuadPart < 600000000ULL) continue; // < 60s

        WIN32_FIND_DATAA f2;
        HANDLE h2 = FindFirstFileA((SessionPath(s.id) + "\\*").c_str(), &f2);
        if (h2 != INVALID_HANDLE_VALUE)
        {
            do
            {
                if (f2.cFileName[0] == '.') continue;
                if (f2.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
                DeleteFileA((SessionPath(s.id) + "\\" + f2.cFileName).c_str());
            } while (FindNextFileA(h2, &f2));
            FindClose(h2);
        }
        RemoveDirectoryA(SessionPath(s.id).c_str());
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}

std::vector<Event> Poll()
{
    std::vector<Event> evs;
    if (g_local.rid <= 0) return evs;

    static unsigned long long lastPoll = 0;
    const unsigned long long now = GetTickCount64();
    if (now - lastPoll < 120) return evs;
    lastPoll = now;

    // ---- 没在交易：找别人发给我、还没处理的请求 ----
    if (g_sid.empty())
    {
        PurgeTerminalSessions();
        const std::string dir = TradeDirGbk();
        WIN32_FIND_DATAA fd;
        HANDLE h = FindFirstFileA((dir + "\\*").c_str(), &fd);
        if (h != INVALID_HANDLE_VALUE)
        {
            std::string bestSid;
            Session best;
            do
            {
                if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) continue;
                if (fd.cFileName[0] == '.') continue;

                Session s;
                if (!LoadMeta(fd.cFileName, &s)) continue;
                if (s.toRid != g_local.rid || s.state != kPending) continue;
                if (g_prompted.count(s.id)) continue;

                // 请求挂了 120 秒还没人处理：自动拒绝，不把会话永远留在那
                WIN32_FILE_ATTRIBUTE_DATA fad;
                if (GetFileAttributesExA((SessionPath(s.id) + "\\meta.ini").c_str(),
                                         GetFileExInfoStandard, &fad))
                {
                    FILETIME nowFt;
                    GetSystemTimeAsFileTime(&nowFt);
                    ULARGE_INTEGER fa, fb;
                    fa.LowPart  = fad.ftCreationTime.dwLowDateTime;
                    fa.HighPart = fad.ftCreationTime.dwHighDateTime;
                    fb.LowPart  = nowFt.dwLowDateTime;
                    fb.HighPart = nowFt.dwHighDateTime;
                    const unsigned long long ageSec = (fb.QuadPart - fa.QuadPart) / 10000000ULL;
                    if (ageSec > 120)
                    {
                        Session dead = s;
                        dead.state  = kDeclined;
                        dead.reason = "对方超时未响应";
                        WriteMeta(dead);
                        g_prompted.insert(s.id);
                        continue;
                    }
                }

                if (bestSid.empty() || s.id > bestSid)
                {
                    bestSid = s.id;
                    best = s;
                }
            } while (FindNextFileA(h, &fd));
            FindClose(h);

            if (!bestSid.empty())
            {
                Event e;
                e.type = EventType::Incoming;
                e.session = best;
                e.text = std::string("#G【交易】") + best.fromName + " 请求与你交易。";
                g_prompted.insert(bestSid);
                evs.push_back(e);
            }
        }
        return evs;
    }

    // ---- 在交易中：读 meta / 对方报价 ----
    Session s;
    if (!LoadMeta(g_sid, &s))
    {
        g_sid.clear();
        return evs;
    }
    s.host = g_host;

    if (s.state == kActive)
    {
        // 对方掉线（客户端被关掉/崩溃）：别把窗口和会话永远挂在这里
        const long long peerRid = (s.fromRid == g_local.rid) ? s.toRid : s.fromRid;
        static std::string offlineSid;
        static unsigned long long offlineSince = 0;
        if (!IsRoleOnline(peerRid))
        {
            if (offlineSid != s.id) { offlineSid = s.id; offlineSince = now; }
            else if (offlineSince > 0 && now - offlineSince > 8000)
            {
                Session dead = s;
                dead.state  = kCancelled;
                dead.reason = "对方已离线，交易取消";
                WriteMeta(dead);
                offlineSid.clear();
                offlineSince = 0;
            }
        }
        else { offlineSid.clear(); offlineSince = 0; }

        if (!g_acceptedNotified)
        {
            g_acceptedNotified = true;
            Event e;
            e.type = EventType::Accepted;
            e.session = s;
            evs.push_back(e);
        }

        PeerOffer po;
        if (LoadOffer(g_sid, (s.fromRid == g_local.rid) ? s.toRid : s.fromRid, &po))
        {
            const std::string sig = OfferSignature(po);
            if (sig != g_peerSig)
            {
                g_peerSig = sig;
                Event e;
                e.type = EventType::Peer;
                e.session = s;
                evs.push_back(e);
            }
        }

        if (g_host && s.state == kActive)
        {
            PlayerTrade::PeerOffer a, b;
            if (BothReady(s, &a, &b))
                ExecSettle(s);
        }
        return evs;
    }

    if (s.state == kDone || s.state == kFailed ||
        s.state == kCancelled || s.state == kDeclined)
    {
        Event e;
        e.session = s;
        if (s.state == kDone)      { e.type = EventType::Done;      e.text = "#G【交易】交易成功！"; }
        if (s.state == kFailed)    { e.type = EventType::Failed;    e.text = "#R【交易】交易失败：" + s.reason; }
        if (s.state == kCancelled) { e.type = EventType::Cancelled; e.text = "#Y【交易】" + s.reason; }
        if (s.state == kDeclined)  { e.type = EventType::Declined;  e.text = "#Y【交易】" + s.reason; }
        evs.push_back(e);
        g_sid.clear();
        g_host = false;
        g_acceptedNotified = false;
        g_peerSig.clear();
    }
    return evs;
}

} // namespace PlayerTrade
