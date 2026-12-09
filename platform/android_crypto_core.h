// ===========================================================================
//  platform/android_crypto_core.h
//  ---------------------------------------------------------------------------
//  可移植的 AES-256-GCM + SHA-256 + HMAC-SHA256 内核（无任何平台依赖）。
//
//  用途：安卓上没有 Windows CNG（bcrypt.dll），而 data/tables/*.dat 是用
//  AES-256-GCM 加密的（格式见 src/core/GameData.cpp 顶部注释：
//      "INCG"(4) | VERSION(1) | nonce(12) | tag(16) | 密文 | Ed25519签名(64)）
//  所以这里自带一份实现，由 platform/android_bcrypt.cpp 套上 BCrypt* 的名字，
//  让 GameData.cpp 一行不改就能在安卓上解密。
//
//  正确性：由 tools/crypto_selftest.cpp 用 NIST 标准测试向量验证
//  （FIPS-197 AES-256 单块 / NIST SP800-38D GCM / FIPS-180-4 SHA-256）。
//
//  说明：本文件是纯 C++，可同时在 PC 上编译用于自检，不参与 PC 游戏本体构建。
// ===========================================================================
#pragma once

#include <cstdint>
#include <cstring>

namespace acrypto {

// ===========================================================================
//  GF(2^8) 与 AES 表（惰性生成，避免手抄 256 字节 S 盒出错）
// ===========================================================================
namespace detail {

inline uint8_t xtime(uint8_t x) { return (uint8_t)((x << 1) ^ ((x >> 7) * 0x1B)); }

inline uint8_t gmul(uint8_t a, uint8_t b)
{
    uint8_t p = 0;
    for (int i = 0; i < 8; ++i) {
        if (b & 1) p ^= a;
        const uint8_t hi = (uint8_t)(a & 0x80);
        a = (uint8_t)(a << 1);
        if (hi) a ^= 0x1B;
        b >>= 1;
    }
    return p;
}

struct Tables {
    uint8_t sbox[256];
    Tables()
    {
        for (int x = 0; x < 256; ++x) {
            // 乘法逆元（x=0 时逆元记 0）
            uint8_t inv = 0;
            if (x != 0) {
                for (int y = 1; y < 256; ++y) {
                    if (gmul((uint8_t)x, (uint8_t)y) == 1) { inv = (uint8_t)y; break; }
                }
            }
            // 仿射变换
            const uint8_t s  = inv;
            const uint8_t r1 = (uint8_t)((s << 1) | (s >> 7));
            const uint8_t r2 = (uint8_t)((s << 2) | (s >> 6));
            const uint8_t r3 = (uint8_t)((s << 3) | (s >> 5));
            const uint8_t r4 = (uint8_t)((s << 4) | (s >> 4));
            sbox[x] = (uint8_t)(s ^ r1 ^ r2 ^ r3 ^ r4 ^ 0x63);
        }
    }
};

inline const Tables& T()
{
    static const Tables t;
    return t;
}

inline uint8_t S(uint8_t x) { return T().sbox[x]; }

} // namespace detail

// ===========================================================================
//  AES 分组加密（支持 128/192/256 位密钥，游戏里只用 256）
// ===========================================================================
struct Aes {
    uint8_t rk[4 * 15 * 4];   // 最多 Nr+1 = 15 组轮密钥，每组 16 字节
    int     nr;
};

inline void aes_setkey(Aes& a, const uint8_t* key, int keyLen)
{
    const int nk = keyLen / 4;
    a.nr = nk + 6;

    std::memcpy(a.rk, key, (size_t)keyLen);
    uint8_t rcon = 1;

    for (int i = nk; i < 4 * (a.nr + 1); ++i) {
        uint8_t t[4];
        std::memcpy(t, a.rk + 4 * (i - 1), 4);
        if (i % nk == 0) {
            const uint8_t tmp = t[0];
            t[0] = (uint8_t)(detail::S(t[1]) ^ rcon);
            t[1] = detail::S(t[2]);
            t[2] = detail::S(t[3]);
            t[3] = detail::S(tmp);
            rcon = detail::xtime(rcon);
        } else if (nk > 6 && i % nk == 4) {
            for (int j = 0; j < 4; ++j) t[j] = detail::S(t[j]);
        }
        for (int j = 0; j < 4; ++j) a.rk[4 * i + j] = (uint8_t)(a.rk[4 * (i - nk) + j] ^ t[j]);
    }
}

inline void aes_encrypt_block(const Aes& a, const uint8_t in[16], uint8_t out[16])
{
    uint8_t s[16];
    std::memcpy(s, in, 16);

    auto add_round_key = [&](int round) {
        const uint8_t* k = a.rk + 16 * round;
        for (int i = 0; i < 16; ++i) s[i] ^= k[i];
    };

    add_round_key(0);

    for (int round = 1; round <= a.nr; ++round) {
        // SubBytes
        for (int i = 0; i < 16; ++i) s[i] = detail::S(s[i]);

        // ShiftRows（状态按列存放：s[r + 4c]）
        uint8_t t[16];
        for (int c = 0; c < 4; ++c)
            for (int r = 0; r < 4; ++r)
                t[r + 4 * c] = s[r + 4 * ((c + r) & 3)];
        std::memcpy(s, t, 16);

        // MixColumns（最后一轮不做）
        if (round != a.nr) {
            for (int c = 0; c < 4; ++c) {
                uint8_t* col = s + 4 * c;
                const uint8_t a0 = col[0], a1 = col[1], a2 = col[2], a3 = col[3];
                col[0] = (uint8_t)(detail::gmul(a0, 2) ^ detail::gmul(a1, 3) ^ a2 ^ a3);
                col[1] = (uint8_t)(a0 ^ detail::gmul(a1, 2) ^ detail::gmul(a2, 3) ^ a3);
                col[2] = (uint8_t)(a0 ^ a1 ^ detail::gmul(a2, 2) ^ detail::gmul(a3, 3));
                col[3] = (uint8_t)(detail::gmul(a0, 3) ^ a1 ^ a2 ^ detail::gmul(a3, 2));
            }
        }

        add_round_key(round);
    }

    std::memcpy(out, s, 16);
}

// ===========================================================================
//  GHASH（GF(2^128) 乘加）
// ===========================================================================
inline void ghash_mul(uint8_t X[16], const uint8_t H[16])
{
    uint8_t Z[16];
    std::memset(Z, 0, 16);
    uint8_t V[16];
    std::memcpy(V, H, 16);

    for (int i = 0; i < 128; ++i) {
        const int bit = (X[i >> 3] >> (7 - (i & 7))) & 1;
        if (bit) for (int j = 0; j < 16; ++j) Z[j] ^= V[j];

        const int lsb = V[15] & 1;
        for (int j = 15; j > 0; --j) V[j] = (uint8_t)((V[j] >> 1) | ((V[j - 1] & 1) << 7));
        V[0] >>= 1;
        if (lsb) V[0] ^= 0xE1;
    }
    std::memcpy(X, Z, 16);
}

// ===========================================================================
//  AES-GCM（12 字节 nonce 为主路径；其它长度按标准 J0 规则处理）
//  返回值：true 成功；解密时 tag 不匹配返回 false
// ===========================================================================
inline bool gcm_crypt(const uint8_t* key, int keyLen,
                      const uint8_t* nonce, int nonceLen,
                      const uint8_t* aad, int aadLen,
                      const uint8_t* in, int len,
                      uint8_t* out,
                      uint8_t tag[16],
                      bool encrypt)
{
    if (!key || !nonce || !tag) return false;
    if (nonceLen <= 0) return false;

    Aes aes;
    aes_setkey(aes, key, keyLen);

    // H = E_K(0^128)
    uint8_t H[16] = {0}, zero[16] = {0};
    aes_encrypt_block(aes, zero, H);

    // J0
    uint8_t J0[16] = {0};
    if (nonceLen == 12) {
        std::memcpy(J0, nonce, 12);
        J0[15] = 1;
    } else {
        uint8_t Y[16] = {0};
        for (int i = 0; i + 16 <= nonceLen; i += 16) {
            for (int j = 0; j < 16; ++j) Y[j] ^= nonce[i + j];
            ghash_mul(Y, H);
        }
        const int rem = nonceLen % 16;
        if (rem) {
            uint8_t blk[16] = {0};
            std::memcpy(blk, nonce + nonceLen - rem, (size_t)rem);
            for (int j = 0; j < 16; ++j) Y[j] ^= blk[j];
            ghash_mul(Y, H);
        }
        // len(IV) 以 bit 计，占最后 8 字节
        const uint64_t bits = (uint64_t)((uint64_t)nonceLen * 8ULL);
        for (int i = 0; i < 8; ++i) Y[8 + i] ^= (uint8_t)(bits >> (56 - 8 * i));
        ghash_mul(Y, H);
        std::memcpy(J0, Y, 16);
    }

    // ---- 先算校验标签 ----
    uint8_t GH[16] = {0};
    // AAD
    for (int i = 0; i + 16 <= aadLen; i += 16) {
        for (int j = 0; j < 16; ++j) GH[j] ^= aad[i + j];
        ghash_mul(GH, H);
    }
    if (aadLen % 16) {
        uint8_t blk[16] = {0};
        std::memcpy(blk, aad + aadLen - (aadLen % 16), (size_t)(aadLen % 16));
        for (int j = 0; j < 16; ++j) GH[j] ^= blk[j];
        ghash_mul(GH, H);
    }
    // 密文
    const uint8_t* ct = encrypt ? out : in;      // 加密时密文就是 out（此刻还没写）
    (void)ct;
    // 加密时 out 还没内容，需要先算 CTR 再 GHASH；解密时 in 就是密文。
    // 这里用一个临时缓冲保证两种方向都按"密文"参与 GHASH。
    uint8_t* tmp = nullptr;
    if (encrypt && len > 0) {
        tmp = new uint8_t[(size_t)len];
    }

    // CTR 变换
    uint8_t ctr[16];
    std::memcpy(ctr, J0, 16);
    for (int off = 0; off < len; off += 16) {
        // inc32
        for (int i = 15; i >= 12; --i) { if (++ctr[i] != 0) break; }
        uint8_t ks[16];
        aes_encrypt_block(aes, ctr, ks);
        const int n = (len - off < 16) ? (len - off) : 16;
        for (int j = 0; j < n; ++j) {
            const uint8_t c = (uint8_t)(in[off + j] ^ ks[j]);
            if (out) out[off + j] = c;
            if (encrypt) tmp[off + j] = c;     // 加密：c 是密文
        }
    }

    const uint8_t* ctBuf = encrypt ? tmp : in;

    for (int off = 0; off < len; off += 16) {
        uint8_t blk[16] = {0};
        const int n = (len - off < 16) ? (len - off) : 16;
        std::memcpy(blk, ctBuf + off, (size_t)n);
        for (int j = 0; j < 16; ++j) GH[j] ^= blk[j];
        ghash_mul(GH, H);
    }

    // len(A) || len(C)，单位 bit
    {
        const uint64_t aBits = (uint64_t)((uint64_t)aadLen * 8ULL);
        const uint64_t cBits = (uint64_t)((uint64_t)len * 8ULL);
        for (int i = 0; i < 8; ++i) GH[i]     ^= (uint8_t)(aBits >> (56 - 8 * i));
        for (int i = 0; i < 8; ++i) GH[8 + i] ^= (uint8_t)(cBits >> (56 - 8 * i));
        ghash_mul(GH, H);
    }

    uint8_t ej0[16];
    aes_encrypt_block(aes, J0, ej0);
    uint8_t calc[16];
    for (int i = 0; i < 16; ++i) calc[i] = (uint8_t)(GH[i] ^ ej0[i]);

    if (encrypt) {
        std::memcpy(tag, calc, 16);
        delete[] tmp;
        return true;
    }

    // 解密：定长比较，避免时序差
    uint8_t diff = 0;
    for (int i = 0; i < 16; ++i) diff |= (uint8_t)(calc[i] ^ tag[i]);
    return diff == 0;
}

// ===========================================================================
//  SHA-256
// ===========================================================================
struct Sha256 {
    uint32_t h[8];
    uint64_t total;
    uint8_t  buf[64];
    size_t   bufLen;

