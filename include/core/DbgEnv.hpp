#ifndef GDXY2_DBG_ENV_HPP
#define GDXY2_DBG_ENV_HPP

// ============================================================================
//  GM / 验收类环境变量开关（GMOPEN、OPENMALL、GMADD、GMSILVER、NOAUTH ...）
//
//  开发版（was_test.exe，不定义 GDXY2_RELEASE）：
//      DBG_ENV("GDXY2_X") → getenv("GDXY2_X")，行为和以前完全一样。
//
//  发行版（was_test_rel.exe，-DGDXY2_RELEASE）：
//      DBG_ENV("GDXY2_X") → ((const char*)0)，恒为假。
//      因为宏参数不参与展开，这些字符串**根本不会进二进制**，
//      对着 exe 跑 strings 也搜不到 GDXY2_GMOPEN / GDXY2_NOAUTH 之类，
//      玩家没法靠"猜环境变量"打开 GM 面板、商城、或者绕过服务端授权。
//
//  用法：
//      if (const char* p = DBG_ENV("GDXY2_GMADD")) { ... }      // 取值的
//      if (DBG_ENV("GDXY2_GMOPEN")) { ... }                     // 当开关的
//
//  注意：这是"减少可被随手利用的入口"，不是反破解。真要挡改 exe 的人，
//        关键判定必须放到服务端（见 GM 授权位那条链路）。
// ============================================================================

#if defined(GDXY2_RELEASE)

#define DBG_ENV(name) ((const char*)0)

#else

#include <stdlib.h>

#define DBG_ENV(name) getenv(name)

#endif

#endif  // GDXY2_DBG_ENV_HPP
