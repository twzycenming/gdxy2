#ifndef PP_PALETTE_H
#define PP_PALETTE_H

#include <cstdint>
#include <vector>

// Lua 客户端把染色方案放在 shape/char/<外形>/00.pp（文本）里。
// 这里只负责：
//   1) 从 data 目录 / WDF 读取 .pp；
//   2) 按 Lua tcp:调色(pp, p) 的规则改写 tcp 自带的 8888 调色板；
//      .pp 的 9 个数是 3x3 颜色矩阵（256=1.0 倍），不是 3 个渐变颜色；
//   3) 给 UseItemOnSummon 提供“这个外形到底有几个方案”的查询。
namespace PpPalette
{
    // 读取外形对应的 00.pp 原文。找不到返回 false。
    bool LoadForShape(int shape, std::vector<uint8_t>& out);

    // 外形是否有可用的染色方案（等价 lua __res:get(...00.pp) ~= nil）。
    bool HasPalette(int shape);

    // 方案数量（取第一段；lua 也是 #方案[1]）。无 pp / 解析失败返回 0。
    int SchemeCount(int shape);

    // 随机一个染色值，格式与 lua 一致：0x<方案>010101。
    // guardFallback=true 时方案 3（守护专用色）回退 1，变色丹/元气丹用；
    // 龙涎丸 lua 没有这个回退，传 false。
    uint32_t RandomDye(int shape, bool guardFallback = true);

    // 把 .pp 方案应用到 RGBA 调色板（palette 大小 256*4，索引 0..255）。
    // p 的 4 个字节依次对应 .pp 的 4 个分段（高字节在前）。
    // 返回 true 表示至少有一段生效。
    bool Apply(std::vector<uint8_t>& paletteRGBA, const std::vector<uint8_t>& ppText, uint32_t p);
}

#endif
