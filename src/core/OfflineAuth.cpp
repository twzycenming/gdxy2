#include "core/OfflineAuth.hpp"

#if defined(_WIN32)

#include <windows.h>
#include <wincrypt.h>
#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>

#include "utils.hpp"

// ============================================================================
// 公钥：来自 tools/授权/pub_key.h（与 private_key.bin 成对，换密钥要两边一起换）
// ============================================================================
static const unsigned char kPublicKey[276] = {
    0x06, 0x02, 0x00, 0x00, 0x00, 0x24, 0x00, 0x00, 0x52, 0x53, 0x41, 0x31,
    0x00, 0x08, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00, 0x8D, 0x03, 0xA4, 0x38,
    0x91, 0x93, 0xE6, 0x4A, 0xDB, 0xB9, 0x5D, 0xD3, 0x2E, 0x85, 0xC9, 0xF6,
    0x77, 0x1F, 0xBA, 0x8C, 0xC8, 0xAE, 0xCD, 0x12, 0x99, 0x51, 0x29, 0x70,
    0x29, 0xC3, 0x11, 0x5A, 0xF8, 0xE5, 0x9C, 0xB6, 0xAF, 0xA1, 0xD3, 0x87,
    0x81, 0x51, 0xD7, 0x2E, 0xBC, 0x0C, 0x9E, 0xD3, 0xBC, 0x92, 0xAB, 0x5D,
    0x69, 0x59, 0x82, 0xCD, 0x79, 0x87, 0x34, 0xDB, 0x39, 0xF6, 0xEE, 0x0B,
    0x36, 0xF4, 0x90, 0xFC, 0xFC, 0xCA, 0xFE, 0x16, 0x5F, 0xCD, 0xC0, 0xF4,
    0x39, 0x5B, 0xD2, 0x63, 0x89, 0x80, 0x10, 0xE7, 0x77, 0xED, 0xB7, 0xEA,
    0xE5, 0x08, 0xB4, 0xE9, 0x66, 0x0F, 0x6C, 0x8C, 0x65, 0xD4, 0x88, 0x82,
    0xAE, 0xE6, 0x68, 0xF1, 0x62, 0x9D, 0xF8, 0xE8, 0x8E, 0x69, 0x31, 0x51,
    0xBE, 0xEC, 0x67, 0xE0, 0x33, 0x34, 0xCF, 0x93, 0x48, 0x2F, 0x90, 0x2B,
    0xF5, 0x3C, 0x7F, 0x25, 0x80, 0x24, 0x3F, 0xD1, 0x63, 0xF4, 0xEF, 0xA0,
    0x7E, 0x17, 0xD5, 0x2C, 0x06, 0x77, 0x54, 0x3C, 0x06, 0x4B, 0x3A, 0x90,
    0xD7, 0x60, 0x24, 0xF7, 0xBF, 0xAD, 0x71, 0x0A, 0xA5, 0x3C, 0x2F, 0x25,
    0x96, 0x49, 0x45, 0x68, 0xE3, 0x0C, 0x37, 0x86, 0xDE, 0x67, 0xA0, 0xDD,
    0xCF, 0x23, 0x2C, 0xF6, 0x96, 0x58, 0x48, 0x98, 0x8B, 0x55, 0x96, 0xB9,
    0x8B, 0x4F, 0xF4, 0x06, 0xF4, 0x0A, 0x79, 0x94, 0x73, 0xD2, 0x2B, 0xCC,
    0x89, 0xB2, 0xD1, 0x5F, 0xE4, 0x17, 0xCD, 0x5E, 0x3F, 0x2B, 0x5F, 0xDF,
    0x0A, 0x4A, 0x0C, 0x85, 0x0E, 0xFE, 0x9B, 0xEB, 0xE1, 0xEC, 0x6F, 0x0E,
    0x40, 0xCE, 0xEC, 0x3E, 0x6B, 0x6A, 0x6C, 0x3A, 0x1D, 0xE0, 0xEC, 0x46,
    0x1D, 0x39, 0x6A, 0xDD, 0xDF, 0xCB, 0xA4, 0x73, 0xDD, 0x87, 0x03, 0x92,
    0xA9, 0xFC, 0x43, 0x89, 0xB8, 0x9A, 0xD6, 0x24, 0x80, 0x7A, 0xD2, 0xAE
};

