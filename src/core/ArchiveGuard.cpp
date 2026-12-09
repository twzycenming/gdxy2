#include "core/ArchiveGuard.h"
#include "SQLiteDB.h"
#include "utils.hpp"

#include <windows.h>
#include <wincrypt.h>
#include <bcrypt.h>
#include <restartmanager.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;

// ============================================================================
//  ArchiveGuard.cpp
// ============================================================================

namespace
{

const char* const kProtectedTables[] =
{
    "角色", "账户", "物品", "召唤", "坐骑", "宠物", "技能", "法宝", "帮派", "任务", "好友",
    "_影子"     // 数值保险箱的表级密文（SecretVault），被改也会让摘要对不上
};
const int kProtectedTableCount = (int)(sizeof(kProtectedTables) / sizeof(kProtectedTables[0]));

const char* const kVersionLine = "ver=1";
const int kSchema = 2;      // 2 = 加入 _影子 表（数值保险箱表级密文）

// ---- 运行期状态 ----
bool        g_resign    = false;
bool        g_armed     = false;
bool        g_dirty     = false;
bool        g_lastRecovery = false;
bool        g_lastStrict   = false;   // 本次载入是否走过「整库摘要完全一致」的严格校验
std::vector<uint8_t> g_key;              // 缓存的 32 字节主密钥（写脏标记要用）
bool        g_keyLoaded = false;
uint64_t    g_lastMark  = 0;
uint64_t    g_lastSign  = 0;
std::string g_dbPath;
std::string g_lastErr;

// ---------------------------------------------------------------- 基础工具

uint64_t NowMs()
{
    using namespace std::chrono;
    static const steady_clock::time_point t0 = steady_clock::now();
    return (uint64_t)duration_cast<milliseconds>(steady_clock::now() - t0).count();
}

void Hex(const std::vector<uint8_t>& v, std::string& out)
{
    out.clear();
    out.resize(v.size() * 2);
    for (size_t i = 0; i < v.size(); ++i)
    {
        static const char* d = "0123456789abcdef";
        out[i * 2]     = d[(v[i] >> 4) & 0xF];
        out[i * 2 + 1] = d[v[i] & 0xF];
    }
}

bool ReadFileAll(const std::string& path, std::string& out)
{
    std::ifstream in(path.c_str(), std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return true;
}

bool WriteFileAtomic(const std::string& path, const std::string& data)
{
    // 临时文件名带 pid：多个客户端实例共用一份存档时会同时写 .sig/.dirty，
    //   固定 ".tmp" 会让两个进程叠在同一个文件上，读出来后可能是个半截签名。
    char pid[32];
    std::snprintf(pid, sizeof(pid), ".tmp.%lu", (unsigned long)GetCurrentProcessId());
    const std::string tmp = path + pid;
    {
        std::ofstream o(tmp.c_str(), std::ios::binary | std::ios::trunc);
        if (!o) return false;
        o.write(data.data(), (std::streamsize)data.size());
        if (!o) return false;
    }
    // 原子替换：读的人永远看不到半截文件
    if (!MoveFileExA(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
    {
        DeleteFileA(tmp.c_str());
        return false;
    }
    return true;
}

bool RandomBytes(std::vector<uint8_t>& out, size_t n)
{
    out.assign(n, 0);
    return BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(out.data()), (ULONG)n,
                           BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
}

bool HmacSha256(const std::vector<uint8_t>& key, const std::string& data, std::vector<uint8_t>& out)
{
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE h = nullptr;
    bool ok = false;

    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr,
                                    BCRYPT_ALG_HANDLE_HMAC_FLAG) != 0)
        return false;

    out.assign(32, 0);
    if (BCryptCreateHash(alg, &h, nullptr, 0,
                         (PUCHAR)key.data(), (ULONG)key.size(), 0) == 0)
    {
        if (BCryptHashData(h, (PUCHAR)data.data(), (ULONG)data.size(), 0) == 0 &&
            BCryptFinishHash(h, out.data(), 32, 0) == 0)
            ok = true;
        BCryptDestroyHash(h);
    }
    BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}

// ---------------------------------------------------------------- DPAPI 密钥

bool DpapiProtect(const std::vector<uint8_t>& in, std::vector<uint8_t>& out)
{
    DATA_BLOB din  = { (DWORD)in.size(), const_cast<BYTE*>(in.data()) };
    DATA_BLOB dout = { 0, nullptr };
    if (!CryptProtectData(&din, L"gdxy2-archive-key", nullptr, nullptr, nullptr,
                          CRYPTPROTECT_UI_FORBIDDEN, &dout))
        return false;
    out.assign(dout.pbData, dout.pbData + dout.cbData);
    LocalFree(dout.pbData);
    return true;
}

bool DpapiUnprotect(const std::vector<uint8_t>& in, std::vector<uint8_t>& out)
{
    DATA_BLOB din  = { (DWORD)in.size(), const_cast<BYTE*>(in.data()) };
    DATA_BLOB dout = { 0, nullptr };
    if (!CryptUnprotectData(&din, nullptr, nullptr, nullptr, nullptr,
                            CRYPTPROTECT_UI_FORBIDDEN, &dout))
        return false;
    out.assign(dout.pbData, dout.pbData + dout.cbData);
    LocalFree(dout.pbData);
    return true;
}

std::string KeyPath(const std::string& dbPath) { return dbPath + ".key"; }
std::string SigPath(const std::string& dbPath) { return dbPath + ".sig"; }
std::string DirtyPath(const std::string& dbPath) { return dbPath + ".dirty"; }

// 「本次有改动还没签完」标记：写库时落一个带 HMAC 指纹的文件，重签成功后删掉。
// 崩溃时它还在，下次启动看到它 = 上次是异常退出，允许按当前库重签一次；
// 但标记里封了「当时库文件的 mtime/size」，标记之后库再被外面动过就对不上 -> 不放行。
void ClearDirtyMarker(const std::string& dbPath)
{
    DeleteFileA(DirtyPath(dbPath).c_str());
}

bool DirtyMarkerExists(const std::string& dbPath)
{
    return fs::exists(DirtyPath(dbPath));
}

bool LoadKey(const std::string& dbPath, std::vector<uint8_t>& key, bool& created, std::string& err)
{
    created = false;
    const std::string kp = KeyPath(dbPath);

    if (fs::exists(kp))
    {
        std::string raw;
        if (!ReadFileAll(kp, raw) || raw.empty()) { err = "存档密钥文件读不出"; return false; }
        std::vector<uint8_t> blob(raw.begin(), raw.end());
        if (!DpapiUnprotect(blob, key) || key.size() != 32)
        {
            err = "存档密钥无法解开（可能换了 Windows 账号/机器，或密钥文件被替换）";
            return false;
        }
        g_key = key;
        g_keyLoaded = true;
        return true;
    }

    // 没有密钥 -> 新建（只在「连签名文件也没有」或 --resign 时才允许调用到这里）
    if (!RandomBytes(key, 32)) { err = "生成存档密钥失败"; return false; }
    std::vector<uint8_t> blob;
    if (!DpapiProtect(key, blob)) { err = "DPAPI 封装存档密钥失败"; return false; }
    std::string text(blob.begin(), blob.end());
    if (!WriteFileAtomic(kp, text)) { err = "写入存档密钥失败"; return false; }
    created = true;
    g_key = key;
    g_keyLoaded = true;
    return true;
}

// ---------------------------------------------------------------- 脏标记（HMAC 锚点）

// 文件的时间戳 + 字节数，用来判断「标记落盘之后库有没有被外面动过」
std::string FileStampOf(const std::string& p)
{
    WIN32_FILE_ATTRIBUTE_DATA d;
    if (!GetFileAttributesExA(p.c_str(), GetFileExInfoStandard, &d)) return std::string("-");

    const unsigned long long t =
        ((unsigned long long)d.ftLastWriteTime.dwHighDateTime << 32) | d.ftLastWriteTime.dwLowDateTime;
    const unsigned long long s =
        ((unsigned long long)d.nFileSizeHigh << 32) | d.nFileSizeLow;

    char buf[64];
    std::snprintf(buf, sizeof(buf), "%llu/%llu", t, s);
    return std::string(buf);
}

// 主库 + WAL/journal/shm 全算进去：WAL 模式下主库不动、-wal 在变，也要抓得住
std::string DbStamp(const std::string& dbPath)
{
    return FileStampOf(dbPath) + "|" + FileStampOf(dbPath + "-wal") + "|" +
           FileStampOf(dbPath + "-journal") + "|" + FileStampOf(dbPath + "-shm");
}

// ---------------------------------------------------------------- 多开共用存档
//  多开器同时开几个客户端时，它们共用同一份 game.db，签名/脏标记也是同一批文件：
//    1) 写临时文件带 pid（见 WriteFileAtomic），避免 .tmp 互相踩；
//    2) 「算摘要 + 写签名 + 清脏标记」用一把跨进程命名互斥量串起来，避免 A 的摘要
//       其实是 B 写了一半的库；
//    3) 算摘要前后各取一次库文件状态，变了就重试 —— 说明别的实例正在写；
//    4) 判定「被篡改」之前先看库文件是不是还被别的实例开着（多开）：
//       那种情况签名对不上是正常的并发写，按当前库重签放行，不算玩家改档。

// 库文件是否正被「另一个本程序实例」打开（多开共用存档的判定）
//   用 Restart Manager 列出正在使用该文件的进程，再比对 exe 名：
//   只认同名的自己人（was_test.exe），第三方工具/编辑器占着库不算，仍然按篡改处理。
bool OtherInstanceUsesFile(const std::string& path)
{
    WCHAR wpath[MAX_PATH * 2] = {0};
    if (!MultiByteToWideChar(CP_ACP, 0, path.c_str(), -1, wpath,
                             (int)(sizeof(wpath) / sizeof(wpath[0]))))
        return false;

    char selfExe[MAX_PATH] = {0};
    GetModuleFileNameA(nullptr, selfExe, MAX_PATH);
    const char* selfNameA = strrchr(selfExe, '\\');
    selfNameA = selfNameA ? selfNameA + 1 : selfExe;

    WCHAR selfNameW[MAX_PATH] = {0};
    MultiByteToWideChar(CP_ACP, 0, selfNameA, -1, selfNameW,
                        (int)(sizeof(selfNameW) / sizeof(selfNameW[0])));

    DWORD session = 0;
    WCHAR key[64] = {0};
    if (RmStartSession(&session, 0, key) != ERROR_SUCCESS) return false;

    const WCHAR* files[1] = { wpath };
    RmRegisterResources(session, 1, files, 0, nullptr, 0, nullptr);

    UINT needed = 0, count = 0;
    DWORD reason = 0;
    RM_PROCESS_INFO info[16];
    DWORD rc = RmGetList(session, &needed, &count, info, &reason);
    if (rc == ERROR_MORE_DATA)
    {
        count = needed;
        if (count > 16) count = 16;
        rc = RmGetList(session, &needed, &count, info, &reason);
    }

    bool other = false;
    if (rc == ERROR_SUCCESS)
    {
        for (UINT i = 0; i < count; ++i)
        {
            if (info[i].Process.dwProcessId == GetCurrentProcessId()) continue;
            WCHAR appW[MAX_PATH] = {0};
            const WCHAR* src = info[i].strAppName;
            const WCHAR* last = wcsrchr(src, L'\\');
            src = last ? last + 1 : src;
            wcsncpy(appW, src, MAX_PATH - 1);
            if (_wcsicmp(appW, selfNameW) == 0) { other = true; break; }
        }
    }

    RmEndSession(session);
    return other;
}

// 同一份存档的所有实例抢同一把锁：名字按库路径做 FNV-1a，换存档互不影响
std::string GuardMutexName(const std::string& dbPath)
{
    uint64_t h = 1469598103934665603ULL;
    for (size_t i = 0; i < dbPath.size(); ++i)
    {
        h ^= (unsigned char)dbPath[i];
        h *= 1099511628211ULL;
    }
    char buf[96];
    std::snprintf(buf, sizeof(buf), "Local\\GDXY2_ArchiveGuard_%016llx", (unsigned long long)h);
    return std::string(buf);
}

// 作用域锁：拿不到就返回 false，调用方下次 Tick 再来，绝不卡住游戏
class GuardLock
{
public:
    explicit GuardLock(const std::string& dbPath)
    {
        h_ = CreateMutexA(nullptr, FALSE, GuardMutexName(dbPath).c_str());
        if (!h_ || h_ == INVALID_HANDLE_VALUE)
        {
            h_ = nullptr;
            return;
        }
        const DWORD r = WaitForSingleObject(h_, 1500);
        // WAIT_ABANDONED：上一个持有者崩溃了，锁归我们
        ok_ = (r == WAIT_OBJECT_0 || r == WAIT_ABANDONED);
    }

    ~GuardLock()
    {
        if (h_)
        {
            if (ok_) ReleaseMutex(h_);
            CloseHandle(h_);
        }
    }

    bool Ok() const { return ok_; }

private:
    HANDLE h_ = nullptr;
    bool   ok_ = false;
};

bool EnsureKey(const std::string& dbPath, std::vector<uint8_t>& out, std::string& err)
{
    if (g_keyLoaded && g_key.size() == 32) { out = g_key; return true; }
    bool created = false;
    if (!LoadKey(dbPath, g_key, created, err) || g_key.size() != 32) return false;
    g_keyLoaded = true;
    out = g_key;
    return true;
}

// ---------------------------------------------------------------- 标记用 AEAD

// .dirty 标记整体加密：连 stamp（原库 mtime/大小）都不外露，
// 免得作弊者照着自己改库再把 mtime 改回去。
const char* const kMarkerMagic = "VMK1";
const char* const kMarkerAad   = "gdxy2|dirty|v1";

bool AeadSeal(const std::vector<uint8_t>& key, const std::string& aad,
              const std::string& plain, std::string& out)
{
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_KEY_HANDLE hKey = nullptr;
    bool ok = false;

    std::vector<uint8_t> nonce;
    if (!RandomBytes(nonce, 12)) return false;

    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_AES_ALGORITHM, nullptr, 0) != 0) return false;
    if (BCryptSetProperty(alg, BCRYPT_CHAINING_MODE, (PUCHAR)BCRYPT_CHAIN_MODE_GCM,
                          sizeof(BCRYPT_CHAIN_MODE_GCM), 0) != 0)
    {
        BCryptCloseAlgorithmProvider(alg, 0);
        return false;
    }
    if (BCryptGenerateSymmetricKey(alg, &hKey, nullptr, 0, (PUCHAR)key.data(), 32, 0) == 0)
    {
        const size_t ctLen = plain.size();
        std::vector<uint8_t> ct(ctLen ? ctLen : 1, 0);
        std::vector<uint8_t> tag(16, 0);

        BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
        BCRYPT_INIT_AUTH_MODE_INFO(info);
        info.pbNonce    = (PUCHAR)nonce.data();
        info.cbNonce    = 12;
        info.pbAuthData = (PUCHAR)aad.data();
        info.cbAuthData = (ULONG)aad.size();
        info.pbTag      = (PUCHAR)tag.data();
        info.cbTag      = 16;

        ULONG done = 0;
        if (BCryptEncrypt(hKey, (PUCHAR)plain.data(), (ULONG)ctLen, &info,
                          nullptr, 0, ct.data(), (ULONG)ct.size(), &done, 0) == 0 && done == ctLen)
        {
            out.clear();
            out.append(kMarkerMagic, 4);
            out.push_back(1);
            out.append((const char*)nonce.data(), 12);
            out.append((const char*)tag.data(), 16);
            out.append((const char*)ct.data(), ctLen);
            ok = true;
        }

        BCryptDestroyKey(hKey);
    }
    BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}

