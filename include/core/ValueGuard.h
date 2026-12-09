#pragma once

#include <cstdint>
#include <cstddef>

// ============================================================================
//  ValueGuard -- 通用「防外部篡改数值」容器
//
//  目标：CE（Cheat Engine）之类的内存修改器，无论怎么改，都拿不到一个
//        "稳定的、明文的、地址固定的" 数值格子。
//
//  做法（每一层单独都有效，叠起来才叫难改）：
//   1) 每个数值在堆上有 3 份副本，副本地址在初始化时随机打散，彼此不相邻；
//      副本之间的空隙填随机垃圾字节，内存里看起来就是一坨噪声。
//   2) 副本存的是 (value ^ key, keyed-MAC)，内存里任何时候都没有明文数值；
//      key 由实例密钥 + 槽号 + 当前 epoch 混合出来。
//   3) 每次 Poll() 都换 epoch 并把 3 份副本整体重新编码 —— 也就是说，
//      CE 的 "首次扫描 / 再次扫描 / 锁定数值" 拿到的那串字节，下一帧就失效了。
//   4) 读的时候三份副本做多数票；MAC 校验失败的副本直接丢弃。
//      CE 盲改其中一个字节 -> MAC 对不上 -> 用其余副本修复，玩家看到的数不变。
//   5) Clamp() 给「不可信来源」的候选值做跳变预算：超出预算一律丢弃，
//      返回上一次的可信值 —— 这条用于挡住 "改数据源"（而不是改缓存）的作弊。
//
//  用法：
//     ValueGuard g;  g.Init(16);
//     g.Set(i, 100);                     // 可信写入（自己算出来的基线）
//     v = g.Get(i);                      // 读取
//     v = g.Clamp(i, 候选, 允许增, 允许减);   // 不可信来源 -> 过滤后落盘
//     g.Poll();                          // 每帧一次：校验 + 修复 + 换 key
// ============================================================================

class ValueGuard
{
public:

    // 三份副本全部校验失败时的返回值
    static const int64_t kInvalid = (-9223372036854775807LL - 1);

    // 候选值超过这个量级直接当垃圾（同时避免下面的减法溢出）
    static const int64_t kMaxAbs  = 1000000000000000LL;   // 1e15

    ValueGuard();
    ~ValueGuard();

    void    Init(size_t count);                       // 一次性：随机布点
    bool    Ready() const { return pool_ != nullptr && count_ > 0; }
    void    Wipe();                                   // 擦内存 + 释放

    void    Set(size_t i, int64_t v);                 // 可信写入
    int64_t Get(size_t i) const;                      // 解码读取（多数票）

    // 不可信候选值 -> 过滤后落盘：
    //   与上一次可信值相比，涨幅 <= maxUp 且 跌幅 <= maxDown 才接受；
    //   否则丢弃候选，返回上一次的可信值，并累加 TamperHits()。
    int64_t Clamp(size_t i, int64_t cand,
                  int64_t maxUp, int64_t maxDown);

    int     Poll();                                   // 校验 + 修复 + 换 key
    void    Rework();                                 // 只换 key 重编码（Poll 内部用）

    uint64_t TamperHits() const { return tamper_; }
    uint64_t Repairs()    const { return repairs_; }

private:

    uint32_t*       off_    = nullptr;   // [count*3] 每条记录在 pool 里的偏移
    int64_t*        scratch_= nullptr;   // [count] 换 key 时的中转缓冲
    uint8_t*        pool_   = nullptr;   // 副本池（含随机垃圾填充）
    size_t          poolSz_ = 0;
    size_t          count_  = 0;
    uint64_t        k0_     = 0;         // 实例密钥（每进程随机）
    uint64_t        epoch_  = 0;         // 轮次
    mutable uint64_t tamper_  = 0;
    mutable uint64_t repairs_ = 0;

    ValueGuard(const ValueGuard&) = delete;
    ValueGuard& operator=(const ValueGuard&) = delete;

    uint64_t Key(uint32_t rec) const;
    bool     Decode(uint32_t rec, int64_t* out) const;
    void     Store(uint32_t rec, int64_t v);
};
