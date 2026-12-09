// ============================================================================
//  crypto_portable.cpp —— 平台加密原语的 Android / iOS 实现（接线前的占位）
//
//  现状：
//    RandomBytes  已可用 —— Android/iOS 都有 arc4random_buf，其余 unix 读 /dev/urandom
//    SHA/HMAC/AES 暂未实现，返回 false
//
//  为什么先不实现：这三样需要引第三方库（mbedTLS 最轻，约 300KB；或 OpenSSL）。
//  骨架阶段先把接口定死，等 Android 能跑通画面之后再接线，避免一开始就把构建复杂度拉满。
//
//  ================================ 接线指引 ================================
//  1) 把 mbedtls 加进 CMake（Android: add_subdirectory；iOS: 同上或 xcframework）
//  2) 把这个文件的 #if PLAT_CRYPTO_STUB 分支整段换成：
//
//     bool Sha256(...)      -> mbedtls_sha256_ret(...)
//     bool HmacSha256(...)  -> mbedtls_md_hmac(...)
//     bool AesGcmEncrypt(..) -> mbedtls_gcm_setkey + mbedtls_gcm_crypt_and_tag
//     bool AesGcmDecrypt(..) -> mbedtls_gcm_auth_decrypt
//     bool CryptoAvailable() { return true; }
//     const char* CryptoBackend() { return "mbedTLS"; }
//
//  3) iOS 也可以直接用系统 CommonCrypto（无需第三方库）：
//     CCCryptorGCMOneshotEncrypt / CCCryptorCreateWithMode(kCCModeGCM)
//     —— 若走这条，本文件用 #if PLAT_IOS 单独分叉。
//  ============================================================================
#include "crypto.h"

#include "platform.h"

#if !PLAT_WINDOWS

#include <cstdio>
#include <cstdlib>
#include <cstring>

#if defined(__APPLE__) || defined(__ANDROID__)
#  include <stdlib.h>       // arc4random_buf
#endif

namespace plat {
namespace {

bool g_warned = false;

// 只打印一次，避免解密失败时刷屏（每帧都可能调）
void WarnOnce(const char* what)
{
    if (g_warned) return;
    g_warned = true;
    std::fprintf(stderr,
                 "[crypto] %s 在 %s 上尚未实现（见 platform/crypto_portable.cpp 接线指引）\n",
                 what, Name());
}

} // namespace

bool RandomBytes(void* out, size_t n)
{
    if (!out) return false;
    if (n == 0) return true;

#if defined(__APPLE__) || defined(__ANDROID__)
    arc4random_buf(out, n);
    return true;
#else
    FILE* f = std::fopen("/dev/urandom", "rb");
    if (!f) return false;
    size_t got = std::fread(out, 1, n, f);
    std::fclose(f);
    return got == n;
#endif
}

bool Sha256(const void* data, size_t n, uint8_t out[32])
{
    (void)data; (void)n; (void)out;
    WarnOnce("SHA-256");
    return false;
}

bool HmacSha256(const void* key, size_t keyLen,
                const void* data, size_t n, uint8_t out[32])
{
    (void)key; (void)keyLen; (void)data; (void)n; (void)out;
    WarnOnce("HMAC-SHA256");
    return false;
}

bool AesGcmEncrypt(const uint8_t key[32], const uint8_t nonce[12],
                   const void* aad, size_t aadLen,
                   const void* in, size_t inLen,
                   void* out, uint8_t tag[16])
{
    (void)key; (void)nonce; (void)aad; (void)aadLen; (void)in; (void)inLen; (void)out; (void)tag;
    WarnOnce("AES-256-GCM 加密");
    return false;
}

bool AesGcmDecrypt(const uint8_t key[32], const uint8_t nonce[12],
                   const void* aad, size_t aadLen,
                   const void* in, size_t inLen,
                   const uint8_t tag[16],
                   void* out)
{
    (void)key; (void)nonce; (void)aad; (void)aadLen; (void)in; (void)inLen; (void)tag; (void)out;
    WarnOnce("AES-256-GCM 解密");
    return false;
}

const char* CryptoBackend() { return "none"; }
bool CryptoAvailable()      { return false; }

} // namespace plat

#endif // !PLAT_WINDOWS