bool AeadOpen(const std::vector<uint8_t>& key, const std::string& aad,
              const std::string& in, std::string& plain)
{
    if (in.size() < 4 + 1 + 12 + 16) return false;
    if (std::memcmp(in.data(), kMarkerMagic, 4) != 0) return false;
    if (in[4] != 1) return false;

    const std::vector<uint8_t> nonce((const uint8_t*)in.data() + 5, (const uint8_t*)in.data() + 17);
    const std::vector<uint8_t> tag((const uint8_t*)in.data() + 17, (const uint8_t*)in.data() + 33);
    const size_t ctLen = in.size() - 33;
    if (ctLen == 0) return false;
    const std::string ct(in.data() + 33, ctLen);

    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_KEY_HANDLE hKey = nullptr;
    bool ok = false;

    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_AES_ALGORITHM, nullptr, 0) != 0) return false;
    if (BCryptSetProperty(alg, BCRYPT_CHAINING_MODE, (PUCHAR)BCRYPT_CHAIN_MODE_GCM,
                          sizeof(BCRYPT_CHAIN_MODE_GCM), 0) != 0)
    {
        BCryptCloseAlgorithmProvider(alg, 0);
        return false;
    }
    if (BCryptGenerateSymmetricKey(alg, &hKey, nullptr, 0, (PUCHAR)key.data(), 32, 0) == 0)
    {
        std::vector<uint8_t> out(ctLen, 0);

        BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
        BCRYPT_INIT_AUTH_MODE_INFO(info);
        info.pbNonce    = (PUCHAR)nonce.data();
        info.cbNonce    = 12;
        info.pbAuthData = (PUCHAR)aad.data();
        info.cbAuthData = (ULONG)aad.size();
        info.pbTag      = (PUCHAR)tag.data();
        info.cbTag      = 16;

        ULONG done = 0;
        if (BCryptDecrypt(hKey, (PUCHAR)ct.data(), (ULONG)ctLen, &info,
                          nullptr, 0, out.data(), (ULONG)out.size(), &done, 0) == 0 && done == ctLen)
        {
            plain.assign((const char*)out.data(), ctLen);
            ok = true;
        }

        BCryptDestroyKey(hKey);
    }
    BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}

