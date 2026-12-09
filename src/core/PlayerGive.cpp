// ============================================================================
//  PlayerGive.cpp -- 单机「玩家之间给予」（多开进程互通，见 PlayerGive.h）
//
//  数据通路：共享存档库 data\game.db（物品/银子）+ data\give_inbox 收件箱文件
//  为什么用文件通知而不是 SQL 通知表：两个进程共用同一个 SQLite 文件，
//  每写一次库都是一次加锁/解锁；用文件投递可以把「历史通知」的写入挪到库外，
//  也方便人肉排查（用记事本直接看收件箱里到底投了什么）。
// ============================================================================

#include "core/PlayerGive.h"

#include "core/DatabaseInit.hpp"
#include "core/ItemStore.hpp"
#include "core/MoneySignal.hpp"
#include "core/SQLiteDB.h"
#include "core/utils.hpp"

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace
{
std::string g_lastError;

std::string ToStrOf(const SQLiteDB::Row& r, const char* k)
{
    auto it = r.find(U(k));
    return it == r.end() ? std::string() : SQLiteDB::ToString(it->second);
}
long long ToInt64Of(const SQLiteDB::Row& r, const char* k)
{
    auto it = r.find(U(k));
    return it == r.end() ? 0 : SQLiteDB::ToInt64(it->second);
}

// 收件箱目录：<data>\give_inbox（GBK 路径，Win32 文件 API 用）
std::string InboxDirGbk()
{
    std::string dir = ResDataPathGbk("give_inbox");
    return dir;
}

std::string InboxDirUtf8()
{
    return ResDataPath("give_inbox");
}

void EnsureDir()
{
    const std::string dir = InboxDirGbk();
    CreateDirectoryA(dir.c_str(), nullptr);
}

// 文件名：to_<rid>_<时间戳>_<序号>.txt（ASCII，安全）
std::string MsgFileName(long long rid)
{
    static unsigned int seq = 0;
    unsigned long long tick = (unsigned long long)GetTickCount64();
    char buf[64];
    _snprintf(buf, sizeof(buf), "to_%lld_%llu_%u.txt", rid, tick, ++seq);
    buf[sizeof(buf) - 1] = 0;
    return std::string(buf);
}

bool WriteMsgFile(long long toRid, const std::string& body)
{
    EnsureDir();
    const std::string dir = InboxDirGbk();
    const std::string name = MsgFileName(toRid);
    const std::string tmp = dir + "\\" + name + ".tmp";
    const std::string dst = dir + "\\" + name;

    {   // 先写临时文件再改名：读取方永远看不到写了一半的内容
        std::FILE* f = std::fopen(tmp.c_str(), "wb");
        if (!f) return false;
        std::fwrite(body.data(), 1, body.size(), f);
        std::fclose(f);
    }
    if (!MoveFileExA(tmp.c_str(), dst.c_str(), MOVEFILE_REPLACE_EXISTING))
    {
        DeleteFileA(tmp.c_str());
        return false;
    }
    return true;
}

// 扣一条物品行（按 nid），数量不够就按行拆
bool TakeFromBagRows(SQLiteDB& db, const std::string& name, int qty, std::string* err)
{
    SQLiteDB::Rows rows;
    if (!db.Query("SELECT nid, 名称, 数量, 位置 FROM \"物品\" WHERE 名称 = ? ORDER BY 位置",
                  { name }, rows))
    {
        if (err) *err = "读取背包失败";
        return false;
    }
    int remain = qty;
    for (const auto& r : rows)
    {
        if (remain <= 0) break;
        const std::string nid = ToStrOf(r, "nid");
        const int cnt = (int)ToInt64Of(r, "数量");
        if (cnt <= 0) continue;
        if (cnt >= remain)
        {
            if (cnt == remain) db.Execute("DELETE FROM \"物品\" WHERE nid = ?", { nid });
            else db.Execute("UPDATE \"物品\" SET 数量 = 数量 - ? WHERE nid = ?",
                            { (int64_t)remain, nid });
            remain = 0;
        }
        else
        {
            db.Execute("DELETE FROM \"物品\" WHERE nid = ?", { nid });
            remain -= cnt;
        }
    }
    if (remain > 0)
    {
        if (err) *err = "背包里没有这么多该物品";
        return false;
    }
    return true;
}
} // namespace

