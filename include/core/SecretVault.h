#pragma once

#include <string>

// ============================================================================
//  SecretVault -- 存档数值保险箱（方案 C：敏感列 AEAD 加密 + 明文镜像）
//
//  问题：方案 B 的整库签名能拦住"改库后进游戏"，但签名文件被删/被绕过时
//        明文列（银子、等级、声望…）就是可改的。
//  办法：把角色身上真正值钱的数值列，额外存一份 AES-256-GCM 密文，
//        密文才是权威来源；明文列退化为"给 151 处 SQL 逻辑读的镜像"。
//        -> 改明文列：进游戏时按密文回写覆盖，改了等于没改
//        -> 改密文：AAD/GCM 校验不过，直接拒绝载入
//        -> 不该调用点：逻辑层一行代码都不用改，仍然读写明文列
//
//  存放位置：
//    <db>.vault.key   DPAPI 封装的 32 字节密钥（首次运行时生成）
//    角色.保险箱      BLOB = "VLT1" | ver | nonce(12) | tag(16) | ct
//    密文明文: "VLT1\nrole=<id>\n<列名>=<值>\n..."（列名进 AAD，换行注入无效）
//
//  时序：
//    载入前（签名校验通过后）Restore()：密文 -> 明文（发现明文被改就回写 + 记日志）
//    运行中 Tick()：明文有变化 -> 重新封存（节流 2 秒，稳态零写入）
//    退出前 FlushNow()：补封一次，保证崩溃外的正常退出密文不落后
//
//  与 ArchiveGuard 的配合：若上次是异常退出（.dirty 兜底），明文可能比密文新，
//  此时不按密文回写，改为按明文重新封存（宁可少挡一次，不能吞玩家进度）。
// ============================================================================

namespace SecretVault
{

// 给「角色」表补上 保险箱 列（老档自动 ALTER），并加载密钥。
// 必须在 ArchiveGuard::VerifyBeforeLoad 通过之后调用（ALTER 会改整库摘要）。
bool Init(const std::string& dbPath, std::string& err);

// 密文 -> 明文回写。plainTrusted = true 时反过来按明文重新封存。
// 返回 false = 密文解不开/密钥缺失，应拒绝载入。
bool Restore(const std::string& dbPath, bool plainTrusted, std::string& err);

// 主循环调用：明文变了就重新封存（节流）
void Tick();

// 立即封存（退出前）
bool FlushNow(std::string* err = nullptr);

// 受保护的列名（日志/说明用）
const char* ProtectedColumnsText();

} // namespace SecretVault