    Sha256() { init(); }

    void init()
    {
        static const uint32_t iv[8] = {
            0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
            0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u
        };
        std::memcpy(h, iv, sizeof(h));
        total  = 0;
        bufLen = 0;
    }

    static uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

    void block(const uint8_t* p)
    {
        static const uint32_t k[64] = {
            0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
            0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
            0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
            0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
            0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
            0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
            0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
            0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
        };

        uint32_t w[64];
        for (int i = 0; i < 16; ++i)
            w[i] = ((uint32_t)p[4 * i] << 24) | ((uint32_t)p[4 * i + 1] << 16) |
                   ((uint32_t)p[4 * i + 2] << 8) | (uint32_t)p[4 * i + 3];
        for (int i = 16; i < 64; ++i) {
            const uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }

        uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
        uint32_t e = h[4], f = h[5], g = h[6], hh = h[7];

        for (int i = 0; i < 64; ++i) {
            const uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            const uint32_t ch = (e & f) ^ ((~e) & g);
            const uint32_t t1 = hh + S1 + ch + k[i] + w[i];
            const uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            const uint32_t mj = (a & b) ^ (a & c) ^ (b & c);
            const uint32_t t2 = S0 + mj;
            hh = g; g = f; f = e; e = d + t1;
            d = c; c = b; b = a; a = t1 + t2;
        }

        h[0] += a; h[1] += b; h[2] += c; h[3] += d;
        h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }

    void update(const void* data, size_t n)
    {
        const uint8_t* p = (const uint8_t*)data;
        total += n;
        while (n > 0) {
            const size_t take = (64 - bufLen < n) ? (64 - bufLen) : n;
            std::memcpy(buf + bufLen, p, take);
            bufLen += take;
            p += take;
            n -= take;
            if (bufLen == 64) { block(buf); bufLen = 0; }
        }
    }

    void final(uint8_t out[32])
    {
        const uint64_t bits = total * 8ULL;
        const uint8_t pad = 0x80;
        update(&pad, 1);
        const uint8_t zero = 0;
        while (bufLen != 56) update(&zero, 1);
        uint8_t lenBe[8];
        for (int i = 0; i < 8; ++i) lenBe[i] = (uint8_t)(bits >> (56 - 8 * i));
        update(lenBe, 8);
        for (int i = 0; i < 8; ++i) {
            out[4 * i]     = (uint8_t)(h[i] >> 24);
            out[4 * i + 1] = (uint8_t)(h[i] >> 16);
            out[4 * i + 2] = (uint8_t)(h[i] >> 8);
            out[4 * i + 3] = (uint8_t)(h[i]);
        }
    }
};

inline void sha256(const void* data, size_t n, uint8_t out[32])
{
    Sha256 s;
    s.update(data, n);
    s.final(out);
}

inline void hmac_sha256(const uint8_t* key, size_t keyLen,
                        const void* data, size_t dataLen, uint8_t out[32])
{
    uint8_t k[64];
    std::memset(k, 0, 64);
    if (keyLen > 64) sha256(key, keyLen, k);
    else             std::memcpy(k, key, keyLen);

    uint8_t ipad[64], opad[64];
    for (int i = 0; i < 64; ++i) { ipad[i] = (uint8_t)(k[i] ^ 0x36); opad[i] = (uint8_t)(k[i] ^ 0x5C); }

    Sha256 inner;
    inner.update(ipad, 64);
    inner.update(data, dataLen);
    uint8_t ih[32];
    inner.final(ih);

    Sha256 outer;
    outer.update(opad, 64);
    outer.update(ih, 32);
    outer.final(out);
}

} // namespace acrypto