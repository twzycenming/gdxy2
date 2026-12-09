#include "core/ValueGuard.h"

#include <string.h>
#include <stdlib.h>
#include <stddef.h>
#include <time.h>
#include <chrono>
#include <random>

// ============================================================================
//  ValueGuard.cpp
//  每条记录 16 字节：enc(u64) + mac(u64)，三份副本随机散落在同一个堆块里，
//  块里的空隙塞随机垃圾。内存里既没有明文数值，也没有固定地址可锁定。
// ============================================================================

namespace
{

const uint64_t kSalt = 0x5A5A5A5A5A5A5A5AULL;

inline uint64_t Mix64(uint64_t x)
{
    x ^= x >> 33;
    x *= 0xFF51AFD7ED558CCDULL;
    x ^= x >> 33;
    x *= 0xC4CEB9FE1A85EC53ULL;
    x ^= x >> 33;
    return x;
}

inline uint64_t Entropy64()
{
    char probe;

    uint64_t v = 0x9E3779B97F4A7C15ULL;
    v ^= (uint64_t)std::chrono::high_resolution_clock::now()
             .time_since_epoch().count();
    v ^= (uint64_t)(uintptr_t)&probe;
    v ^= (uint64_t)time(nullptr) << 7;

    std::random_device rd;
    v ^= ((uint64_t)rd() << 32);
    v ^= (uint64_t)rd();

    v = Mix64(v);
    return v ? v : 0x1234567890ABCDEFULL;
}

const size_t kRecSize = 16;      // enc + mac
const size_t kCellPad = 64;      // 每个记录分到的格子里留多少噪声

} // namespace


ValueGuard::ValueGuard()
{
    k0_ = Entropy64();
}

ValueGuard::~ValueGuard()
{
    Wipe();
}

void ValueGuard::Init(size_t count)
{
    Wipe();
    if (count == 0) return;

    count_ = count;

    const size_t recs = count * 3;
    poolSz_ = 256 + recs * kCellPad;

    off_     = new uint32_t[recs];
    scratch_ = new int64_t[count];
    pool_    = (uint8_t*)malloc(poolSz_);
    if (!off_ || !scratch_ || !pool_) { Wipe(); return; }

    // ① 先铺满随机垃圾，副本之间就有了噪声隔断
    for (size_t b = 0; b < poolSz_; b += 8)
    {
        uint64_t r = Mix64(k0_ + b * 0x2545F4914F6CDD1DULL);
        size_t n = (b + 8 <= poolSz_) ? 8 : (poolSz_ - b);
        memcpy(pool_ + b, &r, n);
    }

    // ② 每份副本落在自己的格子里，格子内随机错位（4 字节对齐，打散成 4 种对齐）
    const size_t cell = poolSz_ / recs;
    for (size_t r = 0; r < recs; ++r)
    {
        size_t maxOff = cell - kRecSize - 8;
        size_t jit    = (size_t)(Mix64(k0_ ^ (r + 1) * 0xD6E8FEB86659FD93ULL) % maxOff);
        jit &= ~(size_t)3;
        off_[r] = (uint32_t)(r * cell + jit);
    }

    for (size_t i = 0; i < count_; ++i) Set(i, 0);
}

void ValueGuard::Wipe()
{
    if (pool_)
    {
        memset(pool_, 0, poolSz_);
        free(pool_);
        pool_ = nullptr;
    }
    delete[] off_;      off_ = nullptr;
    delete[] scratch_;  scratch_ = nullptr;
    poolSz_ = 0;
    count_  = 0;
    epoch_  = 0;
}

uint64_t ValueGuard::Key(uint32_t rec) const
{
    uint64_t k = k0_
               ^ (uint64_t)rec * 0x9E3779B97F4A7C15ULL
               ^ epoch_      * 0xD1B54A32D192ED03ULL;
    return Mix64(k);
}

