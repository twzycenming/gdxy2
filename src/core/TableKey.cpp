// ============================================================================
//  TableKey.cpp -- 数据表解密密钥（由 tools/inc加密 的"生成 C++ 代码"产出）
//  真实密钥不落明文：拆成两段 + 运行时表达式掩码还原。
//  改密钥时：工具里生成新代码 → 覆盖本文件 → 用同一密钥重新加密所有 .dat
// ============================================================================

#include "core/GameData.hpp"

namespace
{

// ===== 由密钥生成器自动生成, 勿手改 =====
static constexpr uint8_t kKeyPart1[16] = {
    0x07, 0xE1, 0x35, 0x4D, 0x3A, 0x04, 0x74, 0x4F, 0xAA, 0x9C, 0x4C, 0x3B, 0x49, 0xBB, 0xB9, 0xAE
};
static constexpr uint8_t kKeyPart2[16] = {
    0x94, 0x40, 0x43, 0xE5, 0x38, 0xA7, 0xFA, 0xE0, 0xEA, 0xCF, 0xC3, 0x55, 0xE3, 0x91, 0x83, 0x85
};

// 掩码不是明文常量, 由表达式计算得出
static constexpr uint8_t kKeyMask = ((0x48 ^ 0x84) + 0x36) & 0xFF;

static void BuildKey(uint8_t out[32])
{
    for (int i = 0; i < 16; i++) {
        out[i]      = kKeyPart1[i] ^ kKeyMask;
        out[16 + i] = kKeyPart2[i] ^ kKeyMask;
    }
}

} // namespace

void GameData::BuildPackKey(uint8_t out[32])
{
    BuildKey(out);
}