namespace PlayerGive
{

std::vector<RoleBrief> ListRoles(long long excludeRid)
{
    std::vector<RoleBrief> out;
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str(), true)) return out;

    SQLiteDB::Rows rows;
    if (!db.Query("SELECT id, 名称, 等级 FROM \"角色\" ORDER BY id", {}, rows)) return out;
    for (const auto& r : rows)
    {
        const long long rid = ToInt64Of(r, "id");
        if (rid <= 0 || rid == excludeRid) continue;
        RoleBrief b;
        b.rid = rid;
        b.name = ToStrOf(r, "名称");
        b.level = (int)ToInt64Of(r, "等级");
        out.push_back(b);
    }
    return out;
}

long long FindRole(const std::string& utf8Name, long long excludeRid)
{
    if (utf8Name.empty()) return 0;
    const auto all = ListRoles(excludeRid);
    for (const auto& b : all)
        if (b.name == utf8Name) return b.rid;
    return 0;
}

std::string TransferItem(long long fromRid, const std::string& fromName,
                         long long toRid, const std::string& toName,
                         const std::string& itemName, int qty)
{
    if (fromRid <= 0) return "角色未就绪";
    if (toRid <= 0) return "目标角色不存在";
    if (toRid == fromRid) return "不能给自己东西";
    if (itemName.empty()) return "没有选中物品";
    if (qty <= 0) return "数量不合法";

    // ① 目标背包还有空位吗（叠到同类行也算有空位）
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        g_lastError = db.LastError();
        return "存档库打不开";
    }

    {
        SQLiteDB::Rows rows;
        db.Query("SELECT nid, 名称, 数量, 位置 FROM \"物品\" WHERE rid = ?", { (int64_t)toRid }, rows);
        bool hasSlot = false;
        std::map<int, bool> used;
        for (const auto& r : rows)
        {
            const long long pos = ToInt64Of(r, "位置");
            if (pos > 0 && pos < 256) used[(int)pos] = true;
            if (ToStrOf(r, "名称") == itemName) hasSlot = true;   // 同类可叠
        }
        if (!hasSlot)
        {
            const int maxSlots = ItemStore::BagMaxSlotsForRole(toRid);
            for (int i = 1; i <= maxSlots; ++i)
                if (!used[i]) { hasSlot = true; break; }
        }
        if (!hasSlot)
        {
            db.Close();
            return std::string("对方（") + toName + "）背包已满";
        }
    }

    // ② 先从自己背包扣（扣不掉就什么都不做，避免凭空多出一份）
    std::string err;
    if (!TakeFromBagRows(db, itemName, qty, &err))
    {
        db.Close();
        return err;
    }

    // ③ 加到对方背包（ItemStore 内部自己开连接，这里先关掉自己的）
    db.Close();
    const std::string addErr = ItemStore::AddNamed(toRid, itemName, qty);
    if (!addErr.empty())
    {
        // 加失败 → 把刚扣的还给自己（尽力而为，不弹窗打扰）
        ItemStore::AddNamed(fromRid, itemName, qty);
        return std::string("对方背包写入失败：") + addErr;
    }

    // ④ 投递收件箱通知（对方进程靠它刷背包 + 聊天栏提示）
    {
        std::ostringstream oss;
        oss << "item\t" << itemName << "\t" << qty << "\t" << fromName << "\n";
        WriteMsgFile(toRid, oss.str());
    }
    Log("[GIVE] 物品 %s x%d：%lld(%s) → %lld(%s)（跨进程投递）\n",
        itemName.c_str(), qty, fromRid, fromName.c_str(), toRid, toName.c_str());
    return std::string();
}

