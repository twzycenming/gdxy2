// ============================================================================
//  GameData.cpp -- 加密数据表加载器（INCG v4）
//
//  文件布局（与 tools/inc加密/inc批量转二进制.py 完全一致）：
//    MAGIC "INCG"(4) | VERSION(1) | nonce(12) | tag(16) | 密文 | Ed25519 签名(64)
//    签名内容 = SHA256(MAGIC|VERSION|nonce|tag|密文)
//    密文 = AES-256-GCM( 容器 )
//    容器 = u32 表数 × ( u16 名长 + 名 + 节点树 )
//
//  节点树：0=数组 1=int64 2=double 3=字符串 4=标识符 5=空
// ============================================================================

#include "core/GameData.hpp"

extern "C"
{
#include "tweetnacl.h"
}

#include <windows.h>
#include <bcrypt.h>

#include <cstdio>
#include <cstring>
#include <map>

#if defined(GDXY2_IOS)
#include <mach-o/dyld.h>
#endif


namespace GameData
{
namespace
{

const char    kMagic[4] = { 'I', 'N', 'C', 'G' };
const uint8_t kVersion  = 4;
const long    kHeaderLen = 4 + 1 + 12 + 16;
const long    kSigLen    = 64;

// 与 tools/inc加密/inc批量转二进制.py 的 SIGN_PRIVATE_HEX 成对（只放公钥）
const uint8_t kSignPub[32] = {
    0xf4, 0x1b, 0x4e, 0x04, 0xa1, 0x13, 0xb2, 0xc3,
    0xd9, 0xd3, 0x79, 0x7f, 0x3b, 0xd8, 0xa9, 0x9e,
    0x46, 0x58, 0x31, 0x1a, 0x2b, 0xa1, 0x52, 0xaa,
    0xc7, 0x5d, 0xaf, 0x89, 0xc5, 0x44, 0x08, 0xda
};

struct TableEntry
{
    std::string name;
    Node        root;
};

typedef std::map<std::string, std::vector<TableEntry> > CacheMap;

CacheMap& Cache()
{
    static CacheMap c;
    return c;
}

std::string& LastErrorRef()
{
    static std::string s;
    return s;
}

std::vector<std::string>& ErrorList()
{
    static std::vector<std::string> v;
    return v;
}

void Fail(const std::string& msg)
{
    LastErrorRef() = msg;
    std::vector<std::string>& all = ErrorList();
    if (all.size() < 200) all.push_back(msg);
    OutputDebugStringA(("[GameData] " + msg + "\n").c_str());
    std::fprintf(stderr, "[GameData] %s\n", msg.c_str());
}

// ==================== SHA-256 ====================

struct SHA256
{
    uint32_t h[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                      0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
    uint8_t  buf[64]; size_t buflen = 0; uint64_t total = 0;

    static uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

    void block(const uint8_t* p)
    {
        static const uint32_t K[64] = {
            0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
            0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
            0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
            0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
            0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
            0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
            0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
            0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2 };
        uint32_t w[64];
        for (int i = 0; i < 16; i++)
            w[i] = (uint32_t)p[4*i] << 24 | (uint32_t)p[4*i+1] << 16 | (uint32_t)p[4*i+2] << 8 | p[4*i+3];
        for (int i = 16; i < 64; i++)
        {
            uint32_t s0 = rotr(w[i-15], 7) ^ rotr(w[i-15], 18) ^ (w[i-15] >> 3);
            uint32_t s1 = rotr(w[i-2], 17) ^ rotr(w[i-2], 19) ^ (w[i-2] >> 10);
            w[i] = w[i-16] + s0 + w[i-7] + s1;
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; i++)
        {
            uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            uint32_t ch = (e & f) ^ ((~e) & g);
            uint32_t t1 = hh + S1 + ch + K[i] + w[i];
            uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            uint32_t t2 = S0 + ((a & b) ^ (a & c) ^ (b & c));
            hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d; h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=hh;
    }

    void update(const uint8_t* p, size_t n)
    {
        total += n;
        while (n)
        {
            size_t take = (64 - buflen < n) ? 64 - buflen : n;
            std::memcpy(buf + buflen, p, take);
            buflen += take; p += take; n -= take;
            if (buflen == 64) { block(buf); buflen = 0; }
        }
    }

    void final(uint8_t out[32])
    {
        uint64_t bits = total * 8;
        uint8_t pad = 0x80; update(&pad, 1);
        uint8_t z = 0;
        while (buflen != 56) update(&z, 1);
        uint8_t lb[8];
        for (int i = 0; i < 8; i++) lb[i] = (uint8_t)(bits >> (56 - 8 * i));
        update(lb, 8);
        for (int i = 0; i < 8; i++)
        {
            out[4*i]   = (uint8_t)(h[i] >> 24);
            out[4*i+1] = (uint8_t)(h[i] >> 16);
            out[4*i+2] = (uint8_t)(h[i] >> 8);
            out[4*i+3] = (uint8_t)h[i];
        }
    }
};

// ==================== 路径 ====================

std::string ExeDir()
{
    char buf[MAX_PATH] = { 0 };
    if (GetModuleFileNameA(nullptr, buf, MAX_PATH) == 0) return std::string();
    std::string s(buf);
    size_t p = s.find_last_of("\\/");
    return (p == std::string::npos) ? std::string() : s.substr(0, p);
}

std::vector<std::string> CandidatePaths(const char* datName)
{
    std::vector<std::string> out;
    std::string name(datName);
    if (name.size() < 4 || name.substr(name.size() - 4) != ".dat")
        name += ".dat";

#if defined(GDXY2_IOS)
    // iOS：各个 *.inc 里的表都是「全局对象」，在 main() 之前就构造完了，
    //   而 gdxy2_ios_prepare() 要等 main() 才把 cwd 切到可写目录。
    //   所以静态初始化阶段用相对路径 "data/tables/xxx.dat" 一定找不到（那时 cwd 是 "/"），
    //   表会被当成"空表"缓存一辈子 —— 表现出来就是：地图名空白、进地图没音乐、
    //   地图固定 NPC 全消失、装备栏 0 部位。
    //   这里补一条不依赖 cwd 的候选：<gdxy2.app>/data/tables/（包里一直带着）。
    {
        char exeBuf[4096];
        uint32_t sz = (uint32_t)sizeof(exeBuf);
        if (_NSGetExecutablePath(exeBuf, &sz) == 0)
        {
            std::string exe(exeBuf);
            const size_t p = exe.find_last_of('/');
            if (p != std::string::npos)
                out.push_back(exe.substr(0, p) + "/data/tables/" + name);
        }
    }
#endif

    const char* env = std::getenv("GDXY2_TABLE_DIR");
    if (env && *env)
    {
        std::string d(env);
        if (!d.empty() && d.back() != '\\' && d.back() != '/') d += '/';
        out.push_back(d + name);
    }
    // 统一用 '/' 拼路径：Windows 的 fopen 同样认正斜杠，安卓侧只认这个。
    std::string exe = ExeDir();
    if (!exe.empty()) out.push_back(exe + "/data/tables/" + name);
    out.push_back("data/tables/" + name);
    out.push_back("data/tables/" + name);
    return out;
}

// ==================== 节点解析 ====================

bool ReadNode(const uint8_t*& p, const uint8_t* end, Node& out, int depth, std::string& err)
{
    if (depth > 32) { err = "节点嵌套过深"; return false; }
    if (p >= end)   { err = "节点数据截断"; return false; }

    const uint8_t kind = *p++;
    out.kind = kind;

    switch (kind)
    {
    case NodeArray:
    {
        if (end - p < 4) { err = "数组长度越界"; return false; }
        uint32_t n = 0;
        std::memcpy(&n, p, 4); p += 4;
        if (n > 40000000u) { err = "数组长度异常"; return false; }
        out.arr.clear();
        out.arr.reserve(n);
        for (uint32_t k = 0; k < n; ++k)
        {
            Node child;
            if (!ReadNode(p, end, child, depth + 1, err)) return false;
            out.arr.push_back(std::move(child));
        }
        return true;
    }
    case NodeInt:
    {
        if (end - p < 8) { err = "整数字段越界"; return false; }
        int64_t v = 0;
        std::memcpy(&v, p, 8); p += 8;
        out.i = (long long)v;
        return true;
    }
    case NodeFloat:
    {
        if (end - p < 8) { err = "浮点字段越界"; return false; }
        double v = 0.0;
        std::memcpy(&v, p, 8); p += 8;
        out.f = v;
        return true;
    }
    case NodeString:
    case NodeIdent:
    {
        if (end - p < 4) { err = "字符串长度越界"; return false; }
        uint32_t n = 0;
        std::memcpy(&n, p, 4); p += 4;
        if ((uintptr_t)n > (uintptr_t)(end - p)) { err = "字符串内容越界"; return false; }
        out.s.assign((const char*)p, n);
        p += n;
        return true;
    }
    case NodeNull:
        return true;
    default:
        err = "未知节点类型";
        return false;
    }
}

bool ParseContainer(const std::vector<uint8_t>& raw, std::vector<TableEntry>& out, std::string& err)
{
    const uint8_t* p = raw.data();
    const uint8_t* end = raw.data() + raw.size();

    if (end - p < 4) { err = "容器头截断"; return false; }
    uint32_t count = 0;
    std::memcpy(&count, p, 4); p += 4;
    if (count == 0 || count > 4096) { err = "表数量异常"; return false; }

    out.clear();
    out.reserve(count);
    for (uint32_t t = 0; t < count; ++t)
    {
        if (end - p < 2) { err = "表名长度越界"; return false; }
        uint16_t nameLen = 0;
        std::memcpy(&nameLen, p, 2); p += 2;
        if ((uintptr_t)nameLen > (uintptr_t)(end - p)) { err = "表名越界"; return false; }

        TableEntry e;
        e.name.assign((const char*)p, nameLen);
        p += nameLen;

        if (!ReadNode(p, end, e.root, 0, err)) { err = "表 " + e.name + ": " + err; return false; }
        out.push_back(std::move(e));
    }
    return true;
}

// ==================== 文件加载 ====================

bool DecryptFile(const std::vector<uint8_t>& buf, std::vector<uint8_t>& plain, std::string& err)
{
    if (buf.size() < (size_t)(kHeaderLen + kSigLen)) { err = "文件太小 / 格式不对"; return false; }
    if (std::memcmp(buf.data(), kMagic, 4) != 0)      { err = "不是 INCG 文件（旧版或已损坏）"; return false; }
    if (buf[4] != kVersion)                           { err = "版本不匹配，请用最新工具重新转换"; return false; }

    const uint8_t* nonce = buf.data() + 5;
    const uint8_t* tag   = buf.data() + 17;
    const uint8_t* ct    = buf.data() + 33;
    const ULONG ctLen    = (ULONG)(buf.size() - 33 - kSigLen);
    const uint8_t* sig   = buf.data() + buf.size() - kSigLen;

    // ---- 验签 ----
    SHA256 sha;
    sha.update((const uint8_t*)kMagic, 4);
    sha.update(buf.data() + 4, 1);
    sha.update(nonce, 12);
    sha.update(tag, 16);
    sha.update(ct, ctLen);
    uint8_t digest[32];
    sha.final(digest);

    std::vector<uint8_t> sm(kSigLen + 32);
    std::memcpy(sm.data(), sig, kSigLen);
    std::memcpy(sm.data() + kSigLen, digest, 32);
    // 注意：crypto_sign_open 按 NaCl 约定会往 m 写入 smlen 字节（不是 32），
    // 所以接收缓冲区必须至少和 sm 一样大，否则会溢出到调用者栈帧（PC 上侥幸不炸，安卓必崩）。
    std::vector<uint8_t> recovered(sm.size());
    unsigned long long rlen = 0;
    int vok = crypto_sign_open(recovered.data(), &rlen, sm.data(), sm.size(), kSignPub);

    // 验签失败不直接返回：毒化密钥，patch 者只能拿到乱码
    uint8_t key[32];
    BuildPackKey(key);
    if (vok != 0)
        for (int i = 0; i < 32; i++)
            key[i] ^= (uint8_t)(0xA5 ^ (i * 0x31 + 7));

    // ---- AES-256-GCM 解密 ----
    BCRYPT_ALG_HANDLE hAlg = nullptr;
    BCRYPT_KEY_HANDLE hKey = nullptr;
    NTSTATUS st = BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_AES_ALGORITHM, nullptr, 0);
    if (st != 0) { err = "打开 AES 失败"; return false; }
    st = BCryptSetProperty(hAlg, BCRYPT_CHAINING_MODE,
                           (PUCHAR)BCRYPT_CHAIN_MODE_GCM, sizeof(BCRYPT_CHAIN_MODE_GCM), 0);
    if (st != 0) { BCryptCloseAlgorithmProvider(hAlg, 0); err = "设置 GCM 失败"; return false; }
    st = BCryptGenerateSymmetricKey(hAlg, &hKey, nullptr, 0, (PUCHAR)key, 32, 0);
    if (st != 0) { BCryptCloseAlgorithmProvider(hAlg, 0); err = "生成密钥对象失败"; return false; }

    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
    BCRYPT_INIT_AUTH_MODE_INFO(info);
    info.pbNonce = (PUCHAR)nonce;
    info.cbNonce = 12;
    info.pbTag   = (PUCHAR)tag;
    info.cbTag   = 16;

    plain.resize(ctLen);
    ULONG done = 0;
    st = BCryptDecrypt(hKey, (PUCHAR)ct, ctLen, &info, nullptr, 0, plain.data(), ctLen, &done, 0);
    BCryptDestroyKey(hKey);
    BCryptCloseAlgorithmProvider(hAlg, 0);
    if (st != 0) { err = "解密失败：密钥错误 / 签名无效 / 文件被篡改"; return false; }
    if (done != ctLen) { err = "解密长度不完整"; return false; }
    return true;
}

const std::vector<TableEntry>& LoadFile(const char* datName)
{
    CacheMap& cache = Cache();
    CacheMap::iterator it = cache.find(datName);
    if (it != cache.end()) return it->second;

    std::vector<TableEntry> empty;
    std::vector<std::string> paths = CandidatePaths(datName);

    std::vector<uint8_t> buf;
    std::string used;
    for (size_t i = 0; i < paths.size(); ++i)
    {
        FILE* f = std::fopen(paths[i].c_str(), "rb");
        if (!f) continue;
        std::fseek(f, 0, SEEK_END);
        long sz = std::ftell(f);
        std::fseek(f, 0, SEEK_SET);
        if (sz <= 0) { std::fclose(f); continue; }
        buf.resize((size_t)sz);
        size_t rd = std::fread(buf.data(), 1, (size_t)sz, f);
        std::fclose(f);
        if (rd != (size_t)sz) { buf.clear(); continue; }
        used = paths[i];
        break;
    }
    if (buf.empty())
    {
        Fail(std::string("找不到或读不出: ") + datName + ".dat（试过 " +
             std::to_string((int)paths.size()) + " 个路径）");
        cache[datName] = empty;
        return cache[datName];
    }

    std::vector<uint8_t> plain;
    std::string err;
    if (!DecryptFile(buf, plain, err))
    {
        Fail(std::string(datName) + ".dat (" + used + "): " + err);
        cache[datName] = empty;
        return cache[datName];
    }


    std::vector<TableEntry> tables;
    if (!ParseContainer(plain, tables, err))
    {
        Fail(std::string(datName) + ".dat: " + err);
        cache[datName] = empty;
        return cache[datName];
    }

    cache[datName] = std::move(tables);
    return cache[datName];
}

} // namespace

// ==================== 公开 API ====================

const Node& Node::At(int idx) const
{
    static const Node kEmpty;
    if (idx < 0 || idx >= (int)arr.size()) return kEmpty;
    return arr[idx];
}

long long Node::I64(long long def) const
{
    if (kind == NodeInt)   return i;
    if (kind == NodeFloat) return (long long)f;
    return def;
}

double Node::D(double def) const
{
    if (kind == NodeFloat) return f;
    if (kind == NodeInt)   return (double)i;
    return def;
}

bool Node::B(bool def) const
{
    if (kind == NodeInt)   return i != 0;
    if (kind == NodeFloat) return f != 0.0;
    return def;
}

const char* Node::S(const char* def) const
{
    if (kind == NodeString || kind == NodeIdent) return s.c_str();
    return def;
}

Rows::Rows(const char* datName, const char* tableName)
    : root(Table(datName, tableName))
{
}

const Node* Table(const char* datName, const char* tableName)
{
    if (!datName || !tableName) return nullptr;
    const std::vector<TableEntry>& tables = LoadFile(datName);
    for (size_t i = 0; i < tables.size(); ++i)
    {
        if (tables[i].name == tableName)
        {
            if (tables[i].root.kind != NodeArray)
            {
                Fail(std::string(datName) + ".dat 里的 " + tableName + " 不是表（不是数组）");
                return nullptr;
            }
            return &tables[i].root;
        }
    }
    Fail(std::string(datName) + ".dat 里没有表 " + tableName);
    return nullptr;
}

const char* LastError()
{
    return LastErrorRef().c_str();
}

std::string ErrorSummary(int maxItems)
{
    std::string s;
    std::vector<std::string>& all = ErrorList();
    for (size_t i = 0; i < all.size() && (int)i < maxItems; ++i)
    {
        s += "  - ";
        s += all[i];
        s += "\n";
    }
    return s;
}

// iOS 自检：真正去磁盘上把一张表读一遍（不吃缓存），把结果和用到的路径返回。
//   Fail() 只往 stderr/OutputDebugString 写，手机上收不到，所以这里给日志用。
std::string Diagnose(const char* datName)
{
    std::string name(datName ? datName : "");
    if (name.size() < 4 || name.substr(name.size() - 4) != ".dat") name += ".dat";

    std::vector<std::string> paths = CandidatePaths(datName);
    std::vector<uint8_t> buf;
    std::string used;
    for (size_t i = 0; i < paths.size(); ++i)
    {
        FILE* f = std::fopen(paths[i].c_str(), "rb");
        if (!f) continue;
        std::fseek(f, 0, SEEK_END);
        long sz = std::ftell(f);
        std::fseek(f, 0, SEEK_SET);
        if (sz > 0)
        {
            buf.resize((size_t)sz);
            if (std::fread(buf.data(), 1, (size_t)sz, f) == (size_t)sz) used = paths[i];
            else buf.clear();
        }
        std::fclose(f);
        if (!buf.empty()) break;
    }
    if (buf.empty())
        return name + " 读不到（试过 " + std::to_string((int)paths.size()) + " 个路径）";

    std::vector<uint8_t> plain;
    std::string err;
    if (!DecryptFile(buf, plain, err)) return name + " 解密失败: " + err + "  [" + used + "]";
    std::vector<TableEntry> tables;
    if (!ParseContainer(plain, tables, err)) return name + " 解析失败: " + err;
    return name + " OK 表数=" + std::to_string((int)tables.size()) + "  [" + used + "]";
}

int LoadedFileCount()
{
    return (int)Cache().size();
}

void PrintErrors()
{
    std::vector<std::string>& all = ErrorList();
    for (size_t i = 0; i < all.size(); ++i)
        std::fprintf(stderr, "[GameData][%d] %s\n", (int)i, all[i].c_str());
}

} // namespace GameData

#if !defined(__ANDROID__) && !defined(GDXY2_IOS)
// PC 端 tweetnacl 只需要这个符号（验签路径不产生随机数）。
// 移动端由 src/core/wire_crypto.c 提供基于 /dev/urandom 的真实 CSPRNG 实现，
// 这里不能再定义空实现，否则会与 wire_crypto.c 里的 randombytes 重复符号。
extern "C" void randombytes(unsigned char*, unsigned long long) {}
#endif
