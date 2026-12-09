// ===========================================================================
//  platform/android_bcrypt.cpp
//  ---------------------------------------------------------------------------
//  用 platform/android_crypto_core.h 去实现 Windows CNG（bcrypt.dll）里
//  游戏实际用到的那部分 API，让 GameData.cpp / SecretVault.cpp / ArchiveGuard.cpp
//  在安卓上不用改一行就能工作。
//
//  覆盖范围（全部来自链接期的未定义符号清单）：
//    AES-256-GCM : OpenAlgorithmProvider / SetProperty / GenerateSymmetricKey /
//                  Encrypt / Decrypt / DestroyKey / CloseAlgorithmProvider
//    SHA-256     : OpenAlgorithmProvider / CreateHash / HashData / FinishHash / DestroyHash
//    HMAC-SHA256 : CreateHash 时传 secret（BCRYPT_ALG_HANDLE_HMAC_FLAG）
//    随机数      : BCryptGenRandom（读 /dev/urandom）
//
//  返回值口径与 CNG 一致：0 = STATUS_SUCCESS，非 0 = 失败。
//  GCM 标签校验失败返回 0xC000A002（STATUS_AUTH_TAG_MISMATCH）。
//
//  只在 __ANDROID__ 下参与编译。
// ===========================================================================
#if defined(__ANDROID__) || defined(GDXY2_IOS)

#include <bcrypt.h>

#include "android_crypto_core.h"

#include <cstring>
#include <vector>
#include <unistd.h>
#include <fcntl.h>

namespace {

const NTSTATUS kOk            = 0;
const NTSTATUS kInvalidParam  = (NTSTATUS)0xC000000DL;
const NTSTATUS kNotSupported  = (NTSTATUS)0xC00000BBL;
const NTSTATUS kAuthTagBad    = (NTSTATUS)0xC000A002L;

enum AlgKind { ALG_UNKNOWN = 0, ALG_AES = 1, ALG_SHA256 = 2 };

struct AlgObj {
    int kind;
};

struct KeyObj {
    std::vector<unsigned char> key;
};

struct HashObj {
    acrypto::Sha256           sha;
    bool                      hmac;
    std::vector<unsigned char> data;      // HMAC 模式先攒着，FinishHash 时一次算
    std::vector<unsigned char> secret;
};

bool AlgIdIs(const char* id, const char* want)
{
    if (!id) return false;
    // id 一般就是 "AES" / "SHA256"（垫片里是窄字符串常量）
    return std::strcmp(id, want) == 0;
}

} // namespace