std::string TransferSilver(long long fromRid, const std::string& fromName,
                           long long toRid, const std::string& toName,
                           long long silver)
{
    if (fromRid <= 0) return "角色未就绪";
    if (toRid <= 0) return "目标角色不存在";
    if (toRid == fromRid) return "不能给自己东西";
    if (silver <= 0) return "银子数量不合法";

    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        g_lastError = db.LastError();
        return "存档库打不开";
    }
    if (!db.Execute("UPDATE \"角色\" SET 银子 = 银子 - ? WHERE id = ? AND 银子 >= ?",
                    { (int64_t)silver, (int64_t)fromRid, (int64_t)silver }))
    {
        db.Close();
        return "你的银子不够";
    }
    if (!db.Execute("UPDATE \"角色\" SET 银子 = 银子 + ? WHERE id = ?",
                    { (int64_t)silver, (int64_t)toRid }))
    {
        // 对方写失败 → 退回自己的银子
        db.Execute("UPDATE \"角色\" SET 银子 = 银子 + ? WHERE id = ?",
                   { (int64_t)silver, (int64_t)fromRid });
        db.Close();
        return "对方银子写入失败";
    }
    db.Close();
    MoneySignal::Touch();   // 给予银子成功 → 双方背包金额都重读

    {
        std::ostringstream oss;
        oss << "silver\t" << silver << "\t" << fromName << "\n";
        WriteMsgFile(toRid, oss.str());
    }
    Log("[GIVE] 银子 %lld：%lld(%s) → %lld(%s)（跨进程投递）\n",
        silver, fromRid, fromName.c_str(), toRid, toName.c_str());
    return std::string();
}

std::vector<std::string> PollInbox(long long myRid)
{
    std::vector<std::string> msgs;
    if (myRid <= 0) return msgs;

    static unsigned long long lastTick = 0;
    const unsigned long long now = GetTickCount64();
    if (now - lastTick < 400) return msgs;      // 节流：每 0.4s 扫一次
    lastTick = now;

    const std::string dir = InboxDirGbk();
    const std::string pattern = dir + "\\to_" + std::to_string(myRid) + "_*.txt";

    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pattern.c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return msgs;

    do
    {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        const std::string path = dir + "\\" + fd.cFileName;
        std::string content;
        {
            std::ifstream in(path.c_str(), std::ios::binary);
            if (!in) continue;
            std::ostringstream oss;
            oss << in.rdbuf();
            content = oss.str();
        }
        DeleteFileA(path.c_str());     // 读到就删（一次性投递）

        std::istringstream lines(content);
        std::string line;
        while (std::getline(lines, line))
        {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) continue;
            // item\t名称\t数量\t发送者  /  silver\t数量\t发送者
            std::vector<std::string> f;
            {
                std::istringstream ls(line);
                std::string tok;
                while (std::getline(ls, tok, '\t')) f.push_back(tok);
            }
            if (f.size() >= 4 && f[0] == "item")
            {
                msgs.push_back(std::string("#G【给予】") + f[3] + " 给了你 " + f[1] +
                               " x" + f[2] + "。");
            }
            else if (f.size() >= 3 && f[0] == "silver")
            {
                msgs.push_back(std::string("#G【给予】") + f[2] + " 给了你 " + f[1] + " 两银子。");
            }
        }
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    return msgs;
}

void ClearInbox(long long myRid)
{
    if (myRid <= 0) return;
    const std::string dir = InboxDirGbk();
    const std::string pattern = dir + "\\to_" + std::to_string(myRid) + "_*.txt";
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pattern.c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do
    {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        DeleteFileA((dir + "\\" + fd.cFileName).c_str());
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}

} // namespace PlayerGive