bool ValueGuard::Decode(uint32_t rec, int64_t* out) const
{
    uint64_t enc = 0, mac = 0;
    memcpy(&enc, pool_ + off_[rec],     8);
    memcpy(&mac, pool_ + off_[rec] + 8, 8);

    const uint64_t k = Key(rec);
    if (Mix64((enc ^ k) ^ kSalt) != mac)
        return false;                       // MAC 对不上 = 被人动过

    *out = (int64_t)(enc ^ k);
    return true;
}

void ValueGuard::Store(uint32_t rec, int64_t v)
{
    const uint64_t k   = Key(rec);
    const uint64_t enc = (uint64_t)v ^ k;
    const uint64_t mac = Mix64((enc ^ k) ^ kSalt);

    memcpy(pool_ + off_[rec],     &enc, 8);
    memcpy(pool_ + off_[rec] + 8, &mac, 8);
}

void ValueGuard::Set(size_t i, int64_t v)
{
    if (!Ready() || i >= count_) return;
    Store((uint32_t)(i * 3 + 0), v);
    Store((uint32_t)(i * 3 + 1), v);
    Store((uint32_t)(i * 3 + 2), v);
}

int64_t ValueGuard::Get(size_t i) const
{
    if (!Ready() || i >= count_) return kInvalid;

    int64_t v[3] = { 0, 0, 0 };
    bool    ok[3] = { false, false, false };
    for (int r = 0; r < 3; ++r)
        ok[r] = Decode((uint32_t)(i * 3 + r), &v[r]);

    if (ok[0] && ok[1] && v[0] == v[1]) return v[0];
    if (ok[0] && ok[2] && v[0] == v[2]) return v[0];
    if (ok[1] && ok[2] && v[1] == v[2]) return v[1];

    if (ok[0]) return v[0];
    if (ok[1]) return v[1];
    if (ok[2]) return v[2];

    return kInvalid;                        // 三份全毁：让上层重新给基线
}

int64_t ValueGuard::Clamp(size_t i, int64_t cand, int64_t maxUp, int64_t maxDown)
{
    if (!Ready() || i >= count_) return 0;

    // 量级离谱（1e15）直接当垃圾，顺带保证下面的加减不会溢出
    if (cand > kMaxAbs || cand < -kMaxAbs)
    {
        ++tamper_;
        return Get(i);
    }

    const int64_t cur = Get(i);
    if (cur == kInvalid)
    {
        Set(i, cand);                       // 还没基线，先认这个
        return cand;
    }

    if (cand > cur + maxUp || cand < cur - maxDown)
    {
        ++tamper_;                          // 跳变超预算 = 外部改的
        Set(i, cur);                        // 顺手把副本重新种回可信值
        return cur;
    }

    Set(i, cand);
    return cand;
}

void ValueGuard::Rework()
{
    if (!Ready()) return;

    ++epoch_;
    for (size_t i = 0; i < count_; ++i)
        if (scratch_[i] != kInvalid)
            Set(i, scratch_[i]);
}

int ValueGuard::Poll()
{
    if (!Ready()) return 0;

    int dirty = 0;

    // ① 先用当前 epoch 把每个槽的多数票值抄到中转缓冲
    for (size_t i = 0; i < count_; ++i)
    {
        int64_t v[3] = { 0, 0, 0 };
        bool    ok[3] = { false, false, false };
        for (int r = 0; r < 3; ++r)
            ok[r] = Decode((uint32_t)(i * 3 + r), &v[r]);

        const bool allOk = ok[0] && ok[1] && ok[2];
        const bool same  = allOk && v[0] == v[1] && v[1] == v[2];

        scratch_[i] = same ? v[0] : Get(i);
        if (!same) ++dirty;                 // 副本之间不一致或 MAC 失败
    }

    // ② 换 epoch 整体重新编码：上一帧的字节这一帧就全废了
    Rework();

    if (dirty)
        repairs_ += (uint64_t)dirty;

    return dirty;
}