static const char kAuthFileRel[] = "offline_auth.dat";
static const unsigned char kFileMagic[8] = { 'G', 'D', 'X', 'Y', 'O', 'A', '1', 0 };

// 离线授权文件位置：与存档库同目录（默认 data/offline_auth.dat），不放进资源目录 assets/data
static std::string OfflineAuthPathGbk()
{
    std::string db = ResDbPath();
    size_t slash = db.find_last_of("/\\");
    std::string dir = (slash == std::string::npos) ? std::string(".") : db.substr(0, slash);
    std::string path = dir + "/" + kAuthFileRel;
    return Utf8ToGbk(path);
}

static bool          g_valid = false;
static unsigned long g_issueTime = 0;
static unsigned long g_expireTime = 0;

// ---------------------------------------------------------------------------
// 基础工具
// ---------------------------------------------------------------------------
static std::string Trim(const char* s)
{
    if (!s) return std::string();
    const char* b = s;
    while (*b == ' ' || *b == '\t' || *b == '\r' || *b == '\n') b++;
    const char* e = b + strlen(b);
    while (e > b && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n')) e--;
    return std::string(b, (size_t)(e - b));
}

// 允许直接粘贴生成器保存的 INI 内容（[授权]\r\n授权码=...），也接受纯授权码
static std::string ExtractAuthCode(const char* raw)
{
    std::string s = Trim(raw);
    size_t key = s.find("授权码=");
    if (key != std::string::npos)
    {
        size_t b = key + strlen("授权码=");
        size_t e = s.find_first_of("\r\n", b);
        std::string line = s.substr(b, e == std::string::npos ? std::string::npos : e - b);
        return Trim(line.c_str());
    }
    return s;
}

static int Base64Decode(const std::string& in, std::vector<unsigned char>& out)
{
    static const char tbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    out.clear();
    unsigned int val = 0;
    int valb = -8;
    for (size_t i = 0; i < in.size(); i++)
    {
        unsigned char c = (unsigned char)in[i];
        if (c == '\r' || c == '\n' || c == ' ' || c == '\t') continue;
        if (c == '=') break;
        const char* p = strchr(tbl, (int)c);
        if (!p) return 0;
        val = (val << 6) + (unsigned int)(p - tbl);
        valb += 6;
        if (valb >= 0)
        {
            out.push_back((unsigned char)((val >> valb) & 0xFF));
            valb -= 8;
        }
    }
    return out.empty() ? 0 : 1;
}

static bool AcquireProv(HCRYPTPROV* prov)
{
    if (!prov) return false;
    *prov = 0;
    if (CryptAcquireContextA(prov, NULL, NULL, PROV_RSA_AES, CRYPT_VERIFYCONTEXT)) return true;
    if (CryptAcquireContextA(prov, NULL, NULL, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT)) return true;
    return false;
}

static bool Sha256Parts(HCRYPTPROV prov,
                        const unsigned char* a, size_t alen,
                        const unsigned char* b, size_t blen,
                        unsigned char out[32])
{
    HCRYPTHASH h = 0;
    if (!CryptCreateHash(prov, CALG_SHA_256, 0, 0, &h)) return false;
    bool ok = true;
    if (alen && a) ok = ok && CryptHashData(h, a, (DWORD)alen, 0);
    if (blen && b) ok = ok && CryptHashData(h, b, (DWORD)blen, 0);
    DWORD n = 32;
    if (ok) ok = CryptGetHashParam(h, HP_HASHVAL, out, &n, 0) && n == 32;
    CryptDestroyHash(h);
    return ok;
}

// 用硬盘标识生成异或密钥流（不落明文；换盘/拷走文件都解不开）
static bool MakeKeystream(const std::string& diskId, size_t len, std::vector<unsigned char>& stream)
{
    stream.assign(len, 0);
    HCRYPTPROV prov = 0;
    if (!AcquireProv(&prov)) return false;
    std::string seed = diskId + "|GDXY2-OFFLINE-AUTH-KEY-V1";
    unsigned char seedHash[32];
    bool ok = Sha256Parts(prov, (const unsigned char*)seed.data(), seed.size(), NULL, 0, seedHash);
    for (size_t off = 0; ok && off < len; off += 32)
    {
        unsigned char ctr[4];
        unsigned int c = (unsigned int)(off / 32);
        ctr[0] = (unsigned char)(c & 0xFF);
        ctr[1] = (unsigned char)((c >> 8) & 0xFF);
        ctr[2] = (unsigned char)((c >> 16) & 0xFF);
        ctr[3] = (unsigned char)((c >> 24) & 0xFF);
        unsigned char block[32];
        ok = Sha256Parts(prov, seedHash, sizeof(seedHash), ctr, sizeof(ctr), block);
        if (!ok) break;
        size_t n = (len - off < 32) ? (len - off) : 32;
        memcpy(&stream[off], block, n);
    }
    CryptReleaseContext(prov, 0);
    return ok;
}

// ---------------------------------------------------------------------------
// 授权码解析 + RSA 验签
// ---------------------------------------------------------------------------
struct ParsedCode
{
    std::string   diskId;
    unsigned long issueTime = 0;
    unsigned long days = 0;
    unsigned long expireTime = 0;
};

static int VerifyCode(const std::string& code, const char* diskId, ParsedCode* out, int* remainDays)
{
    if (!diskId || !diskId[0]) return OfflineAuth::ERR_NO_DISK;
    size_t dot = code.find('.');
    if (dot == std::string::npos || dot == 0 || dot + 1 >= code.size())
        return OfflineAuth::ERR_FORMAT;

    std::string payloadB64 = code.substr(0, dot);
    std::string sigB64 = code.substr(dot + 1);

    std::vector<unsigned char> payloadBytes;
    if (!Base64Decode(payloadB64, payloadBytes)) return OfflineAuth::ERR_FORMAT;
    if (payloadBytes.size() < 8 || payloadBytes.size() > 512) return OfflineAuth::ERR_FORMAT;
    for (size_t i = 0; i < payloadBytes.size(); i++)
    {
        if (payloadBytes[i] == 0) return OfflineAuth::ERR_FORMAT;
    }
    std::string payload((const char*)payloadBytes.data(), payloadBytes.size());

    if (payload.compare(0, 3, "V2|") != 0) return OfflineAuth::ERR_FORMAT;
    size_t p1 = payload.find('|', 3);
    if (p1 == std::string::npos) return OfflineAuth::ERR_FORMAT;
    size_t p2 = payload.find('|', p1 + 1);
    if (p2 == std::string::npos) return OfflineAuth::ERR_FORMAT;
    if (payload.find('|', p2 + 1) != std::string::npos) return OfflineAuth::ERR_FORMAT;

    std::string pDisk = payload.substr(3, p1 - 3);
    std::string pTs   = payload.substr(p1 + 1, p2 - p1 - 1);
    std::string pDays = payload.substr(p2 + 1);
    if (pDisk.empty() || pDisk.size() >= 128 || pTs.empty() || pDays.empty())
        return OfflineAuth::ERR_FORMAT;
    if (pDisk != diskId) return OfflineAuth::ERR_MACHINE;

    // 纯数字校验，避免 strtoul 接受 "+"/"-"/前后空格
    for (size_t i = 0; i < pTs.size(); i++)
        if (pTs[i] < '0' || pTs[i] > '9') return OfflineAuth::ERR_FORMAT;
    for (size_t i = 0; i < pDays.size(); i++)
        if (pDays[i] < '0' || pDays[i] > '9') return OfflineAuth::ERR_FORMAT;
    if (pTs.size() > 12 || pDays.size() > 6) return OfflineAuth::ERR_FORMAT;

    unsigned long issueTime = strtoul(pTs.c_str(), NULL, 10);
    unsigned long days = strtoul(pDays.c_str(), NULL, 10);
    if (issueTime == 0 || days == 0 || days > 36500UL) return OfflineAuth::ERR_FORMAT;

    unsigned long long now = (unsigned long long)time(NULL);
    unsigned long long expire = (unsigned long long)issueTime + (unsigned long long)days * 86400ULL;
    if ((unsigned long long)issueTime > now + 86400ULL) return OfflineAuth::ERR_TIME;
    if (now > expire) return OfflineAuth::ERR_EXPIRED;

    // RSA-SHA1 验签（与生成器 CryptSignHash(CALG_SHA) 对应）
    std::vector<unsigned char> sig;
    if (!Base64Decode(sigB64, sig)) return OfflineAuth::ERR_FORMAT;
    if (sig.size() != 256) return OfflineAuth::ERR_SIGNATURE;

    HCRYPTPROV prov = 0;
    HCRYPTKEY key = 0;
    HCRYPTHASH hash = 0;
    bool sigOk = false;
    if (!AcquireProv(&prov)) return OfflineAuth::ERR_SIGNATURE;
    if (CryptImportKey(prov, kPublicKey, (DWORD)sizeof(kPublicKey), 0, 0, &key) &&
        CryptCreateHash(prov, CALG_SHA, 0, 0, &hash) &&
        CryptHashData(hash, payloadBytes.data(), (DWORD)payloadBytes.size(), 0))
    {
        sigOk = CryptVerifySignatureA(hash, sig.data(), (DWORD)sig.size(), key, NULL, 0) ? true : false;
    }
    if (hash) CryptDestroyHash(hash);
    if (key) CryptDestroyKey(key);
    CryptReleaseContext(prov, 0);
    if (!sigOk) return OfflineAuth::ERR_SIGNATURE;

    if (out)
    {
        out->diskId = pDisk;
        out->issueTime = issueTime;
        out->days = days;
        out->expireTime = (unsigned long)expire;
    }
    if (remainDays)
    {
        unsigned long long rem = (expire > now) ? (expire - now) : 0;
        unsigned long long rd = (rem + 86399ULL) / 86400ULL;
        *remainDays = (int)(rd > 36500ULL ? 36500ULL : rd);
    }
    return OfflineAuth::OK;
}

// ---------------------------------------------------------------------------
// 加密文件读写（data/offline_auth.dat）
// ---------------------------------------------------------------------------
static bool SaveEncrypted(const std::string& code, const std::string& diskId, std::string* errOut)
{
    if (code.empty() || code.size() > 4000) return false;
    std::vector<unsigned char> stream;
    if (!MakeKeystream(diskId, code.size(), stream)) return false;

    std::vector<unsigned char> file;
    file.resize(12 + code.size() + 32);
    memcpy(&file[0], kFileMagic, 8);
    unsigned int len = (unsigned int)code.size();
    file[8]  = (unsigned char)(len & 0xFF);
    file[9]  = (unsigned char)((len >> 8) & 0xFF);
    file[10] = (unsigned char)((len >> 16) & 0xFF);
    file[11] = (unsigned char)((len >> 24) & 0xFF);
    for (size_t i = 0; i < code.size(); i++)
        file[12 + i] = (unsigned char)code[i] ^ stream[i];

    HCRYPTPROV prov = 0;
    unsigned char tag[32];
    bool tagOk = false;
    if (AcquireProv(&prov))
    {
        tagOk = Sha256Parts(prov, file.data(), 12 + code.size(), NULL, 0, tag);
        CryptReleaseContext(prov, 0);
    }
    if (!tagOk) return false;
    memcpy(&file[12 + code.size()], tag, 32);

    std::string path = OfflineAuthPathGbk();
    std::string tmp = path + ".tmp";
    FILE* fp = fopen(tmp.c_str(), "wb");
    if (!fp)
    {
        if (errOut) *errOut = tmp;
        return false;
    }
    bool ok = fwrite(file.data(), 1, file.size(), fp) == file.size() && fflush(fp) == 0;
    fclose(fp);
    if (!ok)
    {
        DeleteFileA(tmp.c_str());
        return false;
    }
    if (!MoveFileExA(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
    {
        DeleteFileA(tmp.c_str());
        return false;
    }
    return true;
}

static bool LoadEncrypted(std::string& codeOut, const std::string& diskId)
{
    std::string path = OfflineAuthPathGbk();
    FILE* fp = fopen(path.c_str(), "rb");
    if (!fp) return false;
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (sz < 12 + 1 + 32 || sz > 12 + 4000 + 32)
    {
        fclose(fp);
        return false;
    }
    std::vector<unsigned char> file((size_t)sz);
    bool readOk = fread(file.data(), 1, (size_t)sz, fp) == (size_t)sz;
    fclose(fp);
    if (!readOk) return false;
    if (memcmp(file.data(), kFileMagic, 8) != 0) return false;

    unsigned int len = (unsigned int)file[8] |
                       ((unsigned int)file[9] << 8) |
                       ((unsigned int)file[10] << 16) |
                       ((unsigned int)file[11] << 24);
    if (len == 0 || len > 4000 || (long)(12 + len + 32) != sz) return false;

    HCRYPTPROV prov = 0;
    unsigned char tag[32];
    bool tagOk = false;
    if (AcquireProv(&prov))
    {
        tagOk = Sha256Parts(prov, file.data(), 12 + len, NULL, 0, tag);
        CryptReleaseContext(prov, 0);
    }
    if (!tagOk || memcmp(tag, &file[12 + len], 32) != 0) return false;

    std::vector<unsigned char> stream;
    if (!MakeKeystream(diskId, len, stream)) return false;
    codeOut.assign(len, '\0');
    for (unsigned int i = 0; i < len; i++)
        codeOut[i] = (char)(file[12 + i] ^ stream[i]);
    for (unsigned int i = 0; i < len; i++)
        if (codeOut[i] == '\0') return false;
    return true;
}

static OfflineAuth::Status MakeStatus(int code, bool hasFile,
                                      unsigned long issue, unsigned long expire, int remain)
{
    OfflineAuth::Status st;
    st.code = code;
    st.hasFile = hasFile;
    st.issueTime = issue;
    st.expireTime = expire;
    st.daysRemaining = remain;
    return st;
}

// ---------------------------------------------------------------------------
// 对外接口
// ---------------------------------------------------------------------------
namespace OfflineAuth
{

Status InitAndLoad(const char* diskId)
{
    g_valid = false;
    g_issueTime = 0;
    g_expireTime = 0;

    if (!diskId || !diskId[0]) return MakeStatus(ERR_NO_DISK, false, 0, 0, 0);

    std::string path = OfflineAuthPathGbk();
    if (GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES)
        return MakeStatus(ERR_NO_FILE, false, 0, 0, 0);

    std::string code;
    if (!LoadEncrypted(code, diskId))
        return MakeStatus(ERR_FILE, true, 0, 0, 0);

    ParsedCode parsed;
    int remain = 0;
    int rc = VerifyCode(code, diskId, &parsed, &remain);
    if (rc != OK)
        return MakeStatus(rc, true, parsed.issueTime, parsed.expireTime, 0);

    g_valid = true;
    g_issueTime = parsed.issueTime;
    g_expireTime = parsed.expireTime;
    return MakeStatus(OK, true, parsed.issueTime, parsed.expireTime, remain);
}

Status Install(const char* authCode, const char* diskId)
{
    if (!diskId || !diskId[0]) return MakeStatus(ERR_NO_DISK, false, 0, 0, 0);
    std::string code = ExtractAuthCode(authCode);
    if (code.empty()) return MakeStatus(ERR_FORMAT, false, 0, 0, 0);

    ParsedCode parsed;
    int remain = 0;
    int rc = VerifyCode(code, diskId, &parsed, &remain);
    if (rc != OK) return MakeStatus(rc, false, parsed.issueTime, parsed.expireTime, 0);

    if (!SaveEncrypted(code, diskId, NULL))
        return MakeStatus(ERR_FILE, false, parsed.issueTime, parsed.expireTime, 0);

    g_valid = true;
    g_issueTime = parsed.issueTime;
    g_expireTime = parsed.expireTime;
    return MakeStatus(OK, true, parsed.issueTime, parsed.expireTime, remain);
}

bool IsValid()
{
    if (!g_valid) return false;
    unsigned long now = (unsigned long)time(NULL);
    if (now > g_expireTime)
    {
        g_valid = false;
        return false;
    }
    return true;
}

int DaysRemaining()
{
    if (!IsValid()) return 0;
    unsigned long now = (unsigned long)time(NULL);
    if (g_expireTime <= now) return 0;
    unsigned long rem = g_expireTime - now;
    return (int)((rem + 86399UL) / 86400UL);
}

} // namespace OfflineAuth

#else // 非 Windows（Android/iOS）：PC 离线授权不参与门禁

namespace OfflineAuth
{

Status InitAndLoad(const char*) { Status s = { ERR_NO_FILE, false, 0, 0, 0 }; return s; }
Status Install(const char*, const char*) { Status s = { ERR_FILE, false, 0, 0, 0 }; return s; }
bool IsValid() { return false; }
int DaysRemaining() { return 0; }

} // namespace OfflineAuth

#endif