#pragma once
// ============================================================================
//  MountControl.hpp -- 坐骑管制召唤兽的战斗加成（对齐 lua 召唤:刷新属性 末尾）
//
//  Lua 侧链路：
//    坐骑.lua   坐骑_管制召唤(nid) -> self.管制[nid] = __召唤[nid]; 召唤.被管制 = self.nid
//    召唤\算法.lua  刷新属性() 末尾：
//         if self.被管制 and __坐骑[nid] then
//             for k,v in pairs(zj.技能) do v:计算(zj, self) end
//         end
//    -> 每个坐骑技能脚本（scripts\skill\坐骑\<名称>.lua 的 计算）直接改 召唤：
//         最大气血/气血 += floor(最大气血 * hp%  * 0.01)
//         最大魔法/魔法 += floor(最大魔法 * mp%  * 0.01)
//         攻击      += floor(攻击     * ap%  * 0.01)
//         速度      += floor(速度     * sp%  * 0.01)
//         抗性.xxx  += 点数（命中率/致命/连击/狂暴/忽视防御/抗雷.../加强仙法）
//    注意顺序：Lua 先在 刷新属性 里把抗性逐项封顶 75，然后才叠坐骑技能（注释称上限 95，代码未二次封顶）。
//    本模块只负责「聚合并施加」，不改存档（存档里的四维是基础值，与 Lua 一致）。
// ============================================================================

#include <string>
#include <vector>
#include "core/MountStore.hpp"

struct Unit;

namespace MountControl
{
    // 一场战斗里对单只召唤兽生效的坐骑加成（多技能/多只坐骑叠加后的总和）
    struct Bonus
    {
        MountStore::SkillEffect sum;          // 百分比 + 抗性点数合计
        int    mountLevel = 0;                // 管制它的坐骑等级（日志用）
        std::string mountName;                // 坐骑名（日志用）
        int    skillCount = 0;                // 参与计算的技能数

        bool Any() const
        {
            return sum.hpPct > 0 || sum.mpPct > 0 || sum.atkPct > 0 || sum.spdPct > 0 ||
                   sum.hit > 0 || sum.zhiMing > 0 || sum.combo > 0 || sum.kuangBao > 0 ||
                   sum.ignoreDefRate > 0 || sum.ignoreDefDegree > 0 ||
                   sum.kangLei > 0 || sum.kangShui > 0 || sum.kangFeng > 0 ||
                   sum.kangHuo > 0 || sum.kangGuiHuo > 0 ||
                   sum.kangWuli > 0 || sum.kangZhenShe > 0 || sum.kangZhongDu > 0 ||
                   sum.kangSanShi > 0 ||
                   sum.kangFengYin > 0 || sum.kangHunLuan > 0 || sum.kangHunShui > 0 ||
                   sum.kangYiWang > 0 ||
                   sum.ampLei > 0 || sum.ampHuo > 0 || sum.ampGuiHuo > 0 ||
                   sum.ampShui > 0 || sum.ampFeng > 0;
        }
    };

    // 取「管制 summonNid 的那只坐骑」的加成；roleRace 用于定位坐骑存档文件。
    // 返回 true 表示确实有坐骑在管制它（技能数为 0 时也返回 true，与 Lua 一致：
    // 被管制就刷新，只是没技能可算）。
    bool BonusFor(long long roleId, int roleRace, const std::string& summonNid, Bonus* out);

    // 把加成施加到战斗单位（气血/魔法/攻击/速度 百分比，抗性/加强仙法 点数）
    void ApplyToUnit(const Bonus& b, Unit& u);

    // 展示用（属性窗/抗性窗）：百分比部分只加到 最大气血/最大魔法/攻击/速度 上，
    // 与 ApplyToUnit 的 floor 规则一致；不改存档。
    void ApplyToStats(const Bonus& b, double* maxHp, double* maxMp,
                      double* atk, double* speed);

    // 抗性窗用：按 lua 数据\抗性库.lua 的分组展开成「字段名 -> 数值」
    //   group: 0=法术抗性 1=物理属性 3=法术增强（与客户端窗口分组一致）
    struct ResistRow { std::string name; double value = 0; int group = 0; };
    void CollectResistRows(const Bonus& b, std::vector<ResistRow>* out);

    // 调试/日志：一行摘要
    std::string Describe(const Bonus& b);
}
