#pragma once
// ============================================================================
//  TaskBuff -- BUFF 型任务（lua 任务脚本 是否BUFF=true）
//
//  lua 口径（lua\scripts-Server配置\task\buff\*.lua）：
//    · 任务本身不进任务栏（是否BUFF=true，任务窗过滤掉）
//    · self.时间 = os.time() + 时长         ← 到期时间戳
//    · 任务:任务更新 / 任务上线：到期就 self:删除()
//    · 任务取详情：'剩余时间 X 分钟' 这类富文本
//    · 效果：经验倍率（双倍/五倍/祝福券=三倍）、禁暗雷（摄妖香）、
//            战斗结束回血蓝（六脉/玉枢/疏筋的 HP/MP 池）、vip 战斗后全满
//
//  存储：任务「数据」blob 里
//    { 时间 = 到期时间戳, 冻结 = bool, 剩余时间 = 冻结时剩秒,
//      HP = 回血池余额, MP = 回蓝池余额 }
// ============================================================================

#include <string>

namespace TaskBuff
{
    struct Def
    {
        const char* name;        // 任务名（= lua 脚本名）
        int         expMul;      // 经验倍率（0 = 不影响经验）
        bool        disableWild;  // 摄妖香：任务触发暗雷 → false
        bool        fullHeal;    // vip 特权：每场战斗后血蓝全满
        long long   hpPool;      // 战斗后回血池（0 = 无）
        long long   mpPool;      // 战斗后回蓝池
        int         hours;       // 领取默认时长（小时）
        int         minutes;     // 不足一小时时用（如 移魂换魄简 30 分钟），hours=0 且 minutes>0 时生效
        int         maxHours;    // 可叠加上限（0 = 不限制）
        int         detailStyle; // 1=分钟  2=分钟+HP/MP  3=固定文案
        const char* fixedText;   // detailStyle 3 用
    };

    const Def* Find(const std::string& name);
    const Def* All(int* count);

    // lua NPC菜单 → 任务:添加任务(玩家, 小时数)：按 (NPC脚本, 选项flag) 定小时数，0 = 不适用
    int HoursOf(const std::string& npcScript, const std::string& flag);

    // lua 添加任务 / 增加时长：已有就叠加剩余时间
    bool GrantHours(long long roleId, const std::string& name, int hours, std::string* err = nullptr);
    // 按目录默认时长给（道具类 buff：摄妖香/六脉化神丸…）
    bool GrantDefault(long long roleId, const std::string& name, std::string* err = nullptr);

    // 删除 buff 对应的任务行（lua 任务:删除()，百里香解除摄妖香用）
    bool Clear(long long roleId, const std::string& name, std::string* err = nullptr);

    // 剩余秒数（0 = 没有该 buff / 已到期）
    long long Remaining(long long roleId, const std::string& name);

    // 当前经验倍率：双倍 2 / 五倍 5 / 祝福券 3，同时有效取最大；都没有返回 1
    int ExpMultiplier(long long roleId);

    // 摄妖香：lua 任务:任务触发暗雷 返回 false → 不遇暗雷
    bool WildDisabled(long long roleId);

    // 战斗结束结算：needHp/needMp = 当前缺口（最大-当前），按池上限扣减后返回该补多少
    struct HealResult { long long hp = 0; long long mp = 0; bool fullHeal = false; };
    HealResult OnBattleEnd(long long roleId, long long needHp, long long needMp);

    // 剩余回血池（详情用）
    void PoolLeft(long long roleId, const std::string& name, long long* hp, long long* mp);

    // lua 任务更新/任务上线：到期的自删；返回删除条数
    int TickExpire(long long roleId);

    // 冻结 / 解冻（lua 冻结双倍 / 恢复冻结）
    bool Freeze(long long roleId, const std::string& name);
    bool Unfreeze(long long roleId, const std::string& name);

    // 任务详情
    std::string DetailText(long long roleId, const std::string& name);
}
