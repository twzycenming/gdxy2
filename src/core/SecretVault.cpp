#include "core/SecretVault.h"
#include "core/ArchiveGuard.h"
#include "SQLiteDB.h"
#include "utils.hpp"

#include <windows.h>
#include <wincrypt.h>
#include <bcrypt.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

// ============================================================================
//  SecretVault.cpp -- 敏感数值的加密影子（方案 C）
//
//  两种存放方式：
//    角色                              -> 角色.保险箱 列（每行一份密文）
//    物品/召唤/宠物/坐骑/法宝/技能     -> _影子 表（每表一行整表快照密文）
//
//  明文列依旧是逻辑层读写的那一列，密文才是权威：
//    载入：密文 -> 明文回写；库里多出来的行（外部刷的物品）直接删掉
//    运行：明文变了就重新封存（2 秒节流，稳态零写入）
//    退出：补封一次
// ============================================================================

namespace
{

// ---------------------------------------------------------------- 表规格

const char* const kRoleCols[] =
{
    "等级", "转生", "飞升", "性别", "种族",
    "声望", "最大声望", "战绩", "最大战绩", "杀人数",
    "银子", "存银"
};

const char* const kItemCols[]   = { "数量", "名称", "位置" };
const char* const kSummonCols[] = { "等级", "外形", "原形", "数据" };
const char* const kPetCols[]    = { "等级", "耐力", "最大耐力", "经验", "最大经验", "外形", "数据" };
const char* const kMountCols[]  = { "等级", "几座", "名称", "数据" };
const char* const kFabaoCols[]  = { "等级", "灵气", "灵气上限", "属性", "数据" };
const char* const kSkillCols[]  = { "熟练度", "数据" };
const char* const kTaskCols[]   = { "名称", "获得时间", "数据" };
const char* const kFriendCols[] = { "名称", "头像", "数据" };
const char* const kGangCols[]   = { "名称", "帮主", "等级", "数据" };
const char* const kAccountCols[]= { "仙玉" };

// 每列托管方式：数值按十进制、文本与 blob 按 hex
enum { K_NUM = 0, K_TEXT = 1, K_BLOB = 2 };

const int kRoleKinds[]   = { K_NUM, K_NUM, K_NUM, K_NUM, K_NUM, K_NUM,
                             K_NUM, K_NUM, K_NUM, K_NUM, K_NUM, K_NUM };
const int kItemKinds[]   = { K_NUM, K_TEXT, K_NUM };
const int kSummonKinds[] = { K_NUM, K_NUM, K_NUM, K_BLOB };
const int kPetKinds[]    = { K_NUM, K_NUM, K_NUM, K_NUM, K_NUM, K_NUM, K_BLOB };
const int kMountKinds[]  = { K_NUM, K_NUM, K_TEXT, K_BLOB };
const int kFabaoKinds[]  = { K_NUM, K_NUM, K_NUM, K_TEXT, K_BLOB };
const int kSkillKinds[]  = { K_NUM, K_BLOB };
const int kTaskKinds[]   = { K_TEXT, K_NUM, K_BLOB };
const int kFriendKinds[] = { K_TEXT, K_NUM, K_BLOB };
const int kGangKinds[]   = { K_TEXT, K_TEXT, K_NUM, K_BLOB };
const int kAccountKinds[]= { K_NUM };

struct Spec
{
    const char*        table;
    const char*        keyCol;
    const char*        nameCol;
    const char* const* cols;
    const int*         kinds;
    int                colCount;
    int                prevColCount; // 上一版程序托管了几列（0 = 这一版才纳入的表）
    bool               rowBlob;      // true = 每行一份密文（目录表用列，其它表用 _影子）
};

const Spec kSpecs[] =
{
    { "角色", "id",  "名称", kRoleCols,    kRoleKinds,    (int)(sizeof(kRoleKinds)    / sizeof(kRoleKinds[0])), 12, true  },
    { "物品", "nid", "名称", kItemCols,    kItemKinds,    (int)(sizeof(kItemKinds)    / sizeof(kItemKinds[0])), 1,  false },
    { "召唤", "nid", "原名", kSummonCols,  kSummonKinds,  (int)(sizeof(kSummonKinds)  / sizeof(kSummonKinds[0])), 3,  false },
    { "宠物", "nid", "名称", kPetCols,     kPetKinds,     (int)(sizeof(kPetKinds)     / sizeof(kPetKinds[0])), 6,  false },
    { "坐骑", "nid", "名称", kMountCols,   kMountKinds,   (int)(sizeof(kMountKinds)   / sizeof(kMountKinds[0])), 2,  false },
    { "法宝", "nid", "名称", kFabaoCols,   kFabaoKinds,   (int)(sizeof(kFabaoKinds)   / sizeof(kFabaoKinds[0])), 3,  false },
    { "技能", "nid", "名称", kSkillCols,   kSkillKinds,   (int)(sizeof(kSkillKinds)   / sizeof(kSkillKinds[0])), 1,  false },
    { "任务", "nid", "名称", kTaskCols,    kTaskKinds,    (int)(sizeof(kTaskKinds)    / sizeof(kTaskKinds[0])), 0,  false },
    { "好友", "nid", "名称", kFriendCols,  kFriendKinds,  (int)(sizeof(kFriendKinds)  / sizeof(kFriendKinds[0])), 0,  false },
    { "帮派", "nid", "名称", kGangCols,    kGangKinds,    (int)(sizeof(kGangKinds)    / sizeof(kGangKinds[0])), 0,  false },
    { "账户", "id",  "账号", kAccountCols, kAccountKinds, (int)(sizeof(kAccountKinds) / sizeof(kAccountKinds[0])), 0,  false }
};
const int kSpecCount = (int)(sizeof(kSpecs) / sizeof(kSpecs[0]));

const char* const kVaultColumn = "保险箱";
const char* const kShadowTable = "_影子";
const char* const kMagic       = "VLT1";
const char* const kSnapMagic   = "SNAP1";     // 只用于 AAD，永远不要改（改了老密文就解不开）
const char* const kSnapFormat  = "SNAP2";     // 明文头部（快照格式版本）

const uint64_t kTickIntervalMs = 2000;

// ---- 运行期状态 ----
std::vector<uint8_t> g_key;
bool                 g_keyReady  = false;
bool                 g_armed     = false;
bool                 g_bootstrap = false;   // 本次是首次启用保险箱（全部放行建档）
std::string          g_dbPath;
std::string          g_keyGen;               // .vault.key 里记录的托管规格世代
bool                 g_specUpgraded = false;  // 这份档还没升到当前托管规格（本次只允许迁移一次）
std::map<std::string, std::string> g_lastPlain;   // "表|键" -> 明文串（表级用 "表|"，blob 已抹掉）
std::map<std::string, std::string> g_lastFull;    // "表|" -> 完整快照串（含 blob，退出时比对用）
uint64_t             g_lastTickMs = 0;

// ---------------------------------------------------------------- 基础工具

uint64_t NowMs()
{
    using namespace std::chrono;
    static const steady_clock::time_point t0 = steady_clock::now();
    return (uint64_t)duration_cast<milliseconds>(steady_clock::now() - t0).count();
}

std::string VaultKeyPath(const std::string& dbPath) { return dbPath + ".vault.key"; }

// 当前托管规格的指纹（表 + 列 + 列类型）。规格一变指纹就变，
// 指纹记在 .vault.key（DPAPI 保护，游戏外伪造不了），用来判断「这份档要不要迁移一次」
std::string SpecGen()
{
    std::string s;
    for (int i = 0; i < kSpecCount; ++i)
    {
        s += kSpecs[i].table;
        s += ':';
        for (int c = 0; c < kSpecs[i].colCount; ++c)
        {
            s += kSpecs[i].cols[c];
            s += (kSpecs[i].kinds[c] == K_NUM) ? 'N'
               : (kSpecs[i].kinds[c] == K_TEXT ? 'T' : 'B');
            s += ',';
        }
        s += '|';
    }

    uint64_t h = 1469598103934665603ULL;
    for (size_t i = 0; i < s.size(); ++i)
    {
        h ^= (unsigned char)s[i];
        h *= 1099511628211ULL;
    }
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%016llx", (unsigned long long)h);
    return std::string(buf);
}

bool FileExists(const std::string& p)
{
    return GetFileAttributesA(p.c_str()) != INVALID_FILE_ATTRIBUTES;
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
    const std::string tmp = path + ".tmp";
    {
        std::ofstream o(tmp.c_str(), std::ios::binary | std::ios::trunc);
        if (!o) return false;
        o.write(data.data(), (std::streamsize)data.size());
        if (!o) return false;
    }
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

bool DpapiProtect(const std::vector<uint8_t>& in, std::vector<uint8_t>& out)
{
    DATA_BLOB src;
    src.cbData = (DWORD)in.size();
    src.pbData = (BYTE*)in.data();

    DATA_BLOB dst;
    dst.cbData = 0;
    dst.pbData = nullptr;

    if (!CryptProtectData(&src, L"gdxy2-vault", nullptr, nullptr, nullptr,
                          CRYPTPROTECT_UI_FORBIDDEN, &dst))
        return false;

    out.assign(dst.pbData, dst.pbData + dst.cbData);
    LocalFree(dst.pbData);
    return true;
}

bool DpapiUnprotect(const std::vector<uint8_t>& in, std::vector<uint8_t>& out)
{
    DATA_BLOB src;
    src.cbData = (DWORD)in.size();
    src.pbData = (BYTE*)in.data();

    DATA_BLOB dst;
    dst.cbData = 0;
    dst.pbData = nullptr;

    if (!CryptUnprotectData(&src, nullptr, nullptr, nullptr, nullptr,
                            CRYPTPROTECT_UI_FORBIDDEN, &dst))
        return false;

    out.assign(dst.pbData, dst.pbData + dst.cbData);
    LocalFree(dst.pbData);
    return true;
}

// .vault.key 格式：DPAPI( "VK2|<世代16字符>|" + 32字节主密钥 )
// 上一版程序写的是 DPAPI( 裸 32 字节 )，读的时候当「没带世代」，走一次迁移
bool WriteVaultKeyFile(const std::string& kp, const std::string& gen, std::string& err)
{
    std::string inner = "VK2|" + gen + "|";
    inner.append((const char*)g_key.data(), g_key.size());

    std::vector<uint8_t> in(inner.begin(), inner.end()), blob;
    if (!DpapiProtect(in, blob)) { err = "DPAPI 封装保险箱密钥失败"; return false; }

    const std::string text(blob.begin(), blob.end());
    if (!WriteFileAtomic(kp, text)) { err = "写入保险箱密钥失败: " + kp; return false; }
    return true;
}

bool LoadOrCreateKey(const std::string& dbPath, bool allowCreate, std::string& err)
{
    g_keyReady = false;
    g_keyGen.clear();
    const std::string kp = VaultKeyPath(dbPath);

    if (FileExists(kp))
    {
        std::string raw;
        if (!ReadFileAll(kp, raw) || raw.empty())
        {
            err = "保险箱密钥文件读不出: " + kp;
            return false;
        }
        std::vector<uint8_t> blob(raw.begin(), raw.end());
        std::vector<uint8_t> plain;
        if (!DpapiUnprotect(blob, plain))
        {
            err = "保险箱密钥无法解开（换了 Windows 账号/机器，或密钥被替换）";
            return false;
        }

        if (plain.size() == 4 + 16 + 1 + 32 &&
            std::memcmp(plain.data(), "VK2|", 4) == 0 && plain[20] == '|')
        {
            g_keyGen.assign((const char*)plain.data() + 4, 16);
            g_key.assign(plain.begin() + 21, plain.end());
        }
        else if (plain.size() == 32)
        {
            g_key = plain;   // 上一版程序写的：没带世代，本次当作「需要迁移」
        }
        else
        {
            err = "保险箱密钥文件格式不认识: " + kp;
            return false;
        }

        if (g_key.size() != 32) { err = "保险箱密钥长度不对: " + kp; return false; }
        g_keyReady = true;
        return true;
    }

    if (!allowCreate)
    {
        err = "存档里已有数值保险箱，但密钥文件不见了: " + kp +
              "\n（没有密钥无法解密，不能当成新档重建）";
        return false;
    }

    if (!RandomBytes(g_key, 32)) { err = "生成保险箱密钥失败"; return false; }
    if (!WriteVaultKeyFile(kp, SpecGen(), err)) return false;

    g_keyReady = true;
    return true;
}

// ---------------------------------------------------------------- AEAD

bool AesGcmEncrypt(const std::vector<uint8_t>& key, const std::vector<uint8_t>& nonce,
                   const std::string& aad, const std::string& plain,
                   std::string& ctOut, std::vector<uint8_t>& tagOut)
{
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
        BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
        BCRYPT_INIT_AUTH_MODE_INFO(info);
        info.pbNonce    = (PUCHAR)nonce.data();
        info.cbNonce    = 12;
        info.pbAuthData = (PUCHAR)aad.data();
        info.cbAuthData = (ULONG)aad.size();
        tagOut.assign(16, 0);
        info.pbTag = (PUCHAR)tagOut.data();
        info.cbTag = 16;

        ctOut.assign(plain.size(), 0);
        ULONG done = 0;
        if (BCryptEncrypt(hKey, (PUCHAR)plain.data(), (ULONG)plain.size(), &info,
                          nullptr, 0, (PUCHAR)ctOut.data(), (ULONG)ctOut.size(), &done, 0) == 0 &&
            done == plain.size())
            ok = true;

        BCryptDestroyKey(hKey);
    }
    BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}

bool AesGcmDecrypt(const std::vector<uint8_t>& key, const std::vector<uint8_t>& nonce,
                   const std::string& aad, const std::string& ct,
                   const std::vector<uint8_t>& tag, std::string& plainOut)
{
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
        BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
        BCRYPT_INIT_AUTH_MODE_INFO(info);
        info.pbNonce    = (PUCHAR)nonce.data();
        info.cbNonce    = 12;
        info.pbAuthData = (PUCHAR)aad.data();
        info.cbAuthData = (ULONG)aad.size();
        info.pbTag      = (PUCHAR)tag.data();
        info.cbTag      = (ULONG)tag.size();

        plainOut.assign(ct.size(), 0);
        ULONG done = 0;
        if (BCryptDecrypt(hKey, (PUCHAR)ct.data(), (ULONG)ct.size(), &info,
                          nullptr, 0, (PUCHAR)plainOut.data(), (ULONG)plainOut.size(), &done, 0) == 0 &&
            done == ct.size())
            ok = true;

        BCryptDestroyKey(hKey);
    }
    BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}

