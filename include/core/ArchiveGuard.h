#pragma once

#include <cstdint>
#include <string>

// ============================================================================
//  ArchiveGuard -- 存档完整性守卫（方案 B：整库逻辑摘要 + 旁签文件）
//
//  思路：不动表结构，在存档旁边放两份东西
//    <db>.sig  纯文本签名清单（archive_id / 行数 / seq / 时间 / HMAC-SHA256）
//    <db>.key  DPAPI 保护的 32 字节主密钥（只在第一次运行时生成）
//
//  签名算法：
//    对每张受保护表 SELECT *，把每行按「列名=类型化值」规范化编码，
//    同一张表的行按编码字节排序（与物理行序、页布局无关），
//    再对整个规范化串按 archive_id 做 HMAC-SHA256。
//    -> SQLite 的 VACUUM / WAL checkpoint / 页重排都不会误判，
//       但改任何一行、加行、删行、换档都会对不上。
//
//  流程：
//    1) 载入前 VerifyBeforeLoad()：签名不符 -> 拒绝进游戏（错误信息带路径与备份名）
//    2) 运行中 SQLiteDB 的写语句会 MarkDirty()，主循环 Tick() 每 0.6 秒最多重签一次
//    3) 崩溃兜底：签名比库旧且差值 <= 45 秒 -> 视为「上次异常退出没签完」，重签而非判坏
//    4) --resign（开发者）：跳过校验直接重签
// ============================================================================

namespace ArchiveGuard
{

// 发行版里不提示 --resign 的存在（那等于给玩家指路），只有调试构建才拼这段文案
#ifdef GDXY2_ENABLE_RESIGN
#define GDXY2_RESIGN_HINT "；如果确实是你自己动过，用 --resign 重建。"
#else
#define GDXY2_RESIGN_HINT "。"
#endif

// 开发者模式：跳过校验，直接按当前库重算签名（main 里解析 --resign 时置位）
void SetResignMode(bool on);
bool InResignMode();

// 载入前校验。true = 通过（或已重新签名）；false = 存档被改/签名失效，err 里是给人看的中文原因
bool VerifyBeforeLoad(const std::string& dbPath, std::string& err);

// 由 SQLiteDB 在执行了写语句后调用（没 arm 过就什么都不做，代价是一次分支）
void MarkDirty();

// 主循环每帧调用：脏了且距上次重签够久才真正算一次（几百行约几 ms）
void Tick();

// 立即重签（退出前 / --resign 用）。返回 false 时 err 说明原因
bool FlushNow(std::string* err = nullptr);

// 当前是否已经校验通过（arm 状态）
bool Armed();

// 本次载入是不是走了「上次异常退出」的兜底（true 时明文数据可能比旁签/保险箱新）
bool LastLoadWasRecovery();

// 本次载入是不是经过了严格的整库摘要比对（指纹完全一致）
// 保险箱在「新纳入托管的表第一次建档」时要靠它判断当前库是否可信
bool LastLoadWasStrict();

} // namespace ArchiveGuard