// （WriteDirtyMarker / DirtyMarkerValid 依赖 SigFile / ParseSig，定义在本文件后面的签名段）
bool WriteDirtyMarker(const std::string& dbPath);
bool DirtyMarkerValid(const std::string& dbPath, std::string& why);


// ---------------------------------------------------------------- 规范化摘要

// 值 -> 无歧义、与平台无关的字节串
std::string EncodeValue(const SQLiteDB::Value& v)
{
    using V = SQLiteDB::Value;

    if (std::holds_alternative<std::monostate>(v)) return "n;";

    if (std::holds_alternative<int>(v))
        return "i" + std::to_string((long long)std::get<int>(v)) + ";";

    if (std::holds_alternative<int64_t>(v))
        return "i" + std::to_string((long long)std::get<int64_t>(v)) + ";";

    if (std::holds_alternative<double>(v))
    {
        // 用原始比特，避开浮点格式化差异
        double d = std::get<double>(v);
        uint64_t bits = 0;
        std::memcpy(&bits, &d, 8);
        char buf[24];
        std::snprintf(buf, sizeof(buf), "r%016llx;", (unsigned long long)bits);
        return buf;
    }

    if (std::holds_alternative<std::string>(v))
    {
        const std::string& s = std::get<std::string>(v);
        return "s" + std::to_string(s.size()) + ":" + s + ";";
    }

    const SQLiteDB::Blob& b = std::get<SQLiteDB::Blob>(v);
    std::string out = "b" + std::to_string(b.size()) + ":";
    out.reserve(out.size() + b.size() + 1);
    for (size_t i = 0; i < b.size(); ++i)
        out.push_back((char)b[i]);
    out.push_back(';');
    return out;
}