// ---------------------------------------------------------------- 编解码

// 角色行沿用旧 AAD（"VLT1|role=<id>"），老密文能直接读；新写的统一 AAD 也能读
std::string AadRowLegacy(long long roleId) { return std::string(kMagic) + "|role=" + std::to_string(roleId); }
std::string AadRowNew(const char* table, const std::string& key)
{
    return std::string(kMagic) + "|" + table + "|" + key;
}
std::string AadTable(const char* table) { return std::string(kSnapMagic) + "|" + table; }

std::string BuildRowPlain(long long roleId, const SQLiteDB::Row& row, const Spec& spec)
{
    std::string s = kMagic;
    s += "\nrole=" + std::to_string(roleId) + "\n";
    for (int i = 0; i < spec.colCount; ++i)
    {
        SQLiteDB::Row::const_iterator it = row.find(spec.cols[i]);
        const long long v = (it == row.end()) ? 0 : SQLiteDB::ToInt64(it->second, 0);
        s += spec.cols[i];
        s += '=';
        s += std::to_string(v);
        s += '\n';
    }
    return s;
}

bool ParseRowPlain(const std::string& s, long long& roleId, std::map<std::string, long long>& out)
{
    out.clear();
    roleId = 0;

    std::istringstream in(s);
    std::string line;
    if (!std::getline(in, line) || line != kMagic) return false;

    while (std::getline(in, line))
    {
        if (line.empty()) continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) return false;
        const std::string k = line.substr(0, eq);
        const long long v = std::strtoll(line.c_str() + eq + 1, nullptr, 10);
        if (k == "role") roleId = v;
        else             out[k] = v;
    }
    return roleId != 0;
}

