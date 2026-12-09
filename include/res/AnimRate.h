#pragma once
// ============================================================================
//  AnimRate.h -- lua 客户端的动画帧率总表（C++ 侧唯一口径）
//
//  一、帧率从哪来？
//      tcp/tca/was 的文件头里【没有】帧率字段（SP_HEAD 只有 group/frame/width/
//      height/key），所以 lua 是在读取器里写死一个默认值：
//
//        资源\直读\tcp.lua:97      帧率 = 1 / 8      -- 0.125 秒/帧 = 8 帧/秒
//        资源\tcp.lua:70           ["帧率"] = 0.125  -- 同上（两套读取器同口径）
//        ggelua\GGE\动画.lua:56    self.帧率 = t.帧率 or (1.0 / 8)
//
//      单位是「每帧多少秒」，不是 fps。GGE 的推进是
//        _dt_ += dt; if _dt_ >= 帧率 then _dt_ -= 帧率; 前进一帧 end
//      所以 1/8 → 每 125ms 换一帧。
//
//  二、各场景在 1/8 之上再覆盖（置帧率）：
//      对象\基类\动作.lua:71  run                    1/13 → 77ms
//      战斗\动作\物攻.lua:55  物攻(带附法)            1/50 → 20ms
//      战斗\动作\物攻.lua:57  物攻(首段)              1/25 → 40ms
//      战斗\动作\物攻.lua:59  物攻(连击续段)          1/30 → 33ms
//      战斗\动作\法术.lua:52  施法动作                1/20 → 50ms
//      战斗\动作\法术.lua:54  技能特效 magic/*.tca    1/20 → 50ms
//      战斗\动作\物伤.lua:45  受击                    1/20 → 50ms
//      战斗\动作\物伤.lua:40  防御姿态                1/15 → 67ms
//      战斗\动作\法伤.lua:24  法伤受击                1/14 → 71ms
//      战斗\动作\物反.lua:36  反击                    1/14 → 71ms
//      战斗\动作\附法.lua:31  附法施法者              1/30 → 33ms
//      战斗\动作\附法.lua:41  附法特效               1/20 → 50ms
//      战斗\动作\捕捉.lua:19  捕捉                    1/20 → 50ms
//      战斗\基类\状态.lua:297 BUFF effect/%04d.tca    1/帧率（BUFF库 20/10）→ 50/100ms
//      战斗\基类\状态.lua:269 addon 动画              1/20 → 50ms
//
//  三、默认值 1/8 是一个「慢速安全值」：没被覆盖的动画（站立/行走/死亡、
//      地图特效、界面按钮等）都按 8 帧/秒放。C++ 的 Was 构造函数默认也是 125ms，
//      所以新增动画千万不要随手写 50 / 33 这种"看着顺眼"的数字，必须查 lua 有没有覆盖。
// ============================================================================

#include <cstdint>

namespace AnimRate
{
// tcp/tca/was 资源默认（lua 资源\直读\tcp.lua:97 帧率 = 1/8）
constexpr uint32_t kDefault  = 125;   // 8 帧/秒

// 角色动作（lua 对象\基类\动作.lua:71 只给 run 覆盖）
constexpr uint32_t kRun      = 77;    // 1/13

// 战斗动作（见上表）
constexpr uint32_t kWuGongFuFa = 20;  // 1/50
constexpr uint32_t kWuGong     = 40;  // 1/25
constexpr uint32_t kWuGongCombo= 33;  // 1/30
constexpr uint32_t kFuFa       = 33;  // 1/30
constexpr uint32_t kFaShu      = 50;  // 1/20（施法动作 + 技能特效 magic/*.tca）
constexpr uint32_t kWuShang    = 50;  // 1/20
constexpr uint32_t kWuShangDef = 67;  // 1/15
constexpr uint32_t kFaShang    = 71;  // 1/14
constexpr uint32_t kWuFan      = 71;  // 1/14
constexpr uint32_t kBuZhuo     = 50;  // 1/20

// 状态特效 / addon
constexpr uint32_t kAddon      = 50;  // 1/20
constexpr uint32_t kBuffDefault= 50;  // BUFF库 未登记 id：帧率 20

inline uint32_t BuffMs(int fps) { return (fps > 0) ? (uint32_t)(1000 / fps) : kBuffDefault; }
}   // namespace AnimRate