extern "C" {

// ---------------------------------------------------------------------------
//  算法提供者
// ---------------------------------------------------------------------------
NTSTATUS BCryptOpenAlgorithmProvider(void** phAlg, const char* algId, const char*, unsigned long)
{
    if (!phAlg || !algId) return kInvalidParam;

    int kind = ALG_UNKNOWN;
    if (AlgIdIs(algId, BCRYPT_AES_ALGORITHM))         kind = ALG_AES;
    else if (AlgIdIs(algId, BCRYPT_SHA256_ALGORITHM)) kind = ALG_SHA256;

    if (kind == ALG_UNKNOWN) return kNotSupported;

    AlgObj* a = new AlgObj();
    a->kind = kind;
    *phAlg = a;
    return kOk;
}

NTSTATUS BCryptCloseAlgorithmProvider(void* hAlg, unsigned long)
{
    delete reinterpret_cast<AlgObj*>(hAlg);
    return kOk;
}

NTSTATUS BCryptSetProperty(void*, const char*, unsigned char*, unsigned long, unsigned long)
{
    // 只支持 AES + GCM（游戏只用这一种组合），设置了也无需保存
    return kOk;
}

// ---------------------------------------------------------------------------
//  对称密钥
// ---------------------------------------------------------------------------
NTSTATUS BCryptGenerateSymmetricKey(void* hAlg, void** phKey, unsigned char*, unsigned long,
                                    unsigned char* keyBytes, unsigned long keyLen, unsigned long)
{
    AlgObj* a = reinterpret_cast<AlgObj*>(hAlg);
    if (!a || a->kind != ALG_AES || !phKey || !keyBytes) return kInvalidParam;
    if (keyLen != 16 && keyLen != 24 && keyLen != 32)    return kInvalidParam;

    KeyObj* k = new KeyObj();
    k->key.assign(keyBytes, keyBytes + keyLen);
    *phKey = k;
    return kOk;
}

NTSTATUS BCryptDestroyKey(void* hKey)
{
    delete reinterpret_cast<KeyObj*>(hKey);
    return kOk;
}

// ---------------------------------------------------------------------------
//  AES-GCM 加解密
//  签名里的第 4 个参数（void*）就是 PBCRYPT_AUTHENTICATED_CIPHER_MODE_INFO。
// ---------------------------------------------------------------------------
static NTSTATUS GcmRun(void* hKey, unsigned char* in, unsigned long inLen, void* authInfo,
                       unsigned char* out, unsigned long outLen, unsigned long* done, bool encrypt)
{
    KeyObj* k = reinterpret_cast<KeyObj*>(hKey);
    if (!k || !authInfo || !out || !done) return kInvalidParam;
    if (outLen < inLen)                   return kInvalidParam;

    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO* info =
        reinterpret_cast<BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO*>(authInfo);

    if (!info->pbNonce || info->cbNonce == 0) return kInvalidParam;
    if (!info->pbTag || info->cbTag < 16)     return kInvalidParam;

    const unsigned char* aad = info->pbAuthData;
    const int aadLen = (int)info->cbAuthData;

    const bool ok = acrypto::gcm_crypt(k->key.data(), (int)k->key.size(),
                                       info->pbNonce, (int)info->cbNonce,
                                       aad, aadLen,
                                       in, (int)inLen,
                                       out,
                                       info->pbTag,
                                       encrypt);

    if (!ok) return kAuthTagBad;

    *done = inLen;
    return kOk;
}

NTSTATUS BCryptDecrypt(void* hKey, unsigned char* in, unsigned long inLen, void* authInfo,
                       unsigned char*, unsigned long, unsigned char* out, unsigned long outLen,
                       unsigned long* done, unsigned long)
{
    return GcmRun(hKey, in, inLen, authInfo, out, outLen, done, false);
}

NTSTATUS BCryptEncrypt(void* hKey, unsigned char* in, unsigned long inLen, void* authInfo,
                       unsigned char*, unsigned long, unsigned char* out, unsigned long outLen,
                       unsigned long* done, unsigned long)
{
    return GcmRun(hKey, in, inLen, authInfo, out, outLen, done, true);
}

// ---------------------------------------------------------------------------
//  哈希
// ---------------------------------------------------------------------------
NTSTATUS BCryptCreateHash(void* hAlg, void** phHash, unsigned char*, unsigned long,
                          unsigned char* secret, unsigned long secretLen, unsigned long)
{
    AlgObj* a = reinterpret_cast<AlgObj*>(hAlg);
    if (!a || a->kind != ALG_SHA256 || !phHash) return kInvalidParam;

    HashObj* h = new HashObj();
    h->hmac = (secret != nullptr && secretLen > 0);
    if (h->hmac) h->secret.assign(secret, secret + secretLen);

    *phHash = h;
    return kOk;
}

NTSTATUS BCryptHashData(void* hHash, unsigned char* data, unsigned long len, unsigned long)
{
    HashObj* h = reinterpret_cast<HashObj*>(hHash);
    if (!h || (!data && len)) return kInvalidParam;

    if (h->hmac) h->data.insert(h->data.end(), data, data + len);
    else         h->sha.update(data, len);

    return kOk;
}

NTSTATUS BCryptFinishHash(void* hHash, unsigned char* out, unsigned long outLen, unsigned long)
{
    HashObj* h = reinterpret_cast<HashObj*>(hHash);
    if (!h || !out || outLen < 32) return kInvalidParam;

    if (h->hmac) {
        acrypto::hmac_sha256(h->secret.data(), h->secret.size(),
                             h->data.empty() ? (const void*)"" : (const void*)h->data.data(),
                             h->data.size(), out);
    } else {
        h->sha.final(out);
    }
    return kOk;
}

NTSTATUS BCryptDestroyHash(void* hHash)
{
    delete reinterpret_cast<HashObj*>(hHash);
    return kOk;
}

// ---------------------------------------------------------------------------
//  随机数
// ---------------------------------------------------------------------------
ULONG BCryptGenRandom(void*, PUCHAR buf, ULONG len, ULONG)
{
    if (!buf || len == 0) return 1;

    int fd = ::open("/dev/urandom", O_RDONLY);
    if (fd < 0) return 1;

    ULONG got = 0;
    while (got < len) {
        const ssize_t n = ::read(fd, buf + got, len - got);
        if (n <= 0) { ::close(fd); return 1; }
        got += (ULONG)n;
    }
    ::close(fd);
    return 0;
}

} // extern "C"

#endif // __ANDROID__