// ---------------------------------------------------------------- 值编码
// token 规则：数值 -> 十进制；文本 / blob -> '#' + hex
// 用 hex 是为了让 token 里永远不出现逗号/换行，按行按列切分不会乱

std::string BytesToHex(const std::string& s)
{
    static const char* hexd = "0123456789abcdef";
    std::string out;
    out.reserve(s.size() * 2);
    for (size_t i = 0; i < s.size(); ++i)
    {
        const unsigned char c = (unsigned char)s[i];
        out += hexd[c >> 4];
        out += hexd[c & 0x0F];
    }
    return out;
}

bool HexToBytes(const std::string& hex, std::string& out)
{
    if (hex.size() % 2) return false;
    out.assign(hex.size() / 2, 0);
    for (size_t i = 0; i < hex.size(); i += 2)
    {
        int hi = 0, lo = 0;
        for (int k = 0; k < 2; ++k)
        {
            const char ch = hex[i + k];
            int v;
            if (ch >= '0' && ch <= '9')      v = ch - '0';
            else if (ch >= 'a' && ch <= 'f') v = ch - 'a' + 10;
            else if (ch >= 'A' && ch <= 'F') v = ch - 'A' + 10;
            else return false;
            if (k == 0) hi = v; else lo = v;
        }
        out[i / 2] = (char)((hi << 4) | lo);
    }
    return true;
}

// 一列当前值的原始字节（文本列按 utf8，blob 列按二进制）
std::string ColBytes(const SQLiteDB::Value& v)
{
    if (std::holds_alternative<SQLiteDB::Blob>(v))
    {
        const SQLiteDB::Blob& b = std::get<SQLiteDB::Blob>(v);
        return b.empty() ? std::string() : std::string((const char*)b.data(), b.size());
    }
    return SQLiteDB::ToString(v);
}

std::string TokenOf(const Spec& spec, const SQLiteDB::Row& row, int c)
{
    SQLiteDB::Row::const_iterator it = row.find(spec.cols[c]);
    if (it == row.end() || std::holds_alternative<std::monostate>(it->second))
        return (spec.kinds[c] == K_NUM) ? std::string("0") : std::string("#");

    if (spec.kinds[c] == K_NUM)
        return std::to_string(SQLiteDB::ToInt64(it->second, 0));
    return std::string("#") + BytesToHex(ColBytes(it->second));
}

// 某行当前全部 token（按 spec 列顺序）
std::vector<std::string> RowTokens(const SQLiteDB::Row& row, const Spec& spec)
{
    std::vector<std::string> v;
    v.reserve(spec.colCount);
    for (int i = 0; i < spec.colCount; ++i) v.push_back(TokenOf(spec, row, i));
    return v;
}

// 键列的文本形式。别用 ToString —— 它只认字符串，整数键（账户.id）会变空串，
// 一旦 key 为空，回写 UPDATE ... WHERE key=? 就永远匹配不到行
std::string KeyTextOf(const SQLiteDB::Value& v)
{
    if (std::holds_alternative<std::string>(v)) return std::get<std::string>(v);
    if (std::holds_alternative<int64_t>(v))     return std::to_string((long long)std::get<int64_t>(v));
    if (std::holds_alternative<int>(v))         return std::to_string(std::get<int>(v));
    if (std::holds_alternative<double>(v))
    {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%.0f", std::get<double>(v));
        return std::string(buf);
    }
    return std::string();
}

// 整表快照：SNAP2\ncols=<列清单>\n<key>=<token>,<token>,...\n
// 行按 key 排序，与物理行序无关（VACUUM / WAL 不会误判）；头部列清单用来识别老版本快照
std::string BuildTablePlain(const Spec& spec, const SQLiteDB::Rows& rows)
{
    std::string head = kSnapFormat;
    head += "\ncols=";
    for (int c = 0; c < spec.colCount; ++c)
    {
        if (c) head += ',';
        head += spec.cols[c];
    }
    head += '\n';

    std::vector<std::pair<std::string, std::string> > lines;
    lines.reserve(rows.size());

    for (size_t r = 0; r < rows.size(); ++r)
    {
        const SQLiteDB::Row& row = rows[r];
        SQLiteDB::Row::const_iterator itk = row.find(spec.keyCol);
        const std::string key = (itk == row.end()) ? std::string() : KeyTextOf(itk->second);

        std::string vals;
        for (int c = 0; c < spec.colCount; ++c)
        {
            if (c) vals += ',';
            vals += TokenOf(spec, row, c);
        }
        lines.push_back(std::make_pair(key, vals));
    }

    std::sort(lines.begin(), lines.end(),
              [](const std::pair<std::string, std::string>& a,
                 const std::pair<std::string, std::string>& b) { return a.first < b.first; });

    std::string s = head;
    for (size_t i = 0; i < lines.size(); ++i)
    {
        s += lines[i].first;
        s += '=';
        s += lines[i].second;
        s += '\n';
    }
    return s;
}