bool BuildCanonical(const std::string& dbPath, std::string& canon,
                    std::string& rowsSummary, std::string& err)
{
    SQLiteDB db;
    if (!db.Open(dbPath, true))          // 只读打开：校验不可能顺手改库
    {
        err = "打开存档失败（无法计算完整性摘要）: " + db.LastError();
        return false;
    }

    canon.clear();
    rowsSummary.clear();

    for (int t = 0; t < kProtectedTableCount; ++t)
    {
        const std::string table = kProtectedTables[t];

        SQLiteDB::Rows rows;
        if (!db.Query(std::string("SELECT * FROM \"") + table + "\"", rows))
        {
            // 老档可能还没建 _影子 之类的表：表不存在按空表算，别把它当坏档
            const std::string e = db.LastError();
            if (e.find("no such table") == std::string::npos)
            {
                db.Close();
                err = "读取表「" + table + "」失败: " + e;
                return false;
            }
        }

        std::vector<std::string> encoded;
        encoded.reserve(rows.size());

        for (size_t r = 0; r < rows.size(); ++r)
        {
            // Row 是 std::map：列名天然有序 -> 列顺序不影响摘要
            std::string one;
            one.reserve(256);
            for (SQLiteDB::Row::const_iterator it = rows[r].begin(); it != rows[r].end(); ++it)
            {
                one += 'c';
                one += it->first;
                one += '=';
                one += EncodeValue(it->second);
                one += '\x1f';
            }
            encoded.push_back(one);
        }

        // 行序与物理行序无关：按编码字节排序
        std::sort(encoded.begin(), encoded.end());

        canon += 'T';
        canon += table;
        canon += '#';
        canon += std::to_string(encoded.size());
        canon += '\x1e';
        for (size_t i = 0; i < encoded.size(); ++i)
        {
            canon += encoded[i];
            canon += '\x1e';
        }

        if (!rowsSummary.empty()) rowsSummary += ',';
        rowsSummary += table + ":" + std::to_string(encoded.size());
    }

    db.Close();
    return true;
}

