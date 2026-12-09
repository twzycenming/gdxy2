#pragma once
// SummonUsableItems.hpp -- lua 物品脚本「对象 & 2（召唤是否可用）」白名单
//   由 scripts\item\召唤兽\*.lua + scripts\item\药物\**\*.lua 生成，
//   对应 lua 角色_召唤物品使用 只处理「召唤是否可用」的道具这一口径。
namespace SummonUsable {
bool Is(const char* name);
}