// 解析快照。snapCols = 这份密文托管了几列（用来识别「上一版程序封的档」）
bool ParseTablePlain(const Spec& spec, const std::string& s,
                     std::map<std::string, std::vector<std::string> >& out,
                     int& snapCols)
{
    out.clear();
    snapCols = 0;

    std::istringstream in(s);
    std::string line;
    if (!std::getline(in, line)) return false;

    const bool v2 = (line == kSnapFormat);
    if (!v2 && line != kSnapMagic) return false;

    if (v2)
    {
        if (!std::getline(in, line) || line.compare(0, 5, "cols=") != 0) return false;

        std::vector<std::string> names;
        std::istringstream ns(line.substr(5));
        std::string tok;
        while (std::getline(ns, tok, ','))
            if (!tok.empty()) names.push_back(tok);

        // 升级只会追加列：快照列必须是当前规格的前缀，且不能比当前多
        if ((int)names.size() > spec.colCount) return false;
        for (size_t i = 0; i < names.size(); ++i)
            if (names[i] != spec.cols[i]) return false;

        snapCols = (int)names.size();
    }

    while (std::getline(in, line))
    {
        if (line.empty()) continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) return false;
        const std::string key = line.substr(0, eq);

        std::vector<std::string> vals;
        std::istringstream vs(line.substr(eq + 1));
        std::string tok;
        while (std::getline(vs, tok, ',')) vals.push_back(tok);

        if (!v2 && snapCols == 0) snapCols = (int)vals.size();   // SNAP1 老格式：列数靠第一行
        if ((int)vals.size() != snapCols) return false;
        if (snapCols > spec.colCount) return false;

        out[key] = vals;
    }
    return true;
}

// 运行时比对用：把 blob 列的 token 抹成固定占位
// （blob 里装着经验/装备/任务进度，游戏一跑就会变，不能每 2 秒重封一次整库；
//   blob 只在「载入时校验」和「退出时封存」两个时刻参与）
std::string MaskBlobTokens(const Spec& spec, const std::string& plain)
{
    std::istringstream in(plain);
    std::string line;
    std::string out;

    if (!std::getline(in, line)) return plain;
    out += line + "\n";
    if (!std::getline(in, line)) return out;
    out += line + "\n";                      // cols= 行

    while (std::getline(in, line))
    {
        if (line.empty()) { out += "\n"; continue; }
        const size_t eq = line.find('=');
        if (eq == std::string::npos) { out += line + "\n"; continue; }

        std::vector<std::string> vals;
        std::istringstream vs(line.substr(eq + 1));
        std::string tok;
        while (std::getline(vs, tok, ',')) vals.push_back(tok);

        for (int c = 0; c < spec.colCount && c < (int)vals.size(); ++c)
            if (spec.kinds[c] == K_BLOB) vals[c] = "#";

        std::string joined;
        for (size_t i = 0; i < vals.size(); ++i)
        {
            if (i) joined += ',';
            joined += vals[i];
        }
        out += line.substr(0, eq + 1) + joined + "\n";
    }
    return out;
}

// 差异文本里给人看的部分
std::string PrettyToken(const Spec& spec, int c, const std::string& tok)
{
    if (tok.empty() || tok[0] != '#') return tok;

    std::string raw;
    if (!HexToBytes(tok.substr(1), raw))
        return std::string("<坏值>");

    if (spec.kinds[c] == K_BLOB)
        return "<" + std::to_string(raw.size()) + "字节>";
    return "「" + raw + "」";
}

// "数量 1->999" / "名称 「黑魔冠」->「GM神剑」" / "数据 <200字节>-><900字节>"
std::string DiffTokens(const Spec& spec,
                       const std::vector<std::string>& a,
                       const std::vector<std::string>& b)
{
    std::string out;
    for (int i = 0; i < spec.colCount; ++i)
    {
        if (i >= (int)a.size() || i >= (int)b.size()) continue;   // 老快照没这一列
        if (a[i] == b[i]) continue;
        if (!out.empty()) out += "，";
        out += std::string(spec.cols[i]) + " " + PrettyToken(spec, i, a[i]) + "->" +
               PrettyToken(spec, i, b[i]);
    }
    return out;
}

// 角色路径用（全是数值列）
std::string DiffNums(const Spec& spec, const std::vector<long long>& a, const std::vector<long long>& b)
{
    std::string out;
    for (int i = 0; i < spec.colCount; ++i)
    {
        const long long va = (i < (int)a.size()) ? a[i] : 0;
        const long long vb = (i < (int)b.size()) ? b[i] : 0;
        if (va == vb) continue;
        if (!out.empty()) out += "，";
        out += std::string(spec.cols[i]) + " " + std::to_string(va) + "->" + std::to_string(vb);
    }
    return out;
}

// ---------------------------------------------------------------- 库操作

bool ColumnExists(SQLiteDB& db, const char* table, const char* column)
{
    SQLiteDB::Rows cols;
    if (!db.Query(std::string("PRAGMA table_info(\"") + table + "\")", cols)) return false;
    for (size_t i = 0; i < cols.size(); ++i)
    {
        SQLiteDB::Row::const_iterator it = cols[i].find("name");
        if (it != cols[i].end() && SQLiteDB::ToString(it->second) == column) return true;
    }
    return false;
}

bool TableExists(SQLiteDB& db, const char* table)
{
    SQLiteDB::Rows rows;
    SQLiteDB::Params p;
    p.push_back(std::string(table));
    if (!db.Query("SELECT name FROM sqlite_master WHERE type='table' AND name=?", p, rows)) return false;
    return !rows.empty();
}

bool SelectRows(SQLiteDB& db, const Spec& spec, SQLiteDB::Rows& rows, std::string& err)
{
    std::string sql = "SELECT \"" + std::string(spec.keyCol) + "\",\"" + std::string(spec.nameCol) + "\"";
    for (int i = 0; i < spec.colCount; ++i)
        sql += ",\"" + std::string(spec.cols[i]) + "\"";
    if (spec.rowBlob)
        sql += ",\"" + std::string(kVaultColumn) + "\"";
    sql += " FROM \"" + std::string(spec.table) + "\"";

    if (!db.Query(sql, rows))
    {
        if (db.LastError().find("no such table") != std::string::npos) { rows.clear(); return true; }
        err = "读取表「" + std::string(spec.table) + "」失败: " + db.LastError();
        return false;
    }
    return true;
}

std::string KeyOf(const SQLiteDB::Row& row, const Spec& spec)
{
    SQLiteDB::Row::const_iterator it = row.find(spec.keyCol);
    return (it == row.end()) ? std::string() : KeyTextOf(it->second);
}

std::string NameOf(const SQLiteDB::Row& row, const Spec& spec)
{
    SQLiteDB::Row::const_iterator it = row.find(spec.nameCol);
    if (it == row.end()) return std::string("?");
    const std::string s = SQLiteDB::ToString(it->second);
    return s.empty() ? std::string("?") : s;
}

bool RowBlobOf(const SQLiteDB::Row& row, SQLiteDB::Blob& out)
{
    SQLiteDB::Row::const_iterator it = row.find(kVaultColumn);
    if (it == row.end()) return false;
    if (std::holds_alternative<std::monostate>(it->second)) return false;
    out = SQLiteDB::ToBlob(it->second);
    return !out.empty();
}