// ---------------------------------------------------------------- 签名文件

struct SigFile
{
    std::string archive;     // 存档 UUID（做 HMAC 的盐）
    std::string digest;      // hex(HMAC-SHA256)
    std::string rows;        // 各表行数（给人看 + 粗校验）
    long long   seq = 0;
    long long   t   = 0;
};

bool ParseSig(const std::string& text, SigFile& out)
{
    out = SigFile();
    size_t pos = 0;
    while (pos < text.size())
    {
        size_t eol = text.find('\n', pos);
        if (eol == std::string::npos) eol = text.size();
        const std::string line = text.substr(pos, eol - pos);
        pos = eol + 1;

        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;

        const std::string k = line.substr(0, eq);
        const std::string v = line.substr(eq + 1);

        if (k == "archive")  out.archive = v;
        else if (k == "digest") out.digest = v;
        else if (k == "rows")   out.rows = v;
        else if (k == "seq")    out.seq = atoll(v.c_str());
        else if (k == "t")      out.t = atoll(v.c_str());
    }
    return !out.archive.empty() && out.digest.size() == 64;
}

std::string SerializeSig(const SigFile& s)
{
    std::string text;
    text += std::string(kVersionLine) + "\n";
    text += "archive=" + s.archive + "\n";
    text += "schema=" + std::to_string(kSchema) + "\n";
    text += "rows=" + s.rows + "\n";
    text += "seq=" + std::to_string(s.seq) + "\n";
    text += "t=" + std::to_string(s.t) + "\n";
    text += "digest=" + s.digest + "\n";
    return text;
}

bool MakeSignature(const std::string& dbPath, const std::vector<uint8_t>& key,
                   const std::string& archiveId, SigFile& sig, std::string& err)
{
    std::string canon, rows;
    if (!BuildCanonical(dbPath, canon, rows, err)) return false;

    // 把 archive_id 与 schema 也吃进签名，改 id 同样对不上
    const std::string input = std::string(kVersionLine) + "\narchive=" + archiveId +
                              "\nschema=" + std::to_string(kSchema) + "\n" + canon;

    std::vector<uint8_t> mac;
    if (!HmacSha256(key, input, mac)) { err = "计算完整性签名失败"; return false; }

    Hex(mac, sig.digest);
    sig.archive = archiveId;
    sig.rows    = rows;
    sig.t       = (long long)time(nullptr);
    return true;
}

bool WriteSignature(const std::string& dbPath, const SigFile& sig, std::string& err)
{
    if (!WriteFileAtomic(SigPath(dbPath), SerializeSig(sig)))
    {
        err = "写入存档签名失败: " + SigPath(dbPath);
        return false;
    }
    return true;
}

std::string NewArchiveId()
{
    std::vector<uint8_t> r;
    if (!RandomBytes(r, 16))
        for (int i = 0; i < 16; ++i) r.push_back((uint8_t)(rand() & 0xFF));
    std::string hex;
    Hex(r, hex);
    return hex;
}

// 备份坏档：只复制，不删原文件（玩家的数据可能还能捞回来）
std::string BackupCorrupt(const std::string& dbPath)
{
    char stamp[32];
    SYSTEMTIME st;
    GetLocalTime(&st);
    std::snprintf(stamp, sizeof(stamp), "%04d%02d%02d_%02d%02d%02d",
                  st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);

    const std::string bak = dbPath + ".corrupt." + stamp;
    std::error_code ec;
    fs::copy_file(dbPath, bak, fs::copy_options::overwrite_existing, ec);
    return ec ? std::string() : bak;
}

