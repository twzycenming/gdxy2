// ============================================================================
//  crypto_win32.cpp —— 平台加密原语的 Windows 实现（CNG / bcrypt）
//
//  逻辑与 SecretVault.cpp、ArchiveGuard.cpp 里现有的 BCrypt 调用逐字对齐，
//  只是把"std::vector 进 std::vector 出"换成裸指针，方便被任意模块调用。
//
//  链接需要 -lbcrypt（Makefile 的 LIBS 里已经有了，CMake 也会加）。
// ============================================================================
#include "crypto.h"

#include "platform.h"

#if PLAT_WINDOWS

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <bcrypt.h>

namespace plat {
namespace {

// 打开算法提供者 + 设置 GCM 链模式，供加解密复用
bool OpenAesGcm(BCRYPT_ALG_HANDLE* alg)
{
    if (BCryptOpenAlgorithmProvider(alg, BCRYPT_AES_ALGORITHM, nullptr, 0) != 0)
        return false;
    if (BCryptSetProperty(*alg, BCRYPT_CHAINING_MODE,
                          (PUCHAR)BCRYPT_CHAIN_MODE_GCM,
                          sizeof(BCRYPT_CHAIN_MODE_GCM), 0) != 0)
    {
        BCryptCloseAlgorithmProvider(*alg, 0);
        *alg = nullptr;
        return false;
    }
    return true;
}

} // namespace

bool RandomBytes(void* out, size_t n)
{
    if (!out || n == 0) return n == 0;
    return BCryptGenRandom(nullptr, static_cast<PUCHAR>(out), static_cast<ULONG>(n),
                           BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
}

bool Sha256(const void* data, size_t n, uint8_t out[32])
{
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE h = nullptr;
    bool ok = false;

    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0)
        return false;
    if (BCryptCreateHash(alg, &h, nullptr, 0, nullptr, 0, 0) == 0)
    {
        if (BCryptHashData(h, (PUCHAR)data, (ULONG)n, 0) == 0 &&
            BCryptFinishHash(h, out, 32, 0) == 0)
            ok = true;
        BCryptDestroyHash(h);
    }
    BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}

bool HmacSha256(const void* key, size_t keyLen,
                const void* data, size_t n, uint8_t out[32])
{
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE h = nullptr;
    bool ok = false;

    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr,
                                    BCRYPT_ALG_HANDLE_HMAC_FLAG) != 0)
        return false;
    if (BCryptCreateHash(alg, &h, nullptr, 0,
                         (PUCHAR)key, (ULONG)keyLen, 0) == 0)
    {
        if (BCryptHashData(h, (PUCHAR)data, (ULONG)n, 0) == 0 &&
            BCryptFinishHash(h, out, 32, 0) == 0)
            ok = true;
        BCryptDestroyHash(h);
    }
    BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}

bool AesGcmEncrypt(const uint8_t key[32], const uint8_t nonce[12],
                   const void* aad, size_t aadLen,
                   const void* in, size_t inLen,
                   void* out, uint8_t tag[16])
{
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_KEY_HANDLE hKey = nullptr;
    bool ok = false;

    if (!OpenAesGcm(&alg)) return false;
    if (BCryptGenerateSymmetricKey(alg, &hKey, nullptr, 0,
                                   (PUCHAR)key, 32, 0) == 0)
    {
        BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
        BCRYPT_INIT_AUTH_MODE_INFO(info);
        info.pbNonce    = (PUCHAR)nonce;
        info.cbNonce    = 12;
        info.pbAuthData = (PUCHAR)aad;
        info.cbAuthData = (ULONG)aadLen;
        info.pbTag      = tag;
        info.cbTag      = 16;

        ULONG done = 0;
        if (BCryptEncrypt(hKey, (PUCHAR)in, (ULONG)inLen, &info,
                          nullptr, 0, (PUCHAR)out, (ULONG)inLen, &done, 0) == 0 &&
            done == inLen)
            ok = true;

        BCryptDestroyKey(hKey);
    }
    BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}

bool AesGcmDecrypt(const uint8_t key[32], const uint8_t nonce[12],
                   const void* aad, size_t aadLen,
                   const void* in, size_t inLen,
                   const uint8_t tag[16],
                   void* out)
{
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_KEY_HANDLE hKey = nullptr;
    bool ok = false;

    if (!OpenAesGcm(&alg)) return false;
    if (BCryptGenerateSymmetricKey(alg, &hKey, nullptr, 0,
                                   (PUCHAR)key, 32, 0) == 0)
    {
        BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
        BCRYPT_INIT_AUTH_MODE_INFO(info);
        info.pbNonce    = (PUCHAR)nonce;
        info.cbNonce    = 12;
        info.pbAuthData = (PUCHAR)aad;
        info.cbAuthData = (ULONG)aadLen;
        info.pbTag      = (PUCHAR)tag;
        info.cbTag      = 16;

        ULONG done = 0;
        if (BCryptDecrypt(hKey, (PUCHAR)in, (ULONG)inLen, &info,
                          nullptr, 0, (PUCHAR)out, (ULONG)inLen, &done, 0) == 0 &&
            done == inLen)
            ok = true;

        BCryptDestroyKey(hKey);
    }
    BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}

const char* CryptoBackend() { return "CNG"; }
bool CryptoAvailable() { return true; }

} // namespace plat

#endif // PLAT_WINDOWS