bool SealToBlob(const std::string& aad, const std::string& plain, SQLiteDB::Blob& blob, std::string& err)
{
    std::vector<uint8_t> nonce;
    if (!RandomBytes(nonce, 12)) { err = "生成 nonce 失败"; return false; }

    std::string ct;
    std::vector<uint8_t> tag;
    if (!AesGcmEncrypt(g_key, nonce, aad, plain, ct, tag))
    {
        err = "保险箱加密失败";
        return false;
    }

    blob.clear();
    blob.reserve(4 + 1 + 12 + 16 + ct.size());
    for (int i = 0; i < 4; ++i) blob.push_back((unsigned char)kMagic[i]);
    blob.push_back(1);
    blob.insert(blob.end(), nonce.begin(), nonce.end());
    blob.insert(blob.end(), tag.begin(), tag.end());
    blob.insert(blob.end(), (const unsigned char*)ct.data(), (const unsigned char*)ct.data() + ct.size());
    return true;
}

bool UnsealFromBlob(const std::string& aad, const SQLiteDB::Blob& blob, std::string& plain)
{
    if (blob.size() < 4 + 1 + 12 + 16) return false;
    if (std::memcmp(&blob[0], kMagic, 4) != 0) return false;
    if (blob[4] != 1) return false;

    std::vector<uint8_t> nonce(blob.begin() + 5, blob.begin() + 17);
    std::vector<uint8_t> tag(blob.begin() + 17, blob.begin() + 33);
    const std::string ct((const char*)&blob[33], blob.size() - 33);
    return AesGcmDecrypt(g_key, nonce, aad, ct, tag, plain);
}

bool ShadowGet(SQLiteDB& db, const char* table, SQLiteDB::Blob& blob, bool& found, std::string& err)
{
    found = false;
    if (!TableExists(db, kShadowTable)) return true;

    SQLiteDB::Params p;
    p.push_back(std::string(table));
    SQLiteDB::Rows rows;
    if (!db.Query("SELECT \"" + std::string(kVaultColumn) + "\" FROM \"" + std::string(kShadowTable) +
                  "\" WHERE \"表名\" = ?", p, rows))
    {
        err = "读取 _影子 失败: " + db.LastError();
        return false;
    }
    if (rows.empty()) return true;

    SQLiteDB::Row::const_iterator it = rows[0].find(kVaultColumn);
    if (it == rows[0].end() || std::holds_alternative<std::monostate>(it->second)) return true;

    blob = SQLiteDB::ToBlob(it->second);
    found = !blob.empty();
    return true;
}

bool ShadowPut(SQLiteDB& db, const char* table, const SQLiteDB::Blob& blob, std::string& err)
{
    SQLiteDB::Params p;
    p.push_back(std::string(table));
    p.push_back(blob);
    if (!db.Execute("INSERT OR REPLACE INTO \"" + std::string(kShadowTable) +
                    "\"(\"表名\",\"" + std::string(kVaultColumn) + "\") VALUES(?,?)", p))
    {
        err = "写入 _影子 失败: " + db.LastError();
        return false;
    }
    return true;
}

// 按快照值回写明文列（数值列，角色用）
bool WriteRowBackNums(SQLiteDB& db, const Spec& spec, const std::string& key,
                      const std::vector<long long>& vals, std::string& err)
{
    std::string sql = "UPDATE \"" + std::string(spec.table) + "\" SET ";
    SQLiteDB::Params p;
    for (int i = 0; i < spec.colCount; ++i)
    {
        if (i) sql += ',';
        sql += "\"" + std::string(spec.cols[i]) + "\" = ?";
        p.push_back((long long)vals[i]);
    }
    sql += " WHERE \"" + std::string(spec.keyCol) + "\" = ?";
    p.push_back(key);

    if (!db.Execute(sql, p))
    {
        err = "回写表「" + std::string(spec.table) + "」失败: " + db.LastError();
        return false;
    }
    return true;
}

// 按快照 token 回写（数值 / 文本 / blob 三种列都支持）
bool WriteRowBack(SQLiteDB& db, const Spec& spec, const std::string& key,
                  const std::vector<std::string>& toks, std::string& err)
{
    std::string sql = "UPDATE \"" + std::string(spec.table) + "\" SET ";
    SQLiteDB::Params p;

    for (int i = 0; i < spec.colCount; ++i)
    {
        if (i >= (int)toks.size()) break;            // 老快照没这一列：不动它
        if (i) sql += ',';
        sql += "\"" + std::string(spec.cols[i]) + "\" = ?";

        const std::string& tok = toks[i];
        if (spec.kinds[i] == K_NUM)
        {
            p.push_back((long long)std::strtoll(tok.c_str(), nullptr, 10));
        }
        else
        {
            std::string raw;
            if (!HexToBytes(tok.size() && tok[0] == '#' ? tok.substr(1) : std::string(), raw))
            {
                err = "回写表「" + std::string(spec.table) + "」失败: 快照值不是合法 hex";
                return false;
            }
            if (spec.kinds[i] == K_BLOB)
            {
                SQLiteDB::Blob b(raw.begin(), raw.end());
                p.push_back(b);
            }
            else
            {
                p.push_back(raw);
            }
        }
    }

    if (sql == "UPDATE \"" + std::string(spec.table) + "\" SET ")
        return true;                                 // 老快照一列都没有，不用回写

    sql += " WHERE \"" + std::string(spec.keyCol) + "\" = ?";
    p.push_back(key);

    if (!db.Execute(sql, p))
    {
        err = "回写表「" + std::string(spec.table) + "」失败: " + db.LastError();
        return false;
    }
    return true;
}

bool DeleteRowByKey(SQLiteDB& db, const Spec& spec, const std::string& key, std::string& err)
{
    SQLiteDB::Params p;
    p.push_back(key);
    if (!db.Execute("DELETE FROM \"" + std::string(spec.table) + "\" WHERE \"" +
                    std::string(spec.keyCol) + "\" = ?", p))
    {
        err = "删除表「" + std::string(spec.table) + "」的可疑行失败: " + db.LastError();
        return false;
    }
    return true;
}

bool WriteRoleBlob(SQLiteDB& db, long long roleId, const SQLiteDB::Blob& blob, std::string& err)
{
    SQLiteDB::Params p;
    p.push_back(blob);
    p.push_back((long long)roleId);
    if (!db.Execute("UPDATE \"角色\" SET \"" + std::string(kVaultColumn) + "\" = ? WHERE \"id\" = ?", p))
    {
        err = "写入角色保险箱失败: " + db.LastError();
        return false;
    }
    return true;
}

// ---------------------------------------------------------------- 角色（列内密文）

bool SealRole(SQLiteDB& db, const Spec& spec, const SQLiteDB::Row& row, const std::string& plain, std::string& err)
{
    const long long id = SQLiteDB::ToInt64(row.find("id")->second, 0);
    SQLiteDB::Blob blob;
    if (!SealToBlob(AadRowLegacy(id), plain, blob, err)) return false;
    if (!WriteRoleBlob(db, id, blob, err)) return false;
    g_lastPlain["角色|" + std::to_string(id)] = plain;
    return true;
}