bool FileTimeSeconds(const std::string& p, long long& out)
{
    std::error_code ec;
    if (!fs::exists(p, ec)) return false;
    auto t = fs::last_write_time(p, ec);
    if (ec) return false;
    out = (long long)std::chrono::duration_cast<std::chrono::seconds>(t.time_since_epoch()).count();
    return true;
}

bool SignNow(const std::string& dbPath, long long seq, std::string& err)
{
    // 多开时几个实例会同时重签同一份存档：整段（算摘要 + 写签名 + 清脏标记）
    // 用跨进程锁串起来，并检查「算摘要前后库文件状态没变」，否则这次摘要不可信、重试。
    GuardLock lock(dbPath);
    if (!lock.Ok())
    {
        err = "另一个客户端实例正在写存档签名，稍后重试";
        return false;
    }

    std::vector<uint8_t> key;
    bool created = false;
    if (!LoadKey(dbPath, key, created, err)) return false;

    SigFile old;
    std::string raw;
    std::string archiveId = NewArchiveId();
    if (ReadFileAll(SigPath(dbPath), raw))
    {
        SigFile parsed;
        if (ParseSig(raw, parsed) && parsed.archive.size() == 32)
            archiveId = parsed.archive;      // 续用同一个 archive_id
    }

    SigFile sig;
    bool stable = false;
    for (int attempt = 0; attempt < 3 && !stable; ++attempt)
    {
        const std::string stampBefore = DbStamp(dbPath);
        if (!MakeSignature(dbPath, key, archiveId, sig, err)) return false;
        const std::string stampAfter = DbStamp(dbPath);

        if (stampBefore != stampAfter)          // 算的过程中别的实例在写库
        {
            if (attempt < 2) Sleep(60);
            continue;
        }

        sig.seq = seq;
        if (!WriteSignature(dbPath, sig, err)) return false;

        // 写签名这一瞬间库又被改了 -> 这份签名已经过期，重签（否则下次启动会对不上）
        if (DbStamp(dbPath) != stampAfter)
        {
            if (attempt < 2) Sleep(60);
            continue;
        }

        stable = true;
    }
    if (!stable)
    {
        err = "多开实例正在同时写库，签名稍后再补";
        return false;
    }

    ClearDirtyMarker(dbPath);                // 签完 = 这次改动已封口
    g_lastSign = NowMs();
    return true;
}

// ---------------------------------------------------------------- 脏标记（HMAC 锚点）

// 每写一次库就刷新锚点：内容 = 当时的 archive/seq + 随机 nonce + 库文件状态，末尾 MAC
bool WriteDirtyMarker(const std::string& dbPath)
{
    std::vector<uint8_t> key;
    std::string e;
    if (!EnsureKey(dbPath, key, e)) return false;

    std::string archive;
    long long seq = 0;
    {
        std::string raw;
        if (ReadFileAll(SigPath(dbPath), raw))
        {
            SigFile s;
            if (ParseSig(raw, s)) { archive = s.archive; seq = s.seq; }
        }
    }

    std::vector<uint8_t> nonce;
    if (!RandomBytes(nonce, 12)) return false;
    std::string nonceHex;
    Hex(nonce, nonceHex);

    const std::string canon = "ver=1\narchive=" + archive + "\nseq=" + std::to_string(seq) +
                              "\nnonce=" + nonceHex + "\nstamp=" + DbStamp(dbPath) + "\n";

    std::vector<uint8_t> mac;
    if (!HmacSha256(key, canon, mac)) return false;
    std::string macHex;
    Hex(mac, macHex);

    // 整份标记加密后再落盘：外人连 stamp / seq 都看不到
    std::string sealed;
    if (!AeadSeal(key, kMarkerAad, canon + "mac=" + macHex + "\n", sealed)) return false;
    return WriteFileAtomic(DirtyPath(dbPath), sealed);
}

// 校验：MAC 对得上（本程序写的）+ 库文件状态自标记以来没变（没被外面改过）
bool DirtyMarkerValid(const std::string& dbPath, std::string& why)
{
    why.clear();

    std::string raw;
    if (!ReadFileAll(DirtyPath(dbPath), raw)) { why = "标记文件读不出"; return false; }

    std::vector<uint8_t> key;
    std::string e;
    if (!EnsureKey(dbPath, key, e)) { why = "无法取到校验密钥: " + e; return false; }

    std::string text;
    if (!AeadOpen(key, kMarkerAad, raw, text))
    {
        why = "标记无法解密（不是本程序写的，或被改过）";
        return false;
    }

    std::map<std::string, std::string> kv;
    {
        std::size_t pos = 0;
        while (pos < text.size())
        {
            const std::size_t nl = text.find('\n', pos);
            const std::string line = text.substr(pos, (nl == std::string::npos) ? std::string::npos : nl - pos);
            const std::size_t eq = line.find('=');
            if (eq != std::string::npos) kv[line.substr(0, eq)] = line.substr(eq + 1);
            if (nl == std::string::npos) break;
            pos = nl + 1;
        }
    }

    if (kv["ver"] != "1")          { why = "标记版本不认识";              return false; }
    if (kv["mac"].size() != 64)    { why = "标记缺少指纹（不是本程序写的）"; return false; }

    const std::string canon = "ver=1\narchive=" + kv["archive"] + "\nseq=" + kv["seq"] +
                              "\nnonce=" + kv["nonce"] + "\nstamp=" + kv["stamp"] + "\n";

    std::vector<uint8_t> mac;
    if (!HmacSha256(key, canon, mac)) { why = "无法计算标记指纹"; return false; }
    std::string macHex;
    Hex(mac, macHex);

    if (macHex != kv["mac"])
    {
        why = "标记指纹不对（标记是手工伪造或改过的）";
        return false;
    }

    if (DbStamp(dbPath) != kv["stamp"])
    {
        why = "标记落盘之后存档文件又被改过（mtime/大小不符，可能是游戏外改档）";
        return false;
    }

    return true;
}

} // namespace


