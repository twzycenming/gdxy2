#ifndef GDXY2_DEBUG_HOOKS_HPP
#define GDXY2_DEBUG_HOOKS_HPP

// ============================================================================
//  调试钩子总开关（对应 GDXY2_OPENSHOP / GDXY2_NPCSHOPHOVER / GDXY2_SHOPBUY /
//  GDXY2_NPCSHOPBUYTEST 这些自检入口）
//
//  两把锁，必须同时打开才生效：
//    1) 编译期：编 .o 时加 -DGDXY2_ENABLE_DEBUG_HOOKS
//       （make DEBUG_HOOKS=1 会自动加，并输出独立的 was_test_dbg.exe）
//       不加 → 这些钩子的代码根本不进 exe，release 版本里连字符串都不存在。
//    2) 运行期：环境变量 GDXY2_DEBUG_HOOKS=1
//       避免调试版误触发（例如双击 exe 时不会自己跑去买东西）。
//
//  注意：钩子里没有任何"按地址写内存"的能力，最坏的副作用只是走一遍正常业务函数
//  （例如买一件商品 → 扣银子、写「物品」表）。但它确实能免鼠标完成一次交易，
//  所以默认必须编译掉。
// ============================================================================

#include <stdlib.h>

#ifdef GDXY2_ENABLE_DEBUG_HOOKS
namespace DbgHooks
{
inline bool Enabled()
{
    static const bool on = [] {
        const char* p = getenv("GDXY2_DEBUG_HOOKS");
        return p && (p[0] == '1' || p[0] == 'y' || p[0] == 'Y');
    }();
    return on;
}
}   // namespace DbgHooks
#endif

#endif  // GDXY2_DEBUG_HOOKS_HPP