bool RestoreRole(SQLiteDB& db, const Spec& spec, bool trustPlain, std::string& err)
{
    SQLiteDB::Rows rows;
    if (!SelectRows(db, spec, rows, err)) return false;

    for (size_t i = 0; i < rows.size(); ++i)
    {
        const SQLiteDB::Row& row = rows[i];
        const long long id = SQLiteDB::ToInt64(row.find("id")->second, 0);
        const std::string name = NameOf(row, spec);
        const std::string plain = BuildRowPlain(id, row, spec);

        SQLiteDB::Blob blob;
        if (!RowBlobOf(row, blob))
        {
            if (g_bootstrap || trustPlain || ArchiveGuard::InResignMode())
            {
                if (!SealRole(db, spec, row, plain, err)) return false;
                Log("[SECURITY] 角色「%s」已建立数值保险箱\n", name.c_str());
                continue;
            }
            err = "角色「" + name + "」缺少数值保险箱，拒绝载入（保险箱被删过）";
            Log("[SECURITY] 角色「%s」保险箱缺失，拒绝载入\n", name.c_str());
            return false;
        }

        std::string vaultPlain;
        const bool okNew = UnsealFromBlob(AadRowNew("角色", std::to_string(id)), blob, vaultPlain);
        const bool okOld = okNew ? true : UnsealFromBlob(AadRowLegacy(id), blob, vaultPlain);
        if (!okOld)
        {
#ifdef GDXY2_ENABLE_RESIGN
            if (ArchiveGuard::InResignMode())
            {
                if (!SealRole(db, spec, row, plain, err)) return false;
                Log("[SECURITY] --resign：角色「%s」保险箱已按当前明文重建\n", name.c_str());
                continue;
            }
#endif
            err = "存档: " + g_dbPath + "\n角色「" + name + "」的数值保险箱是坏的"
                  "（密文被改过，或密钥不对）" + std::string(GDXY2_RESIGN_HINT);
            Log("[SECURITY] 角色「%s」保险箱无法解密，拒绝载入\n", name.c_str());
            return false;
        }

        long long rid = 0;
        std::map<std::string, long long> vaultVals, plainVals;
        ParseRowPlain(vaultPlain, rid, vaultVals);
        ParseRowPlain(plain, rid, plainVals);

        std::vector<long long> a, b;
        for (int c = 0; c < spec.colCount; ++c)
        {
            std::map<std::string, long long>::const_iterator ia = vaultVals.find(spec.cols[c]);
            std::map<std::string, long long>::const_iterator ib = plainVals.find(spec.cols[c]);
            a.push_back(ia == vaultVals.end() ? 0 : ia->second);
            b.push_back(ib == plainVals.end() ? 0 : ib->second);
        }
        const std::string diff = DiffNums(spec, a, b);

        if (trustPlain || ArchiveGuard::InResignMode())
        {
            if (!SealRole(db, spec, row, plain, err)) return false;
            if (!diff.empty())
                Log("[SECURITY] 角色「%s」按明文重封保险箱（上次异常退出 / 开发者重签）：%s\n",
                    name.c_str(), diff.c_str());
        }
        else if (!diff.empty())
        {
            if (!WriteRowBackNums(db, spec, std::to_string(id), a, err)) return false;
            g_lastPlain["角色|" + std::to_string(id)] = plain;   // 库里已改成密文值，明文串即密文串
            Log("[SECURITY] 角色「%s」明文数值被外部修改，已按保险箱回写：%s\n", name.c_str(), diff.c_str());
        }
        else
        {
            g_lastPlain["角色|" + std::to_string(id)] = plain;
        }
    }
    return true;
}

// ---------------------------------------------------------------- 其他表（整表快照）