// ============================================================================
//  对外接口
// ============================================================================

namespace ArchiveGuard
{

void SetResignMode(bool on)
{
#ifdef GDXY2_ENABLE_RESIGN
    g_resign = on;
#else
    (void)on;    // 发行版：开发者重签开关根本不存在
#endif
}

bool InResignMode()
{
#ifdef GDXY2_ENABLE_RESIGN
    return g_resign;
#else
    return false;
#endif
}
bool Armed()               { return g_armed; }
bool LastLoadWasRecovery() { return g_lastRecovery; }
bool LastLoadWasStrict()   { return g_lastStrict; }

bool VerifyBeforeLoad(const std::string& dbPath, std::string& err)
{
    err.clear();
    g_dbPath = dbPath;
    g_lastRecovery = false;
    g_lastStrict   = false;

    if (!fs::exists(dbPath))
    {
        err = "存档文件不存在: " + dbPath;
        return false;
    }

    // ---------- 开发者重签（只有 DEBUG_HOOKS=1 的调试构建才有这条分支）----------
#ifdef GDXY2_ENABLE_RESIGN
    if (g_resign)
    {
        std::string e;
        if (!SignNow(dbPath, 0, e)) { err = "重签失败: " + e; return false; }
        g_armed = true;
        g_dirty = false;
        Log("[SECURITY] --resign：已按当前库重算完整性签名 %s\n", SigPath(dbPath).c_str());
        return true;
    }
#endif

    const std::string sigPath = SigPath(dbPath);
    const std::string keyPath = KeyPath(dbPath);

    // ---------- 没有签名文件 ----------
    if (!fs::exists(sigPath))
    {
        // 有 key 却没 sig = 签名文件被删/被替换（正常流程不会只少一个）
        if (fs::exists(keyPath))
        {
            BackupCorrupt(dbPath);
            err = "存档完整性签名缺失（.sig 被删除或替换），拒绝载入。\n存档: " + dbPath;
            Log("[SECURITY] 存档签名缺失，但有密钥文件，判定为被篡改: %s\n", dbPath.c_str());
            return false;
        }

        // 全新部署：建密钥 + 建签名（记录一次，之后一律严格校验）
        std::string e;
        if (!SignNow(dbPath, 0, e)) { err = "首次建立存档签名失败: " + e; return false; }
        g_armed = true;
        g_dirty = false;
        Log("[SECURITY] 首次为存档建立完整性签名: %s\n", SigPath(dbPath).c_str());
        return true;
    }

    // ---------- 有签名文件，但没有密钥 ----------
    if (!fs::exists(keyPath))
    {
        BackupCorrupt(dbPath);
        err = "存档签名密钥缺失（.key 被删除或替换），无法验证存档，拒绝载入。\n存档: " + dbPath;
        Log("[SECURITY] 存档密钥缺失，判定为被篡改: %s\n", dbPath.c_str());
        return false;
    }

    // ---------- 正式校验 ----------
    std::vector<uint8_t> key;
    bool created = false;
    std::string e;
    if (!LoadKey(dbPath, key, created, e))
    {
        BackupCorrupt(dbPath);
        err = e + "\n存档: " + dbPath;
        Log("[SECURITY] 存档密钥不可用: %s\n", e.c_str());
        return false;
    }

    std::string raw;
    if (!ReadFileAll(sigPath, raw)) { err = "读取存档签名失败: " + sigPath; return false; }

    SigFile sig;
    if (!ParseSig(raw, sig))
    {
        BackupCorrupt(dbPath);
        err = "存档签名文件格式异常（可能被手工改过），拒绝载入。\n签名: " + sigPath;
        Log("[SECURITY] 存档签名格式异常: %s\n", sigPath.c_str());
        return false;
    }

    SigFile cur;
    if (!MakeSignature(dbPath, key, sig.archive, cur, e)) { err = "校验存档失败: " + e; return false; }

    const bool digestOk = (cur.digest == sig.digest);
    const bool rowsOk   = (cur.rows   == sig.rows);

    if (digestOk && rowsOk)
    {
        g_armed = true;
        g_dirty = false;
        g_lastStrict = true;
        g_lastSign = NowMs();
        if (DirtyMarkerExists(dbPath)) ClearDirtyMarker(dbPath);   // 残留标记清掉
        return true;
    }

    // ---------- 崩溃兜底：只认「本次会话写了库但没签完」的指纹标记 ----------
    // 标记里封了 HMAC 与当时库文件的 mtime/size：
    //   伪造标记 -> MAC 对不上；先改库再伪造标记 -> stamp 对不上；杀进程后改库 -> stamp 对不上。
    std::string markWhy;
    if (DirtyMarkerExists(dbPath) && DirtyMarkerValid(dbPath, markWhy))
    {
        long long seq = sig.seq + 1;
        if (SignNow(dbPath, seq, e))
        {
            g_armed = true;
            g_dirty = false;
            g_lastRecovery = true;
            Log("[SECURITY] 检测到可信的未完成保存标记（上次异常退出），已按当前库重签。"
                "若你并未改过存档，请核查是否有人动过 %s\n", dbPath.c_str());
            return true;
        }
    }
    else if (!markWhy.empty())
    {
        Log("[SECURITY] 未完成保存标记不可信：%s\n", markWhy.c_str());
    }

    // ---------- 多开共用存档：库还被别的客户端实例开着 ----------
    //  两个客户端同时改一份 game.db 时，签名只是「最近一次算完那一刻」的快照，
    //  对不上很可能是另一个实例刚写过，而不是玩家改档。
    //  这里用「能否独占打开库文件」判断是否还有实例在跑：
    //    有 → 按当前库重签并放行（日志写明是多开）；全部退出后再启动仍是严格校验。
    if (OtherInstanceUsesFile(dbPath))
    {
        std::string e2;
        if (SignNow(dbPath, sig.seq + 1, e2))
        {
            g_armed = true;
            g_dirty = false;
            g_lastRecovery = true;
            Log("[SECURITY] 多开共用存档：还有别的客户端在用 %s，签名按当前库重签（按并发写处理，不是篡改）\n",
                dbPath.c_str());
            return true;
        }
        Log("[SECURITY] 多开共用存档重签失败（稍后单实例启动会再校验）: %s\n", e2.c_str());
    }

    // ---------- 判定篡改 ----------
    const std::string bak = BackupCorrupt(dbPath);
    err  = "存档数据已被外部修改，无法载入。\n\n";
    err += std::string("存档: ") + dbPath + "\n";
    if (!bak.empty()) err += std::string("已备份原文件: ") + bak + "\n";
    err += std::string("完整性签名对不上（");
    err += (digestOk ? "行数变化" : "内容变化");
    err += "）。" + std::string(GDXY2_RESIGN_HINT);

    Log("[SECURITY] 存档被篡改，拒绝载入: %s（签名 %s，实际 %s）\n",
        dbPath.c_str(), sig.digest.c_str(), cur.digest.c_str());
    g_armed = false;
    return false;
}

void MarkDirty()
{
    if (!g_armed) return;

    // 每写一次库就刷新一次锚点：崩溃时它记录的正是「最后一次写完之后」的库状态，
    // 所以下次启动能分清「本进程没签完」和「之后有人动过库」。
    // 多开时 .dirty 是几个实例共写的，和重签抢同一把锁，别被对方清掉/写一半。
    {
        GuardLock lock(g_dbPath);
        if (lock.Ok()) WriteDirtyMarker(g_dbPath);
    }

    g_dirty    = true;
    g_lastMark = NowMs();
}

void Tick()
{
    if (!g_armed || !g_dirty) return;

    const uint64_t now = NowMs();
    // 写库后 0.6 秒内的抖动合并成一次重签
    if (now - g_lastMark < 600 || now - g_lastSign < 600) return;

    long long seq = 0;
    {
        std::string raw;
        if (ReadFileAll(SigPath(g_dbPath), raw))
        {
            SigFile s;
            if (ParseSig(raw, s)) seq = s.seq + 1;
        }
    }

    std::string e;
    if (!SignNow(g_dbPath, seq, e))
    {
        // 签失败不能沉默：下次 Tick 再来一次
        g_dirty = true;
        g_lastSign = now;
        Log("[SECURITY] 存档重签失败（下次再试）: %s\n", e.c_str());
        return;
    }

    g_dirty = false;
}

bool FlushNow(std::string* err)
{
    if (!g_armed || g_dbPath.empty())
    {
        if (err) *err = "未启用存档守卫";
        return false;
    }
    if (!g_dirty)
    {
        if (err) err->clear();
        return true;
    }

    long long seq = 0;
    std::string raw;
    if (ReadFileAll(SigPath(g_dbPath), raw))
    {
        SigFile s;
        if (ParseSig(raw, s)) seq = s.seq + 1;
    }

    std::string e;
    if (!SignNow(g_dbPath, seq, e))
    {
        if (err) *err = e;
        return false;
    }
    g_dirty = false;
    return true;
}

} // namespace ArchiveGuard
