// ============================================================================
//  platform/crypto.h —— 加密原语抽象
//
//  替代项目中直接调用的 Windows CNG (bcrypt.h)：
//    src/core/SecretVault.cpp   AES-256-GCM（存档敏感列加密）
//    src/core/ArchiveGuard.cpp  HMAC-SHA256（整库摘要旁签）+ 随机数
//
//  参数口径与现有实现严格一致（12 字节 nonce、16 字节 tag、AAD 参与认证），
//  这样接进来之后，PC 版的存档库仍能双向读取老数据。
//
//  Windows  : CNG（系统自带，零依赖）
//  Android  : 待接 mbedTLS 或 OpenSSL（当前只有随机数可用，其余返回 false）
//  iOS      : 可直接用 CommonCrypto（CCCryptorGCM），骨架里先按 mbedTLS 预留
// ============================================================================
#ifndef GDXY2_PLATFORM_CRYPTO_H
#define GDXY2_PLATFORM_CRYPTO_H

#include <cstddef>
#include <cstdint>

namespace plat {

// 密码学安全随机数。桌面/移动端都应可用，失败才返回 false。
bool RandomBytes(void* out, size_t n);

// SHA-256 / HMAC-SHA256
bool Sha256(const void* data, size_t n, uint8_t out[32]);
bool HmacSha256(const void* key, size_t keyLen,
                const void* data, size_t n, uint8_t out[32]);

// AES-256-GCM（key 固定 32 字节，nonce 固定 12 字节，tag 固定 16 字节）
bool AesGcmEncrypt(const uint8_t key[32], const uint8_t nonce[12],
                   const void* aad, size_t aadLen,
                   const void* in, size_t inLen,
                   void* out, uint8_t tag[16]);

bool AesGcmDecrypt(const uint8_t key[32], const uint8_t nonce[12],
                   const void* aad, size_t aadLen,
                   const void* in, size_t inLen,
                   const uint8_t tag[16],
                   void* out);

// "CNG" / "mbedTLS" / "none" —— 打日志用，方便一眼看出当前后端
const char* CryptoBackend();

// AES/HMAC 是否真的可用。移动端接线完成前为 false，
// 调用方（ArchiveGuard / SecretVault）应据此决定是"报错退出"还是"降级不加密"。
bool CryptoAvailable();

} // namespace plat

#endif // GDXY2_PLATFORM_CRYPTO_H