bool RestoreTable(SQLiteDB& db, const Spec& spec, bool trustPlain, std::string& err)
{
    SQLiteDB::Rows rows;
    if (!SelectRows(db, spec, rows, err)) return false;

    const std::string plainNow  = BuildTablePlain(spec, rows);
    const std::string maskedNow = MaskBlobTokens(spec, plainNow);
    const std::string cacheKey  = std::string(spec.table) + "|";

    const bool rebuilding = trustPlain || ArchiveGuard::InResignMode();
    // 本版才纳入托管的表（账户/任务/好友/帮派）：老档里没有它的密文是正常的，
    // 但只在这份档确实还没迁移过、且本次整库指纹完全对得上（库可信）时才建档
    const bool newTableOk = (spec.prevColCount == 0) && g_specUpgraded &&
                            ArchiveGuard::LastLoadWasStrict();

    SQLiteDB::Blob blob;
    bool found = false;
    if (!ShadowGet(db, spec.table, blob, found, err)) return false;

    // ---- 没有密文 ----
    if (!found)
    {
        if (rows.empty())
        {
            g_lastPlain[cacheKey] = maskedNow;   // 空表，等有数据再建档
            g_lastFull[cacheKey]  = plainNow;
            return true;
        }
        if (g_bootstrap || rebuilding || newTableOk)
        {
            SQLiteDB::Blob out;
            if (!SealToBlob(AadTable(spec.table), plainNow, out, err)) return false;
            if (!ShadowPut(db, spec.table, out, err)) return false;
            g_lastPlain[cacheKey] = maskedNow;
            g_lastFull[cacheKey]  = plainNow;
            Log("[SECURITY] 表「%s」已建立数值保险箱（%d 行）\n", spec.table, (int)rows.size());
            return true;
        }
        err = "表「" + std::string(spec.table) + "」有 " + std::to_string(rows.size()) +
              " 行数据，但数值保险箱不见了，拒绝载入（保险箱被删过）";
        Log("[SECURITY] 表「%s」保险箱缺失，拒绝载入\n", spec.table);
        return false;
    }

    // ---- 有密文：先解密 ----
    std::string vaultPlain;
    if (!UnsealFromBlob(AadTable(spec.table), blob, vaultPlain))
    {
#ifdef GDXY2_ENABLE_RESIGN
        if (ArchiveGuard::InResignMode())
        {
            SQLiteDB::Blob out;
            if (!SealToBlob(AadTable(spec.table), plainNow, out, err)) return false;
            if (!ShadowPut(db, spec.table, out, err)) return false;
            g_lastPlain[cacheKey] = maskedNow;
            g_lastFull[cacheKey]  = plainNow;
            Log("[SECURITY] --resign：表「%s」保险箱已按当前明文重建\n", spec.table);
            return true;
        }
#endif
        err = "存档: " + g_dbPath + "\n表「" + std::string(spec.table) +
              "」的数值保险箱是坏的（密文被改过，或密钥不对）" + std::string(GDXY2_RESIGN_HINT);
        Log("[SECURITY] 表「%s」保险箱无法解密，拒绝载入\n", spec.table);
        return false;
    }

    std::map<std::string, std::vector<std::string> > snap;
    int snapCols = 0;
    if (!ParseTablePlain(spec, vaultPlain, snap, snapCols))
    {
        err = "表「" + std::string(spec.table) + "」的保险箱内容格式异常，拒绝载入";
        Log("[SECURITY] 表「%s」保险箱格式异常，拒绝载入\n", spec.table);
        return false;
    }

    // 密文的托管列数只可能是「当前规格」或「上一版规格」
    if (snapCols != spec.colCount && snapCols != spec.prevColCount)
    {
        err = "存档: " + g_dbPath + "\n表「" + std::string(spec.table) + "」的保险箱托管了 " +
              std::to_string(snapCols) + " 列，本程序认的是 " + std::to_string(spec.colCount) +
              " 列（上一版是 " + std::to_string(spec.prevColCount) + " 列），拒绝载入（存档被退回旧版本了？）";
        Log("[SECURITY] 表「%s」保险箱列数对不上（%d / 本版 %d / 上一版 %d），拒绝载入\n",
            spec.table, snapCols, spec.colCount, spec.prevColCount);
        return false;
    }

    // 上一版规格封的档：只有「这份档确实还没迁移过」才放行，而且老列依旧严格比对
    const bool migrating = (snapCols != spec.colCount);
    if (migrating && !g_specUpgraded && !rebuilding)
    {
        err = "存档: " + g_dbPath + "\n表「" + std::string(spec.table) + "」的保险箱还是旧版本（" +
              std::to_string(snapCols) + " 列），但本机档已标记为已升级，拒绝载入";
        Log("[SECURITY] 表「%s」保险箱版本倒退，拒绝载入\n", spec.table);
        return false;
    }

    // 迁移（扩列）时也要严格校验老列：只对「快照里没有的新列」放行，老列被改照样回写。
    // 只有「信任明文」的场景（上次异常退出 / 开发者重签）才整个放行。
    const bool strict = !rebuilding;
    bool changed = false;

    // 库里多出来的行（游戏外刷的物品/召唤兽/任务） -> 删
    for (size_t i = 0; i < rows.size(); ++i)
    {
        const std::string key = KeyOf(rows[i], spec);
        if (snap.find(key) != snap.end()) continue;

        if (strict)
        {
            if (!DeleteRowByKey(db, spec, key, err)) return false;
            Log("[SECURITY] 表「%s」出现外部新增行「%s」，已删除\n",
                spec.table, NameOf(rows[i], spec).c_str());
            changed = true;
        }
    }

    // 两边都有的行：比 token，不一致就回写
    for (size_t i = 0; i < rows.size(); ++i)
    {
        const std::string key = KeyOf(rows[i], spec);
        std::map<std::string, std::vector<std::string> >::const_iterator it = snap.find(key);
        if (it == snap.end()) continue;                  // 上面已处理

        const std::vector<std::string> cur = RowTokens(rows[i], spec);
        const std::string diff = DiffTokens(spec, it->second, cur);
        if (diff.empty()) continue;

        if (strict)
        {
            if (!WriteRowBack(db, spec, key, it->second, err)) return false;
            Log("[SECURITY] 表「%s」行「%s」被外部修改，已按保险箱回写：%s\n",
                spec.table, NameOf(rows[i], spec).c_str(), diff.c_str());
            changed = true;
        }
        else
        {
            Log("[SECURITY] 表「%s」行「%s」按明文重封（%s）：%s\n",
                spec.table, NameOf(rows[i], spec).c_str(),
                migrating ? "托管规格升级" : "上次异常退出 / 开发者重签", diff.c_str());
            changed = true;
        }
    }

    // 快照里还在、库里没有的行（玩家删了自己的东西）：无法完整还原，只记一笔
    if (strict)
    {
        for (std::map<std::string, std::vector<std::string> >::const_iterator it = snap.begin();
             it != snap.end(); ++it)
        {
            if (rows.size() == 0) break;
            bool found2 = false;
            for (size_t i = 0; i < rows.size(); ++i)
                if (KeyOf(rows[i], spec) == it->first) { found2 = true; break; }
            if (!found2)
                Log("[SECURITY] 表「%s」少了快照里的一行（%s），无法还原\n",
                    spec.table, it->first.c_str());
        }
    }

    // 重新封存（库里现在是干净状态 / 规格升级 / 上次异常退出）
    if (changed || rebuilding || migrating)
    {
        SQLiteDB::Rows after;
        if (!SelectRows(db, spec, after, err)) return false;
        const std::string plainAfter  = BuildTablePlain(spec, after);
        const std::string maskedAfter = MaskBlobTokens(spec, plainAfter);

        SQLiteDB::Blob out;
        if (!SealToBlob(AadTable(spec.table), plainAfter, out, err)) return false;
        if (!ShadowPut(db, spec.table, out, err)) return false;
        g_lastPlain[cacheKey] = maskedAfter;
        g_lastFull[cacheKey]  = plainAfter;

        if (migrating)
            Log("[SECURITY] 表「%s」保险箱已按新规格重封（%d 列）\n", spec.table, spec.colCount);
    }
    else
    {
        g_lastPlain[cacheKey] = maskedNow;
        g_lastFull[cacheKey]  = plainNow;
    }
    return true;
}

} // namespace

// ============================================================================

namespace SecretVault
{

const char* ProtectedColumnsText()
{
    static std::string s;
    if (!s.empty()) return s.c_str();
    for (int i = 0; i < kSpecCount; ++i)
    {
        if (i) s += " / ";
        s += kSpecs[i].table;
        s += ":";
        for (int c = 0; c < kSpecs[i].colCount; ++c)
        {
            if (c) s += ",";
            s += kSpecs[i].cols[c];
        }
    }
    return s.c_str();
}

bool Init(const std::string& dbPath, std::string& err)
{
    g_dbPath    = dbPath;
    g_armed     = false;
    g_keyReady  = false;
    g_bootstrap = false;
    g_lastPlain.clear();
    g_lastFull.clear();
    g_lastTickMs = 0;

    SQLiteDB db;
    if (!db.Open(dbPath))
    {
        err = "打开存档失败（保险箱初始化）: " + db.LastError();
        return false;
    }

    bool upgraded = false;

    // 角色：补一列
    if (!ColumnExists(db, "角色", kVaultColumn))
    {
        if (!db.Execute("ALTER TABLE \"角色\" ADD COLUMN \"" + std::string(kVaultColumn) + "\" blob"))
        {
            err = "为「角色」表添加 保险箱 列失败: " + db.LastError();
            db.Close();
            return false;
        }
        upgraded = true;
        Log("[SECURITY] 「角色」表已升级：新增数值保险箱列\n");
    }

    // 其他表：建 _影子 表
    if (!TableExists(db, kShadowTable))
    {
        if (!db.Execute("CREATE TABLE \"" + std::string(kShadowTable) + "\" ( \"表名\" TEXT PRIMARY KEY, \"" +
                        std::string(kVaultColumn) + "\" BLOB )"))
        {
            err = "创建 _影子 表失败: " + db.LastError();
            db.Close();
            return false;
        }
        upgraded = true;
        Log("[SECURITY] 已创建 _影子 表（数值保险箱表级密文）\n");
    }

    // 有没有已经建过保险箱（决定「密钥缺失能否重建」）
    bool anyVault = false;
    {
        SQLiteDB::Rows rows;
        if (db.Query("SELECT \"id\",\"" + std::string(kVaultColumn) + "\" FROM \"角色\"", rows))
        {
            for (size_t i = 0; i < rows.size(); ++i)
            {
                SQLiteDB::Row::const_iterator it = rows[i].find(kVaultColumn);
                if (it != rows[i].end() && !std::holds_alternative<std::monostate>(it->second) &&
                    !SQLiteDB::ToBlob(it->second).empty())
                {
                    anyVault = true;
                    break;
                }
            }
        }
        if (!anyVault)
        {
            SQLiteDB::Rows srows;
            if (db.Query("SELECT \"表名\" FROM \"" + std::string(kShadowTable) + "\"", srows) && !srows.empty())
                anyVault = true;
        }
    }
    g_bootstrap = !anyVault;

    db.Close();

    if (upgraded)
    {
        // 结构变了（整库摘要跟着变），立刻重签一次
        std::string signErr;
        ArchiveGuard::FlushNow(&signErr);
    }

    if (!LoadOrCreateKey(dbPath, !anyVault, err)) return false;

    // 本机这份档的托管规格世代和当前程序不一致 -> 本次允许迁移一次（迁移后写回世代）
    g_specUpgraded = (g_keyGen != SpecGen());
    if (g_specUpgraded)
        Log("[SECURITY] 保险箱托管规格需要迁移：存档世代「%s」，当前「%s」\n",
            g_keyGen.empty() ? "无" : g_keyGen.c_str(), SpecGen().c_str());

    return true;
}

bool Restore(const std::string& dbPath, bool plainTrusted, std::string& err)
{
    if (!g_keyReady)
    {
        err = "保险箱密钥未就绪，无法校验存档数值";
        return false;
    }

    SQLiteDB db;
    if (!db.Open(dbPath))
    {
        err = "打开存档失败（保险箱校验）: " + db.LastError();
        return false;
    }

    for (int i = 0; i < kSpecCount; ++i)
    {
        const bool ok = kSpecs[i].rowBlob
                      ? RestoreRole(db, kSpecs[i], plainTrusted, err)
                      : RestoreTable(db, kSpecs[i], plainTrusted, err);
        if (!ok) { db.Close(); return false; }
    }

    db.Close();
    g_armed = true;

    // 迁移完成：把托管规格世代写回 .vault.key，下次启动就没有迁移窗口了
    if (g_specUpgraded)
    {
        std::string e;
        if (!WriteVaultKeyFile(VaultKeyPath(dbPath), SpecGen(), e))
        {
            Log("[SECURITY] 保险箱规格世代写回失败（下次启动会再迁移一次）: %s\n", e.c_str());
        }
        else
        {
            g_keyGen = SpecGen();
            g_specUpgraded = false;
            Log("[SECURITY] 保险箱托管规格已升级完成（%s）\n", g_keyGen.c_str());
        }
    }
    return true;
}

void Tick()
{
    if (!g_armed || !g_keyReady) return;

    const uint64_t now = NowMs();
    if (now - g_lastTickMs < kTickIntervalMs) return;
    g_lastTickMs = now;

    SQLiteDB db;
    if (!db.Open(g_dbPath)) return;

    std::string err;
    for (int s = 0; s < kSpecCount; ++s)
    {
        const Spec& spec = kSpecs[s];
        SQLiteDB::Rows rows;
        if (!SelectRows(db, spec, rows, err)) continue;

        if (spec.rowBlob)
        {
            for (size_t i = 0; i < rows.size(); ++i)
            {
                const long long id = SQLiteDB::ToInt64(rows[i].find("id")->second, 0);
                const std::string plain = BuildRowPlain(id, rows[i], spec);
                const std::string cacheKey = "角色|" + std::to_string(id);

                std::map<std::string, std::string>::const_iterator it = g_lastPlain.find(cacheKey);
                if (it != g_lastPlain.end() && it->second == plain) continue;

                if (SealRole(db, spec, rows[i], plain, err))
                    Log("[SECURITY] 角色「%s」数值已变化，保险箱重新封存\n", NameOf(rows[i], spec).c_str());
            }
        }
        else
        {
            // Tick 只比「去掉 blob」的快照：blob 里装着经验/装备/任务进度，游戏一跑就变，
            // 不能每 2 秒重封一次整库；blob 留到退出时统一封存
            const std::string full   = BuildTablePlain(spec, rows);
            const std::string masked = MaskBlobTokens(spec, full);
            const std::string cacheKey = std::string(spec.table) + "|";
            std::map<std::string, std::string>::const_iterator it = g_lastPlain.find(cacheKey);
            if (it != g_lastPlain.end() && it->second == masked) continue;

            SQLiteDB::Blob out;
            if (SealToBlob(AadTable(spec.table), full, out, err) && ShadowPut(db, spec.table, out, err))
            {
                g_lastPlain[cacheKey] = masked;
                g_lastFull[cacheKey]  = full;
                Log("[SECURITY] 表「%s」数值已变化，保险箱重新封存\n", spec.table);
            }
        }
    }

    db.Close();
}

bool FlushNow(std::string* err)
{
    if (!g_armed || !g_keyReady) return true;

    SQLiteDB db;
    if (!db.Open(g_dbPath))
    {
        if (err) *err = "打开存档失败: " + db.LastError();
        return false;
    }

    std::string e;
    bool ok = true;

    for (int s = 0; s < kSpecCount && ok; ++s)
    {
        const Spec& spec = kSpecs[s];
        SQLiteDB::Rows rows;
        if (!SelectRows(db, spec, rows, e)) { ok = false; break; }

        if (spec.rowBlob)
        {
            for (size_t i = 0; i < rows.size(); ++i)
            {
                const long long id = SQLiteDB::ToInt64(rows[i].find("id")->second, 0);
                const std::string plain = BuildRowPlain(id, rows[i], spec);
                const std::string cacheKey = "角色|" + std::to_string(id);
                std::map<std::string, std::string>::const_iterator it = g_lastPlain.find(cacheKey);
                if (it != g_lastPlain.end() && it->second == plain) continue;
                if (!SealRole(db, spec, rows[i], plain, e)) { ok = false; break; }
            }
        }
        else
        {
            // 退出时按「完整快照」比对：blob 变了也要封存（这就是正常退出时的 blob 存档时刻）
            const std::string full = BuildTablePlain(spec, rows);
            const std::string masked = MaskBlobTokens(spec, full);
            const std::string cacheKey = std::string(spec.table) + "|";
            std::map<std::string, std::string>::const_iterator it = g_lastFull.find(cacheKey);
            if (it != g_lastFull.end() && it->second == full) continue;

            SQLiteDB::Blob out;
            if (!SealToBlob(AadTable(spec.table), full, out, e) || !ShadowPut(db, spec.table, out, e))
            {
                ok = false;
                break;
            }
            g_lastPlain[cacheKey] = masked;
            g_lastFull[cacheKey]  = full;
        }
    }

    db.Close();
    if (!ok && err) *err = e;
    return ok;
}

} // namespace SecretVault
