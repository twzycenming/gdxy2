#include "BattleField.h"

#include <string>
#include "BattleFormula.h"
#include "BattleTalk.hpp"
#include "SkillData.h"
#include "SkillCast.h"
#include "MonsterData.h"
#include "SummonData.h"
#include "BattleItems.h"
#include "Inventory.h"
#include "Neidan.h"
#include "core/ChildStore.hpp"
#include "core/ItemUse.hpp"   // ItemScriptType：判定 双加药（脚本 类型=3）
#include "utils.hpp"

#include <cmath>
#include <cstring>
#include <algorithm>

// lua 每个技能对象各自保存熟练度。英雄不能用一张技能表的平均值计算；
// 召唤兽/怪物没有 skillProfs 时继续走单位统一熟练度。
static double BattleSkillProf(const Unit& u, int skillId)
{
    const size_t n = std::min(u.skills.size(), u.skillProfs.size());
    for (size_t i = 0; i < n; ++i)
        if (u.skills[i] == skillId) return u.skillProfs[i];
    return u.prof;
}

// 龙卷雨击 参数（skill\龙宫\龙卷雨击.lua）—— 保留给没带技能表的旧调用
static const int    SKILL_LONGJUAN_ID   = 801;
static const double SKILL_LONGJUAN_MP   = 0.107;   // floor(熟练度 * 0.107)

// 异常状态互斥（服务端各状态脚本的 BUFF:BUFF添加后 里 目标:删除BUFF(...)）
//   混乱 301  → 删 昏睡 201、遗忘 1701     （谗言相加.lua:103-104）
//   昏睡 201  → 删 混乱 301、遗忘 1701     （催眠咒.lua:119-120）
//   封印 401  → 删 混乱、昏睡、中毒、遗忘  （四面楚歌.lua:133-136）
//   遗忘 1701 → 删 混乱 301、昏睡 201      （麻沸散.lua:99-100）
// 中毒没有互斥删除，可以和其他状态共存。
static bool BuffMutuallyExclusive(int newCtrl, int oldCtrl)
{
    if (newCtrl == oldCtrl) return false;
    switch (newCtrl)
    {
    case SCTRL_HUNLUAN:
        return oldCtrl == SCTRL_HUNSHUI || oldCtrl == SCTRL_YIWANG;
    case SCTRL_HUNSHUI:
        return oldCtrl == SCTRL_HUNLUAN || oldCtrl == SCTRL_YIWANG;
    case SCTRL_FENGYIN:
        return oldCtrl == SCTRL_HUNLUAN || oldCtrl == SCTRL_HUNSHUI ||
               oldCtrl == SCTRL_ZHONGDU || oldCtrl == SCTRL_YIWANG;
    case SCTRL_YIWANG:
        return oldCtrl == SCTRL_HUNLUAN || oldCtrl == SCTRL_HUNSHUI;
    default:
        return false;
    }
}

BattleField::BattleField()
{
    rng_ = Rng(0xC0FFEEu);
}

void BattleField::ForceFinish()
{
    for (auto& u : units_) {
        if (u.enemy) {
            u.hp = 0;
            u.alive = false;
            u.vanish = true;
        }
    }
    finished_ = true;
    phase_ = Finished;
}

#ifdef GDXY2_ENABLE_DEBUG_HOOKS
// 自检专用：给某格挂一个控制类 BUFF（不出现在 release 版）
void BattleField::DbgApplyBuff(int pos, int ctrl, int rounds)
{
    if (!At(pos)) return;
    BuffInst b;
    b.skillId = 0;
    b.buffId  = 9000 + ctrl;
    b.name    = "自检BUFF";
    b.ctrl    = ctrl;
    b.rounds  = rounds;
    ActiveBuff ab; ab.pos = pos; ab.b = b;
    buffs_.push_back(ab);
    Action on;
    on.kind = ActKind::JiaBF; on.pos = pos; on.target = pos;
    on.id = b.buffId; on.value = rounds;
    pending_.push_back(on);
    Log("[DBG] pos%d 挂上自检 BUFF ctrl=%d 回合=%d\n", pos, ctrl, rounds);
}

// 自检专用：按【真实 BUFF id】挂状态特效（走与正常技能完全相同的 加BF 链路）
void BattleField::DbgApplyBuffFx(int pos, int buffId, int rounds)
{
    if (!At(pos) || buffId <= 0) return;
    BuffInst b;
    b.skillId = 0;
    b.buffId  = buffId;
    b.name    = "自检特效";
    b.rounds  = (rounds > 0) ? rounds : 99;
    ActiveBuff ab; ab.pos = pos; ab.b = b;
    buffs_.push_back(ab);
    Action on;
    on.kind = ActKind::JiaBF; on.pos = pos; on.target = pos;
    on.id = buffId; on.value = b.rounds;
    pending_.push_back(on);
    Log("[DBG] pos%d 挂上自检状态特效 id=%d\n", pos, buffId);
}
#endif

void BattleField::Clear()
{
    units_.clear();
    pending_.clear();
    cmds_.clear();
    shadowHp_.clear();
    offHp_.clear();
    offMp_.clear();
    buffs_.clear();
    guardOf_.clear();
    guardUsed_.clear();
    summonReserve_.clear();
    wokeList_.clear();
    earlyEnd_ = false;
    fleeOk_   = false;
    phase_ = None;
    timer_ = 0.0f;
    round_ = 0;
    finished_ = false;
    viewBusy_ = false;
    pendingReady_ = false;
}

Unit& BattleField::AddUnit(int pos, bool enemy, const std::string& name)
{
    units_.push_back(Unit());
    Unit& u = units_.back();
    u.pos   = pos;
    u.enemy = enemy;
    u.name  = name;
    // lua 战斗对象有「原名」字段：野怪显示「飞鱼宝宝/飞鱼头领」时，原名仍是「飞鱼」。
    // 名字本身就是召唤库模板的敌人，先按原名记一份，捕捉/Catchable 都查它。
    if (const SummonTpl* st = SummonByName(name.c_str()))
    {
        u.originName = st->name;
        u.catchable  = true;
    }
    return u;
}

Unit* BattleField::At(int pos)
{
    for (auto& u : units_)
        if (u.pos == pos) return &u;
    return nullptr;
}

bool BattleField::SetUnitPresent(int pos, bool present)
{
    if (offHp_.size() != units_.size()) { offHp_.assign(units_.size(), 0.0); offMp_.assign(units_.size(), 0.0); }
    for (size_t i = 0; i < units_.size(); ++i) {
        Unit& u = units_[i];
        if (u.pos != pos) continue;

        if (!present) {
            if (!u.alive && u.vanish) return false;         // 已经不在队里
            // 清掉它身上的 BUFF / 状态特效
            for (size_t b = 0; b < buffs_.size(); ) {
                if (buffs_[b].pos == pos) {
                    RevertBuffStats(u, buffs_[b].b);
                    Action off;
                    off.kind = ActKind::JianBF; off.pos = pos; off.target = pos;
                    off.id = buffs_[b].b.buffId;
                    pending_.push_back(off);
                    buffs_.erase(buffs_.begin() + b);
                } else ++b;
            }
            u.alive  = false;
            u.vanish = true;
            // lua 对象\召唤\战斗.lua:50 召唤:战斗_结束 —— 退场时把【当时的气血/魔法】写回
            // 召唤本体（死亡按 10% 留底），所以再上场时用的就是这份值，不是满血。
            // 本工程没有"召唤本体"这一层，先把值记在 offHp_/offMp_ 上，等它重新上场再取。
            {
                const double leaveHp = (u.hp > 0.0) ? u.hp : std::floor(u.maxHp * 0.1);
                const double leaveMp = (u.mp > 0.0) ? u.mp : std::floor(u.maxMp * 0.1);
                if (i < offHp_.size()) { offHp_[i] = leaveHp; offMp_[i] = leaveMp; }
            }
            u.hp     = 0;
            if (i < shadowHp_.size()) shadowHp_[i] = 0;
            // 内丹特效（不是普通 BUFF，单独记的）也要一起摘掉
            if (i < neidanFx_.size() && neidanFx_[i] > 0) {
                Action off;
                off.kind = ActKind::JianBF; off.pos = pos; off.target = pos;
                off.id = neidanFx_[i];
                pending_.push_back(off);
                neidanFx_[i] = 0;
            }
            Log("[SUMMON] pos%d %s 离队\n", pos, u.name.c_str());
            return true;
        }

        if (u.alive && !u.vanish) return false;             // 已经在队里
        // 重新上场 = lua 战场:加入(位置+5, v) 新建对象 → 旧兽残留的 BUFF 一律不能带回来
        // （封印会让怪物 随机敌方存活目标() 直接跳过这一格）
        for (size_t b = 0; b < buffs_.size(); ) {
            if (buffs_[b].pos == pos) {
                Action off;
                off.kind = ActKind::JianBF; off.pos = pos; off.target = pos;
                off.id = buffs_[b].b.buffId;
                pending_.push_back(off);
                buffs_.erase(buffs_.begin() + b);
            } else ++b;
        }
        u.alive  = true;
        u.vanish = false;
        // 回场用离场时记下的气血/魔法（lua 战斗_结束 写回召唤本体），没有记录才满血
        u.hp     = (i < offHp_.size() && offHp_[i] > 0.0) ? std::min(offHp_[i], u.maxHp) : u.maxHp;
        u.mp     = (i < offMp_.size() && offMp_[i] >= 0.0) ? std::min(offMp_[i], u.maxMp) : u.maxMp;
        if (i < shadowHp_.size()) shadowHp_[i] = u.hp;
        if (i < cmds_.size()) { cmds_[i].kind = 1; cmds_[i].target = 0; cmds_[i].skill = 0; }
        if (i < guardOf_.size())   guardOf_[i]   = 0;
        if (i < guardUsed_.size()) guardUsed_[i] = false;
        // 内丹特效重新挂上（服务端 召唤兽参战 时会再走一遍 切换内丹BUFF）
        // 被动加成在 Begin() 已算过，这里不再 NeidanApplyPassive（否则叠两份），
        // 直接复用 neidanP_ 缓存里的 fxId。
        {
            const int fx = (i < neidanP_.size()) ? neidanP_[i].fxId : 0;
            if (i < neidanFx_.size() && fx > 0 && neidanFx_[i] == 0) {
                neidanFx_[i] = fx;
                Action on;
                on.kind = ActKind::JiaBF; on.pos = pos; on.target = pos;
                on.id = fx;
                pending_.push_back(on);
                Log("[NEIDAN] 内丹特效 pos%d id=%d（重新参战）\n", pos, fx);
            }
        }
        Log("[SUMMON] pos%d %s 进队 血=%.0f 法=%.0f 攻=%.0f 速=%.0f 亲密=%.0f 内丹=%d\n",
            pos, u.name.c_str(), u.maxHp, u.maxMp, u.atk, u.speed, u.intimacy,
            (int)u.neidan.size());
        return true;
    }
    return false;
}

void BattleField::Begin()
{
    buffs_.clear();
    for (auto& u : units_) {
        // ★ 对齐 lua 战斗\对象\对象.lua:50  self.气血 = 对象.气血 / self.魔法 = 对象.魔法
        //   服务端进入战斗【不补血】：人物/召唤兽带的是存档里的当前气血，怪物才是满血。
        //   这里原来一律 h->maxHp，会和战斗结束回写（main 的 ExitBattle）互相抵消，
        //   变成"每场战斗都满血入场"，与 lua 不一致。
        //   只在数据缺失（<=0，说明没读到存档）时兜底满血，避免一上场就是尸体。
        if (u.hp <= 0.0) u.hp = u.maxHp;
        if (u.mp <  0.0) u.mp = u.maxMp;
        u.alive   = true;
        u.vanish  = false;
        u.defending = false;
    }
    // ---- P5.2：内丹（参战即生效；内丹作用在召唤兽自己身上）----
    neidanP_.assign(units_.size(), NeidanParams());
    for (size_t i = 0; i < units_.size(); ++i)
    {
        Unit& u = units_[i];
        if (u.neidan.empty()) continue;

        // 参战前先把属性回到干净基数，避免重复进队/重开局把加成叠两份
        const NeidanParams p = NeidanCompute(u);
        neidanP_[i] = p;
        NeidanApplyPassive(u, p);

        Log("[NEIDAN] %s 内丹=%d 反震=%.2f%%/%.2f%% 躲闪+%.2f%% 开天=%.2f%% 法狂=%.2f%%/%.2f%%"
            " 反击=%.2f%%/%d次 法连=%.2f%%/%d次 隔山=%.2f%%/%.2f%% 暗渡=%.2f%% 附法=%d\n",
            u.name.c_str(), (int)u.neidan.size(),
            p.fanZhenRate, p.fanZhenDeg, p.dodgeAdd, p.kaiTian,
            p.spellKbRate, p.spellKbDeg,
            p.counterRate, (int)p.counterCount,
            p.lianRate, (int)p.lianCount,
            p.geShaRate, p.geShaPct, p.ignoreGap, p.nFuFa);
        for (int f = 0; f < p.nFuFa; ++f)
            Log("[NEIDAN]   附法 %s 几率=%.2f%% 伤害=%.0f\n",
                p.fufa[f].name, p.fufa[f].rate, p.fufa[f].dmg);
        for (int a = 0; a < p.nAct; ++a)
            Log("[NEIDAN]   主动 %s 牺牲=%.2f%% 伤害=%.2f%%\n",
                p.act[a].name, p.act[a].pct1, p.act[a].pct2);
    }

    round_        = 0;
    finished_     = false;
    pendingReady_ = false;
    pending_.clear();
    neidanFx_.clear();
    viewBusy_     = false;
    phase_        = Enter;
    timer_        = 0.8f;          // 对应 进入战斗 的等待

    // ---- 内丹特效 BUFF（服务端 进入战斗 逐只召唤兽 切换内丹BUFF）----
    //  17 个内丹共 4 组 id，BUFF 名字统一是"内丹特效"，BUFF添加前 删掉上一个，
    //  所以一只召唤兽身上只留【最后挂上去】那一个；这里一次性挂出来，
    //  之后靠 JianBF（离队）摘掉，回合推进时不再重复挂。
    neidanFx_.assign(units_.size(), 0);
    {
        bool any = false;
        for (size_t i = 0; i < units_.size(); ++i) {
            const int fx = neidanP_[i].fxId;
            if (fx <= 0) continue;
            neidanFx_[i] = fx;
            Action bf;
            bf.kind   = ActKind::JiaBF;
            bf.pos    = units_[i].pos;
            bf.target = units_[i].pos;
            bf.id     = fx;
            pending_.push_back(bf);
            any = true;
            Log("[NEIDAN] 内丹特效 pos%d id=%d（%s）\n", units_[i].pos, fx, units_[i].name.c_str());
        }
        // 有特效要挂：让主循环先把这批 JiaBF 取走再进入回合
        if (any) pendingReady_ = true;
    }

    Log("[BATTLE] field enter, %d units\n", (int)units_.size());
}

// ---------------------------------------------------------------------------
//  五阶段推进
// ---------------------------------------------------------------------------
void BattleField::Update(float dt)
{
    if (finished_ || phase_ == None) return;

    if (noticeTtl_ > 0.0f) {          // 提示只在没被主循环取走时自己过期
        noticeTtl_ -= dt;
        if (noticeTtl_ <= 0.0f) notice_.clear();
    }
    if (pendingReady_) return;          // 等主循环把动作取走
    if (viewBusy_)     return;          // 等表现层播完

    if (phase_ == Menu && menuPaused_) return;   // 选药中（道具窗开着）：倒计时冻结

    timer_ -= dt;
    if (timer_ > 0.0f) return;

    switch (phase_)
    {
    case Enter:      DoRoundStart(); break;
    case RoundStart: DoMenu();       break;
    case Menu:       DoSimulate();   break;
    case Simulate:   DoRoundEnd();   break;
    case RoundEnd:   DoRoundStart(); break;   // 下一回合
    case Finished:   break;
    }
}

void BattleField::DoRoundStart()
{
    if (round_ >= maxRounds) { finished_ = true; phase_ = Finished; return; }

    ++round_;
    for (auto& u : units_) u.defending = false;
    earlyEnd_ = false;
    fleeOk_   = false;
    wokeList_.clear();

    // 保护是"本回合"的：每回合重新点，替挡一次就作废（服务端 已保护 标志）。
    // 注意：保护【关系】本身也要清 —— 服务端每回合的 保护 是从本回合指令表里
    // 重新生成的（置指令 :551-555），上一回合点的 保护 不会延续。
    // 清理不干净会出现"这回合点了防御，却还去替上回合的目标挡刀"。
    if ((int)guardUsed_.size() != (int)units_.size())
        guardUsed_.assign(units_.size(), false);
    for (size_t i = 0; i < guardUsed_.size(); ++i) guardUsed_[i] = false;
    if ((int)guardOf_.size() != (int)units_.size())
        guardOf_.assign(units_.size(), 0);
    for (size_t i = 0; i < guardOf_.size(); ++i) guardOf_[i] = 0;

    // 反击次数按服务端口径是"每回合"的预算（借力打力：一回合内 X% 几率反击、共 N 次），
    // 所以每回合开局把预算补满，而不是整场只给一次。
    for (size_t i = 0; i < units_.size(); ++i) {
        if (i >= neidanP_.size()) break;
        units_[i].fanJiCount = neidanP_[i].counterCount;
    }

    // ---- 中毒：回合开始结算（服务端 BUFF:BUFF回合开始）----
    //   Lua 中毒 BUFF 的 回合开始 才是掉血点：先掷 挣脱率（=100-命中率）→ 掉【当前毒伤】全额
    //   → 毒伤 ×0.75；回合结束只判"回合数到了没"。C++ 原来是"回合结束固定 30%、不衰减、不挣脱"。
    TickBuffRoundStart();

    phase_ = RoundStart;
    timer_ = 0.25f;
    Log("[BATTLE] round %d start\n", round_);
}

void BattleField::DoMenu()
{
    cmds_.assign(units_.size(), Cmd());
    playerIdx_ = -1;
    heroIdx_   = -1;
    summonPending_ = false;

    for (size_t i = 0; i < units_.size(); ++i)
    {
        Unit& u = units_[i];
        cmds_[i].kind = 1;

        // 主角这一格：倒地（alive=false 但还躺在场上）也要认下来。
        //   对齐 lua 服务端 战场.lua:_阶段_打开菜单 —— 对 是否玩家 的对象一律
        //   v:打开菜单(60)，倒地的角色照样占着"等待表"这一格；战斗对象:执行自动
        //   里 self.指令/目标 就是照抄这一格、sum.指令/目标 照抄召唤兽那一格，
        //   然后 等待表[k] = nil（从不等"倒地的角色还能不能出指令"）。
        //   C++ 原来只把活着的主角记进 playerIdx_，英雄一倒地 SubmitCommand 就找不到
        //   指令位直接 return，summonPending_ 开不起来 → 自动战斗卡 60 秒倒计时。
        if (heroIdx_ < 0 && !u.enemy && !u.isSummon && !u.isChild &&
            !u.isPartner && !u.isPartnerPet && !u.isMate)
            heroIdx_ = (int)i;

        if (!u.alive) continue;

        // 孩子（服务端 对象.lua:779-785）：指令恒为空，不出手；
        // 也不进 遍历我方/遍历敌方，因此不会被选中为攻击/法术目标。
        if (u.isChild) { cmds_[i].kind = 0; continue; }
        // 队友（团队战斗里别的客户端控制的人）：本进程不出他的指令，
        //   但他仍然算「我方单位」——敌人可以选中他（要的就是这个效果）。
        if (u.isMate) { cmds_[i].kind = 0; continue; }

        // 伙伴（机器人）：lua 战斗\对象\对象.lua:558 机器人指令()
        //   · 辅助法术：冷到点（首次上场那一回合）就用，用完把冷却记成「回合数 + 5」
        //   · 日常法术：辅助在冷却里就用它；MP 不够 / 技能没登记 → 退回物理
        //   目标：增益类打我方（首目标 = 自己），伤害/控制类打随机敌方存活目标
        //   ★ 这里必须 continue：伙伴不参与 playerIdx_ 指派，玩家指令菜单只管主角
        if (u.isPartner)
        {
            auto pickPartnerSkill = [&](int sid) -> const SkillDef* {
                const SkillDef* s = (sid > 0) ? FindSkill(sid) : 0;
                if (!s || s->kind == SKK_UNSUPPORTED) return 0;
                if (u.mp < SkillMpCost(s, u.prof)) return 0;
                return s;
            };
            const SkillDef* useSk = 0;
            if (u.partnerAuxSkill > 0 && round_ >= u.partnerAuxCd) {
                useSk = pickPartnerSkill(u.partnerAuxSkill);
                if (useSk) u.partnerAuxCd = round_ + 5;
            }
            if (!useSk) useSk = pickPartnerSkill(u.partnerSkill);

            if (useSk) {
                const bool allySk = SkillTargetsAlly(useSk);
                int t2 = allySk ? u.pos : RandomOppositePos(u.pos);
                if (!t2) t2 = allySk ? u.pos : FirstAliveEnemy();
                cmds_[i].kind   = 2;
                cmds_[i].skill  = useSk->id;
                cmds_[i].target = t2;
                Log("[PARTNER] pos%d %s 施法 %s → pos%d（辅助冷却至回合 %d）\n",
                    u.pos, u.name.c_str(), useSk->name, t2, u.partnerAuxCd);
            } else {
                int t2 = RandomOppositePos(u.pos);
                if (!t2) t2 = FirstAliveEnemy();
                cmds_[i].kind   = 1;
                cmds_[i].target = t2;
                Log("[PARTNER] pos%d %s 物理 → pos%d\n", u.pos, u.name.c_str(), t2);
            }
            continue;
        }

        // 伙伴自带的召唤兽：机器人生成.lua 机器人功能.战斗召唤指令 = '物理'
        //   → 永远物理打随机敌方存活目标，不参与玩家菜单（也不进召唤口径）
        if (u.isPartnerPet)
        {
            int t2 = RandomOppositePos(u.pos);
            if (!t2) t2 = FirstAliveEnemy();
            cmds_[i].kind   = 1;
            cmds_[i].target = t2;
            Log("[PARTNER] pos%d %s(伙伴兽) 物理 → pos%d\n", u.pos, u.name.c_str(), t2);
            continue;
        }

        if (!u.enemy)
        {
            // 我方：玩家单位等菜单指令（超时默认物理打第一个活敌）；
            // 召唤兽没有菜单，按服务端 对象/事件.lua:642 随机敌方存活目标() 选目标。
            cmds_[i].kind   = 1;
            cmds_[i].target = u.isSummon ? RandomOppositePos(u.pos) : FirstAliveEnemy();
            if (!cmds_[i].target) cmds_[i].target = FirstAliveEnemy();
            if (playerIdx_ < 0 && !u.isSummon) playerIdx_ = (int)i;   // 指令位只给英雄

            // 召唤兽 AI：自己决定招数（内丹主动 / 仙法 / 物理）
            if (u.isSummon)
            {
                const NeidanParams* np = (i < neidanP_.size()) ? &neidanP_[i] : 0;
                if (np && np->nAct > 0 && u.hp > u.maxHp * 0.3 && rng_.Next01() < 0.25)
                {
                    cmds_[i].kind  = 3;      // 3 = 内丹主动（走 NeidanCastActive）
                    cmds_[i].skill = np->act[rng_.Range(0, np->nAct - 1)].skillId;
                    Log("[AI] pos%d 召唤兽 内丹主动 id=%d\n", u.pos, cmds_[i].skill);
                }
                else
                {
                    const SkillDef* best = 0;
                    for (size_t k = 0; k < u.skills.size(); ++k) {
                        const SkillDef* s2 = FindSkill(u.skills[k]);
                        if (!s2 || s2->kind != SKK_DMG) continue;
                        if (u.mp < SkillMpCost(s2, u.prof)) continue;
                        best = s2;
                        if (s2->family == SKF_XIANFA) break;   // 仙法优先：法连要靠施法才看得到
                    }
                    if (best && rng_.Next01() < 0.6) {
                        cmds_[i].kind   = 2;
                        cmds_[i].skill  = best->id;
                        Log("[AI] pos%d 召唤兽 施法 %s（法连几率看内丹）\n", u.pos, best->name);
                    }
                }
            }
        }
        else
        {
            // 怪物 AI（lua 对象/对象.lua:285-348）：
            //   指令 = {'物理','法术'}[math.random(2)] → 50/50；
            //   再由怪物自己的 施法几率 覆盖：施法几率 >= math.random(100) 才放法术，
            //   写死 0 的怪（如 城东BOSS 8 号、地宫「心」）永远物理。
            //   Unit.castChance：-1 = 表里没写（走 50/50），0 = 强制物理，>0 = 概率。
            // 目标 = 服务端 随机敌方存活目标()：我方全部存活单位（含召唤兽）里随机一个
            int tgt = RandomOppositePos(u.pos);
            if (!tgt) tgt = FirstAliveEnemy();
            cmds_[i].target = tgt;
            Log("[AI] pos%d 随机目标 → pos%d\n", u.pos, tgt);

            bool wantCast = false;
            if (u.castChance < 0)      wantCast = (rng_.Range(1, 2) == 2);   // 50/50
            else if (u.castChance == 0) wantCast = false;                    // 写死物理
            else                        wantCast = (u.castChance >= rng_.Range(1, 100));

            const SkillDef* pick = 0;
            if (wantCast)
            {
                // 随机挑一个「主动技能」里非特殊技能（互相拉血/指定拉血/天魔解体_AI/睡自己）
                // 的伤害技；C++ 侧只按 SKK_DMG 过滤，行为与 lua 的 主动技能 列表一致
                std::vector<const SkillDef*> cand;
                std::vector<const SkillDef*> candAny;   // 纯状态技（含情脉脉/失心疯/魔音摄心…）
                for (size_t k = 0; k < u.skills.size(); ++k) {
                    const SkillDef* s = FindSkill(u.skills[k]);
                    if (!s || s->kind == SKK_UNSUPPORTED) continue;
                    if (u.mp < SkillMpCost(s, u.prof)) continue;
                    if (s->kind == SKK_DMG) cand.push_back(s);
                    else                    candAny.push_back(s);
                }
                // lua 怪物 AI 的 主动技能 是「技能表里所有可用的主动技」，
                // 只要这只怪确实没有伤害技（金刚修罗/惧速修罗/虚无修罗 这类），
                // 就照放状态技，不然表现成「只会物理」，与 lua 不符
                if (cand.empty()) cand = candAny;
                if (!cand.empty()) pick = cand[rng_.Range(0, (int)cand.size() - 1)];
            }
            if (pick) {
                cmds_[i].kind  = 2;
                cmds_[i].skill = pick->id;
                cmds_[i].target = tgt;
                Log("[AI] pos%d 施法 %s\n", u.pos, pick->name);
            }
        }
    }
    (void)SKILL_LONGJUAN_MP;

    phase_ = Menu;
    timer_ = menuTimeout;                 // ★ 60 秒倒计时（战斗_倒时.lua：misc/war/60.tcp 起数）
    Log("[BATTLE] MENU open (%.1fs)\n", (double)menuTimeout);
}

int BattleField::PlayerSummonIndex() const
{
    for (size_t i = 0; i < units_.size(); ++i)
        if (!units_[i].enemy && units_[i].isSummon && units_[i].alive) return (int)i;
    return -1;
}

const std::vector<int>& BattleField::SummonSkills(double* prof) const
{
    static std::vector<int> empty;
    for (size_t i = 0; i < units_.size(); ++i)
        if (!units_[i].enemy && units_[i].isSummon)
        {
            if (prof) *prof = units_[i].prof;

            // 天生技能（召唤库）打头，主动内丹（分光化影/天魔解体/小楼夜哭/青面獠牙）接在后面。
            // 服务端 召唤.技能 里这两类本来就是同一张表：主动内丹 = 类型1 的内丹法术，
            // 参战时跟天生技能一起进 召唤.技能，所以玩家菜单能直接选到。
            summonView_ = units_[i].skills;
            if (i < neidanP_.size())
            {
                const NeidanParams& np = neidanP_[i];
                for (int k = 0; k < np.nAct; ++k)
                {
                    const int id = np.act[k].skillId;
                    if (id <= 0) continue;
                    bool dup = false;
                    for (size_t q = 0; q < summonView_.size(); ++q)
                        if (summonView_[q] == id) { dup = true; break; }
                    if (!dup) summonView_.push_back(id);
                }
            }
            return summonView_;
        }
    if (prof) *prof = 0.0;
    return empty;
}

std::vector<int> BattleField::NeidanActivesAt(int pos) const
{
    std::vector<int> out;
    for (size_t i = 0; i < units_.size(); ++i)
    {
        if (units_[i].pos != pos || i >= neidanP_.size()) continue;
        for (int k = 0; k < neidanP_[i].nAct; ++k)
            if (neidanP_[i].act[k].skillId > 0) out.push_back(neidanP_[i].act[k].skillId);
    }
    return out;
}

int BattleField::NeidanFxAt(int pos, const char** name) const
{
    if (name) *name = 0;
    for (size_t i = 0; i < units_.size(); ++i)
    {
        if (units_[i].pos != pos) continue;
        if (i >= neidanP_.size() || i >= neidanFx_.size()) return 0;
        if (name && neidanP_[i].fxId > 0 && neidanP_[i].fxName[0])
            *name = neidanP_[i].fxName;      // UTF-8，指向 neidanP_ 里的常驻字段
        return neidanFx_[i];
    }
    return 0;
}

void BattleField::SubmitSummonCommand(int kind, int target, int skill)
{
    const int sidx = PlayerSummonIndex();
    if (sidx < 0) { summonPending_ = false; timer_ = 0.0f; return; }

    Unit& su = units_[sidx];
    if ((int)cmds_.size() <= sidx) cmds_.resize(sidx + 1);

    if (kind == 2) {
        // 主动内丹（1209 天魔解体 / 1210 分光化影 / 1211 青面獠牙 / 1212 小楼夜哭）：
        // SkillData 里登记成 kind=SKK_UNSUPPORTED（只登记名字），真正的效果在
        // DoSimulate 的 cmdKind==3 分支（NeidanCastActive），既不花 MP、也不能按
        // 普通法术做 MP 校验，所以这里先把指令类型换过去。
        if (IsNeidanActiveId(skill)) kind = 3;
    }
    if (kind == 2) {
        const SkillDef* s2 = FindSkill(skill);
        if (!s2 || su.mp < SkillMpCost(s2, su.prof)) {
            kind = 1; target = RandomOppositePos(su.pos); skill = 0;
            if (!target) target = FirstAliveEnemy();
        }
    }

    // 内丹主动：目标必须是敌方且这只召唤兽真的有这颗内丹，否则退回随机魔法目标
    if (kind == 3) {
        bool have = false;
        if (sidx < (int)neidanP_.size())
            for (int k = 0; k < neidanP_[sidx].nAct; ++k)
                if (neidanP_[sidx].act[k].skillId == skill) { have = true; break; }
        Unit* d = (target > 0) ? At(target) : 0;
        if (!have || !d || !d->enemy) {
            target = RandomOppositePos(su.pos);
            if (!target) target = FirstAliveEnemy();
            Log("[BATTLE] 内丹指令目标修正: skill=%d have=%d → target=%d\n",
                skill, (int)have, target);
        }
    }

    cmds_[sidx].kind   = kind;
    // kind=3（内丹主动）也要保留玩家点的目标：它是"对敌一个目标"，不能退回随机
    // kind=6 保护 / 9 捕捉 / 10 道具（召唤兽吃药）同样需要保留点选的目标
    cmds_[sidx].target = (kind == 1 || kind == 2 || kind == 3 ||
                          kind == 6 || kind == 9 || kind == 10) ? target : 0;
    cmds_[sidx].skill  = skill;

    Log("[BATTLE] 召唤兽 cmd: kind=%d target=%d skill=%d\n", kind, cmds_[sidx].target, skill);
    summonPending_ = false;
    timer_ = 0.0f;
}

// 内丹参数查询（按位置）
const NeidanParams* BattleField::NeidanOf(int pos) const
{
    for (size_t i = 0; i < units_.size(); ++i)
        if (units_[i].pos == pos && i < neidanP_.size()) return &neidanP_[i];
    return 0;
}

void BattleField::SetForceCombo(int pos, double rate, double count)
{
    for (auto& u : units_)
        if (u.pos == pos) { u.comboRate = rate; u.comboCount = count; }
}

void BattleField::SetForceCounter(int pos, double rate, double count)
{
    for (size_t i = 0; i < units_.size(); ++i) {
        if (units_[i].pos != pos) continue;
        units_[i].fanJiRate   = rate;
        units_[i].fanJiCount  = count;
        if (i < neidanP_.size()) {
            neidanP_[i].counterRate  = rate;   // 公式层读这里
            neidanP_[i].counterCount = count;   // DoRoundStart 每回合补满
        }
    }
}

void BattleField::SetHeroSkills(const std::vector<int>& ids, double prof,
                                const std::vector<double>& skillProfs)
{
    heroSkills_ = ids;
    heroSkillProfs_ = skillProfs;
    heroProf_   = prof;
    // 只刷"非敌方且非召唤兽"的单位（英雄/队友）。
    // 召唤兽的技能来自 召唤库 的 天生技能，熟练度也有自己的口径，不能被英雄技能表顶掉
    // —— 之前没排除 isSummon，若在召唤兽上场后再调一次这里，天生技能会整体丢失。
    // 伙伴(机器人)与它的召唤兽同样有自己的指令/数值，也不跟着英雄技能表走。
    for (auto& u : units_)
        if (!u.enemy && !u.isSummon && !u.isPartner && !u.isPartnerPet) {
            u.skills = ids;
            u.skillProfs = skillProfs;
            u.prof = prof;             // 旧调试单位/缺明细时的兜底
            u.rage = 20000;            // 怨气：够放法宝（消耗 351）
        }
    Log("[SKILL] hero skills=%d prof=%.0f（各技能独立熟练度=%d）\n",
        (int)ids.size(), prof, (int)skillProfs.size());
}

int BattleField::SkillOwnerIndex() const
{
    if (playerIdx_ >= 0 && playerIdx_ < (int)units_.size()) return playerIdx_;
    for (size_t i = 0; i < units_.size(); ++i)
        if (!units_[i].enemy && units_[i].alive && !units_[i].isSummon &&
            !units_[i].isChild && !units_[i].isPartner && !units_[i].isPartnerPet) return (int)i;
    return -1;
}

// P4：主循环（BattleMenu）把玩家选择回填进来
void BattleField::SubmitCommand(int kind, int target, int skill)
{
    if (phase_ != Menu) return;

    int idx = playerIdx_;
    // 主角倒地时 playerIdx_ 是 -1（DoMenu 只把活着的主角记进去），先认回主角格。
    //   ★ 不能退化成"随便找一个活着的己方单位"：伙伴/召唤兽/队友（isMate）都有
    //   自己的指令来源，lua 服务端 打开菜单 也是各开各的菜单，谁也不能顶替主角。
    if (idx < 0 || idx >= (int)units_.size()) {
        if (heroIdx_ >= 0 && heroIdx_ < (int)units_.size() && !units_[heroIdx_].enemy)
            idx = heroIdx_;
    }
    if (idx < 0 || idx >= (int)units_.size()) {
        // 兜底：只有找不到「主角格」的异常编队才会走到这里。同样只认己方普通单位，
        //   伙伴(机器人)/召唤兽/孩子都有自己的指令来源；队友(isMate)是别的客户端
        //   控制的人，更不能被本进程的菜单顶掉指令。
        for (size_t i = 0; i < units_.size(); ++i)
            if (!units_[i].enemy && units_[i].alive && !units_[i].isSummon &&
                !units_[i].isChild && !units_[i].isPartner && !units_[i].isPartnerPet &&
                !units_[i].isMate)
            { idx = (int)i; break; }
    }
    if (idx < 0 || idx >= (int)units_.size()) return;
    if ((int)cmds_.size() <= idx) cmds_.resize(idx + 1);

    // ---- 主角倒地：这一格不出手，但菜单等待必须结束（对齐 lua）----
    //   lua 战斗对象:回合演算 第一句 `if self.是否死亡 ... then return 数据`，
    //   倒地角色本回合不出手；而 战场.lua:_阶段_打开菜单 的等待表里，
    //   战斗对象:执行自动 会在 3 秒时把这一格清掉（sum.指令 照常回填）。
    //   C++ 原来在这里直接 return，summonPending_ 永远是 false，自动战斗每回合
    //   都干等满 60 秒倒计时 —— 就是"人物倒地、召唤兽还站着 → 卡在倒计时"。
    //   现在：召唤兽在场就打开它的等待，把回合交给它（自动战斗随后照常
    //   SubmitSummonCommand 交兽的指令）；没有可出指令的单位就立刻结束菜单等待。
    if (!units_[idx].alive) {
        const int sidx = PlayerSummonIndex();
        summonPending_ = (sidx >= 0);
        timer_         = summonPending_ ? menuTimeout : 0.0f;
        Log("[BATTLE] 主角倒地，跳过英雄指令：召唤兽在场=%d（pos%d）\n",
            (int)(sidx >= 0), (sidx >= 0) ? units_[sidx].pos : 0);
        return;
    }

    // 法术要过 MP 检查（服务端 法术施放 里第一条就是查魔法不足）
    if (kind == 2) {
        const SkillDef* s = FindSkill(skill);
        if (!s) {
            Log("[SKILL] 没找到技能 id=%d，退回物理攻击\n", skill);
            kind = 1; target = FirstAliveEnemy(); skill = 0;
        } else {
            const double mpCost = SkillMpCost(s, BattleSkillProf(units_[idx], skill));
            if (units_[idx].mp < mpCost) {
                Log("[SKILL] MP 不足（需要 %.0f，有 %.0f），退回物理攻击\n", mpCost, units_[idx].mp);
                kind = 1; target = FirstAliveEnemy(); skill = 0;
            }
        }
    }

    Cmd& c = cmds_[idx];
    c.kind  = kind;
    // 需要点目标的指令：物理/法术/保护(Q6)/捕捉(Q9)/道具(Q10)
    c.target = (kind == 1 || kind == 2 || kind == 6 || kind == 9 || kind == 10) ? target : 0;
    c.skill = skill;            // 法术 = 技能 id；召唤 = 备用召唤兽下标；道具 = 道具 id

    Log("[BATTLE] player cmd: kind=%d target=%d skill=%d\n", kind, c.target, c.skill);

    // 召唤兽在场 → 接着开召唤兽指令面板（Lua：人物菜单回复后再开 召唤菜单）
    const int sidx = PlayerSummonIndex();
    if (sidx >= 0 && kind != 5) {   // 5=逃跑，直接结束战斗，不再等召唤兽
        summonPending_ = true;
        timer_         = menuTimeout;
        Log("[BATTLE] 等待召唤兽指令（pos%d）\n", units_[sidx].pos);
        return;
    }
    timer_ = 0.0f;            // 立刻结束菜单等待，下一帧进演算
}

int BattleField::FirstAliveEnemy() const
{
    // 孩子不可被攻击（服务端 遍历敌方 不含 21..30），选目标一律跳过
    for (const auto& u : units_)
        if (u.enemy && u.alive && !u.isChild) return u.pos;
    return 0;
}

int BattleField::LowestHpEnemy() const
{
    int best = 0;
    double minHp = 1e18;
    for (const auto& u : units_) {
        if (!u.enemy || !u.alive || u.isChild) continue;
        if (u.hp < minHp) { minHp = u.hp; best = u.pos; }
    }
    return best;
}

// ---------------------------------------------------------------------------
//  回合演算：把"谁打谁、打多少"变成动作序列
// ---------------------------------------------------------------------------
void BattleField::DoSimulate()
{
    // 上一阶段（如 回合结束 摘状态 JianBF）还没被主循环取走就开新回合，会把这批
    // 动作直接丢掉（状态光效不摘就是这个后果）。正常情况下 pendingReady_ 已经
    // 挡住 Update，这里是兜底 + 留痕，方便以后定位。
    if (!pending_.empty())
        Log("[BATTLE] 警告：DoSimulate 丢弃了 %d 个未播放动作\n", (int)pending_.size());
    pending_.clear();
    shadowHp_.assign(units_.size(), 0.0);
    for (size_t i = 0; i < units_.size(); ++i) shadowHp_[i] = units_[i].hp;

    // ---- 孩子天资喊话（服务端 战斗\对象\对象.lua:356-378 战斗对象:回合开始）----
    //   孩子不出手，但每回合开始都会按天资掷一次：命中就 当前喊话('看我的#G'..天资..'#46')
    //   几率：吸收/甲类天资固定 40%；其余走 我的函数.lua:112 取孩子技能几率(评价,亲密,孝心,天资)
    //   台词排在动作队列最前面（lua 回合开始 早于 回合动作），播放到这一步才冒泡。
    for (size_t i = 0; i < units_.size(); ++i)
    {
        Unit& u = units_[i];
        if (!u.isChild || !u.alive) continue;

        static const char* kAbsorbTalents[] = {
            "水系吸收", "玄冰甲", "火系吸收", "烈火甲", "雷系吸收",
            "天雷甲", "风系吸收", "狂风甲", "鬼火吸收", "冥火甲" };

        for (int t = 0; t < 3; ++t)
        {
            const std::string talent = u.childTalent[t];
            if (talent.empty()) continue;
            if (talent == "淘气" || talent == "天真" || talent == "好奇") continue;   // lua 排除这三条

            int chancePct = 0;
            bool absorb = false;
            for (size_t k = 0; k < sizeof(kAbsorbTalents) / sizeof(kAbsorbTalents[0]); ++k)
                if (talent == kAbsorbTalents[k]) { absorb = true; break; }

            if (absorb) chancePct = 40;
            else {
                double pct = ChildStore::SkillChance((long long)u.childRating, (long long)u.childIntimacy,
                                                    (long long)u.childXiaoxin, talent);
                chancePct = (int)(pct + 0.5);
            }
            if (chancePct <= 0) continue;
            if (getenv("GDXY2_CHILDFORCE")) chancePct = 100;   // 自检：强制必中（看气泡效果）
            const int roll = rng_.Roll100();
            Log("[SHOUT] 回合%d 孩子天资「%s」几率=%d 掷=%d %s\n",
                round_, talent.c_str(), chancePct, roll, (roll <= chancePct ? "命中" : "未中"));
            if (roll > chancePct) continue;

            Action talk;
            talk.kind = ActKind::HanHua;
            talk.pos  = u.pos;
            talk.text = std::string("看我的#G") + talent + "#46";
            pending_.push_back(talk);
            Log("[SHOUT] 回合%d 孩子 pos%d 天资「%s」喊话（几率 %d%%）\n",
                round_, u.pos, talent.c_str(), chancePct);
        }
    }

    // ---- P4：防御 / 逃跑 在出手前落账 ----
    for (size_t i = 0; i < units_.size() && i < cmds_.size(); ++i)
        if (units_[i].alive && cmds_[i].kind == 4) units_[i].defending = true;

    // ---- 保护登记（服务端 置指令 :551-555）----
    //   Lua 是【指令阶段】就把 保护 关系建好（self.保护 = self.目标），不是出手时才建。
    //   所以一个回合里"第一个打到被保护者的人"才会触发 保护者抢位，
    //   后面的人打上去就是正常伤害（已保护 已经用掉）。
    //   这里也必须前置登记：否则保护者自己出手时再登记，会把已保护 复位，
    //   让后面第 2、第 3 个攻击者又各触发一次抢位（表现就成了"只作用在最后一个攻击者"）。
    if ((int)guardOf_.size() != (int)units_.size()) guardOf_.assign(units_.size(), 0);
    for (size_t i = 0; i < units_.size() && i < cmds_.size(); ++i) {
        if (cmds_[i].kind != 6) continue;                 // 6 = 保护
        if (!units_[i].alive || shadowHp_[i] <= 0) continue;
        if (cmds_[i].target <= 0) continue;               // 没点目标 = 无效指令
        Unit* t = At(cmds_[i].target);
        if (!t) continue;
        // 同一回合有多人声明保护同一个人时，按单位顺序取第一个（Lua 遍历我方存活 的 break 语义）
        const int ti = (int)(t - &units_[0]);
        if (ti >= 0 && ti < (int)guardOf_.size() && guardOf_[ti] != 0) continue;
        DoProtect((int)i, t->pos);
    }

    // ---- 逃跑（服务端 对象.lua:1075-1104 指令_逃跑）----
    //   逃跑步【不是】回合最先执行，而是排在这个单位自己的出手位（速度序）上，
    //   见下面出手循环里的 cmdKind==5 分支。这里只做说明，不再抢先推动作。


    // ---- 出手顺序：速度降序；乱敏 ----
    std::vector<int> order;
    for (size_t i = 0; i < units_.size(); ++i)
        if (units_[i].alive) order.push_back((int)i);

    std::sort(order.begin(), order.end(), [&](int a, int b) {
        return units_[a].speed > units_[b].speed;
    });

    if (luanMin && !order.empty())
    {
        if (rng_.Next01() <= 0.3)                      // 30% 概率乱敏
        {
            double diff = units_[order.front()].speed - units_[order.back()].speed;
            if (diff <= 300) {
                std::sort(order.begin(), order.end(), [&](int a, int b) {
                    return units_[a].speed < units_[b].speed;      // 低速先手
                });
            }
        }
    }

    // 诊断：打印本回合按速度排出的出手顺序
    {
        std::string seq;
        char buf[64];
        for (int i : order) {
            snprintf(buf, sizeof(buf), " pos%d(%s spd=%.0f)", units_[i].pos,
                     units_[i].enemy ? "E" : "H", units_[i].speed);
            seq += buf;
        }
        Log("[BATTLE] order:%s\n", seq.c_str());
    }

    std::vector<char> acted(units_.size(), 0);
    for (size_t oi = 0; oi < order.size(); ++oi)
    {
        // 昏睡被叫醒的人插回出手顺序重排（服务端 战场.lua:429-437）
        //   for 对象表: if v.昏睡解除 then if not v.已行动 then insert+sort
        if (!wokeList_.empty()) {
            for (int w : wokeList_) {
                int wi = -1;
                for (size_t k = 0; k < units_.size(); ++k)
                    if (units_[k].pos == w) { wi = (int)k; break; }
                if (wi < 0 || !units_[wi].alive) continue;
                if (wi < (int)acted.size() && acted[wi]) continue;
                bool inRest = false;
                for (size_t k = oi; k < order.size(); ++k)
                    if (order[k] == wi) { inRest = true; break; }
                if (inRest) continue;
                order.push_back(wi);
                Log("[SKILL] pos%d 被打醒，重新插回出手顺序\n", w);
            }
            std::stable_sort(order.begin() + oi, order.end(), [&](int a, int b) {
                return units_[a].speed > units_[b].speed;
            });
            wokeList_.clear();
        }

        int idx = order[oi];
        acted[idx] = 1;

        // 回合内即时胜负（服务端 战场.lua:438-445）：每个单位出手后判双方存活，
        // 一方全躺就 break。这里等价地放在"下一个单位出手前"判，剩余动作不再生成。
        if (earlyEnd_) break;
        if (!ShadowAlive(true) || !ShadowAlive(false)) {
            Log("[BATTLE] 回合内分出胜负，剩余单位不再出手\n");
            earlyEnd_ = true;
            break;
        }

        Unit& src = units_[idx];
        if (!src.alive || shadowHp_[idx] <= 0) continue;
        if (src.isChild) continue;      // 孩子不出手（lua 指令 = ''）
        if (src.isMate) continue;       // 队友由他自己的客户端出手，本进程只当靶子/画皮

        int cmdKind = (idx < (int)cmds_.size()) ? cmds_[idx].kind : 1;
        int target  = (idx < (int)cmds_.size()) ? cmds_[idx].target : 0;
        int skillId = (idx < (int)cmds_.size()) ? cmds_[idx].skill : 0;

        if (cmdKind == 4) {                             // 防御 不出手（但要播报一句）
            Say(src.pos, NameOf(src.pos) + " 防御");
            continue;
        }

        // ---- 怪物喊话（lua 战斗\对象\对象.lua:199 战斗对象:当前喊话）----
        //   在怪物出手前判定：名称/回合数/本回合法术名 对齐 lua 对象.lua:691-698/878-924，
        //   通用随机台词见 BattleTalk.cpp。一个单位一回合只说一句。
        //   台词不直接冒泡，而是排进动作队列（ActKind::HanHua），
        //   播放到这一步才冒（lua 也正是 回合数据:喊话 插一条 动作='喊话'）。
        if (src.enemy)
        {
            const char* castName = nullptr;
            if (cmdKind == 2 && skillId != 0) {
                const SkillDef* sd = FindSkill(skillId);
                if (sd && sd->name) castName = sd->name;
            }
            const bool spoken = (shoutRound_[src.pos] == round_);
            std::string line = BattleTalk::MonsterLine(src.name, round_, castName, spoken, rng_);
            if (!line.empty()) {
                shoutRound_[src.pos] = round_;
                Action talk;
                talk.kind = ActKind::HanHua;
                talk.pos  = src.pos;
                talk.text = line;
                pending_.push_back(talk);
                Log("[SHOUT] 回合%d pos%d %s 喊话\n", round_, src.pos, src.name.c_str());
            }
        }

        // ---- 逃跑（服务端 对象.lua:1075-1104 / 客户端 战斗\动作\逃跑.lua）----
        //   排在本单位本回合的出手位上：逃跑者身上 添加动画 esc_ok(_fail) + 动画音效，
        //   播完再判定；成功的单位在【回合结束后】才离场（DoRoundEnd），
        //   这样本回合其它人的攻击仍然打在他身上，不会出现"打空气"。
        if (cmdKind == 5) {
            // 成功率：默认 100；PK 50；PK 发起方 / 水陆 0 —— 单机恒 100
            fleeOk_ = true;
            Action act;
            act.kind   = ActKind::TaoPao;
            act.pos    = src.pos;
            act.target = src.pos;
            act.value  = fleeOk_ ? 1.0 : 0.0;
            act.text   = NameOf(src.pos) + (fleeOk_ ? " 逃跑了" : " 逃跑失败");
            pending_.push_back(act);
            Log("[BATTLE] pos%d 逃跑（成功率100，结果 %s）\n", src.pos, fleeOk_ ? "成功" : "失败");
            continue;
        }

        // ---- P6：不需要打敌人的指令先处理掉（召还 / 召唤 / 保护）----
        //   召还：位置+5 的召唤兽退场（服务端 指令_召还）
        //   召唤：把 召唤列表[下标] 拉上场（服务端 指令_召唤：加入(位置+5)）
        //   保护：点己方的一个人，替他挡物理伤害（服务端 指令_保护 / 物理_生成保护）
        {
            const int si0 = (int)(&src - &units_[0]);
            if (cmdKind == 8) { DoSummonBack(si0); continue; }
            if (cmdKind == 7) { DoSummonCall(si0, skillId); continue; }
            // 6 = 保护：已在指令阶段登记（见 DoSimulate 开头），这里不再重复登记，
            //   否则每次登记都会把 已保护 复位
            if (cmdKind == 6) continue;
        }

        // P5：控制 BUFF（服务端在出手前判断）
        //   封印/昏睡 → 这一回合完全不动
        //   遗忘     → 不能施法，只能物理
        //   混乱     → 随机打自己这边（含自己）
        const int ctrl = CtrlOf(src.pos);
        if (ctrl == SCTRL_FENGYIN || ctrl == SCTRL_HUNSHUI) {
            Log("[SKILL] pos%d 被%s，跳过出手\n", src.pos,
                ctrl == SCTRL_FENGYIN ? "封印" : "昏睡");
            continue;
        }
        if (ctrl == SCTRL_YIWANG && cmdKind == 2) {
            Log("[SKILL] pos%d 被遗忘，改为物理攻击\n", src.pos);
            cmdKind = 1;
        }
        if (ctrl == SCTRL_HUNLUAN) {
            // 服务端 化生寺\谗言相加.lua BUFF:BUFF指令开始：
            //   math.random(100) > 50 → 随机【我方】存活目标（没有就敌方）
            //   否则                  → 随机【敌方】存活目标（敌方跳过被封印的）
            //   最后 目标:置指令('物理', r) —— 不管打谁都改成物理攻击
            std::vector<int> mine, foe;
            for (size_t k = 0; k < units_.size(); ++k) {
                if (!units_[k].alive || units_[k].isChild) continue;
                if (units_[k].enemy == src.enemy) mine.push_back(units_[k].pos);
                else if (CtrlOf(units_[k].pos) != SCTRL_FENGYIN) foe.push_back(units_[k].pos);
            }
            int r1 = -1;
            if (rng_.Roll100() > 50) {
                if (!mine.empty()) r1 = mine[rng_.Range(0, (int)mine.size() - 1)];
                else if (!foe.empty()) r1 = foe[rng_.Range(0, (int)foe.size() - 1)];
            } else {
                if (!foe.empty()) r1 = foe[rng_.Range(0, (int)foe.size() - 1)];
                else if (!mine.empty()) r1 = mine[rng_.Range(0, (int)mine.size() - 1)];
            }
            if (r1 >= 0) {
                cmdKind = 1;                 // 混乱后只能物理
                target  = r1;
                Log("[SKILL] pos%d 混乱，随机物理攻击 pos%d\n", src.pos, target);
            }
        }

        // 目标死了就换一个
        // 服务端 战斗\对象\事件.lua:642 随机敌方存活目标()：
        //   在"对方全部存活单位（含召唤兽）"里随机取一个，且跳过被封印的
        Unit* dst = At(target);
        // 本回合内可能已经被前面的单位（召唤兽/连击）打躺：
        // 服务端出招口径：先判对象是否死亡再决定打谁，所以这里同时看影子血量
        const int dstShadowDead = (dst && dst->alive)
            ? (shadowHp_[(int)(dst - &units_[0])] <= 0) : true;
        if (!dst || !dst->alive || dstShadowDead) {
            if (dstShadowDead && dst && dst->alive)
                Log("[BATTLE] pos%d 原目标 pos%d 本回合已倒地，重新选目标\n", src.pos, dst->pos);
            std::vector<int> cand;
            for (size_t k = 0; k < units_.size(); ++k) {
                const Unit& v = units_[k];
                if (!v.alive || v.vanish) continue;
                if (v.isChild) continue;                            // 孩子不可被攻击
                if (k < shadowHp_.size() && shadowHp_[k] <= 0) continue;   // 本回合已打躺
                if (v.enemy == src.enemy) continue;                 // 只要对方的
                if (CtrlOf(v.pos) == SCTRL_FENGYIN) continue;        // 封印中的不选
                cand.push_back((int)k);
            }
            if (!cand.empty()) {
                int pick = cand[rng_.Range(0, (int)cand.size() - 1)];
                dst = &units_[pick];
                Log("[BATTLE] pos%d 随机目标 → pos%d(%s)\n", src.pos, dst->pos,
                    dst->isSummon ? "召唤兽" : (dst->enemy ? "敌人" : "英雄"));
            } else {
                dst = nullptr;
            }
        }
        if (!dst) continue;

        const int dstIdx = (int)(dst - &units_[0]);

        // ---- P6：捕捉 / 道具（都要先解析到敌人/队友身上）----
        if (cmdKind == 9)  { DoCatch((int)(&src - &units_[0]), dst->pos); continue; }
        if (cmdKind == 10) { DoUseItem((int)(&src - &units_[0]), dst->pos, skillId); continue; }

        // ---------- 内丹主动（召唤兽）：分光化影 / 天魔解体 / 小楼夜哭 / 青面獠牙 ----------
        // 服务端 内丹脚本 法术施放：
        //   伤害 = floor(伤害比% * 自己的气血或魔法)   牺牲 = floor(牺牲比% * 同上)
        //   施放后扣自己的气血 / 魔法
        if (cmdKind == 3)
        {
            const NeidanParams* nsp = NeidanOf(src.pos);
            const NeidanActive* act = 0;
            if (nsp) {
                for (int k = 0; k < nsp->nAct; ++k) {
                    if (nsp->act[k].skillId == skillId) { act = &nsp->act[k]; break; }
                }
            }
            if (!act) {
                Log("[NEIDAN] pos%d 没有主动内丹 id=%d\n", src.pos, skillId);
                continue;
            }

            double dmg = 0, loss = 0;
            if (!NeidanCastActive(src, *act, &dmg, &loss)) {
                Log("[NEIDAN] %s 气血<=1，无法施放\n", act->name);
                continue;
            }

            Action cast;
            cast.kind   = ActKind::FaShu;
            cast.pos    = src.pos;
            cast.target = dst->pos;
            cast.id     = act->skillId;
            cast.targets.push_back(dst->pos);   // 内丹主动是单体：目标表只有一个
            cast.text   = NameOf(src.pos) + " 使用内丹「" + act->name + "」 → " + NameOf(dst->pos);
            pending_.push_back(cast);

            // 蓝伤：kind 2/3 打的是【目标魔法】（服务端 分光化影/小楼夜哭 走
            //  对象.lua:1412-1457 的 蓝伤 分支），不能按气血伤害处理。
            //  kind 1 = 气血→气血、4 = 魔法→气血；2 = 气血→魔法、3 = 魔法→魔法
            const bool toMp = (act->kind == 2 || act->kind == 3);
            if (toMp) {
                const double before = dst->mp;
                const double cut = (dmg > before) ? before : dmg;
                dst->mp = before - cut;
                Action mf;
                mf.kind   = ActKind::MoFa;
                mf.pos    = dst->pos;
                mf.target = dst->pos;
                mf.value  = -cut;          // 负数：显示成 "-xxx" 的蓝色魔法伤害
                pending_.push_back(mf);
                Log("[NEIDAN] 蓝伤 %s pos%d→pos%d 魔法 %.0f→%.0f\n",
                    act->name, src.pos, dst->pos, before, dst->mp);
            } else {
                PushDamage(src.pos, dst->pos, dmg, 0, true);
                shadowHp_[dstIdx] -= dmg;
            }

            const int si = (int)(&src - &units_[0]);
            if (act->kind == 1 || act->kind == 2) {          // 牺牲气血
                src.hp = (src.hp - loss > 1) ? (src.hp - loss) : 1;
                shadowHp_[si] = (shadowHp_[si] - loss > 1) ? (shadowHp_[si] - loss) : 1;
                Action qx;
                qx.kind = ActKind::QiXue; qx.pos = src.pos; qx.target = src.pos;
                qx.value = -loss;
                pending_.push_back(qx);
            } else {                                          // 牺牲魔法
                src.mp = (src.mp > loss) ? (src.mp - loss) : 0;
            }
            Log("[NEIDAN] 主动 %s pos%d→pos%d dmg=%.0f 自损=%.0f（牺牲%.2f%% 伤害%.2f%%）\n",
                act->name, src.pos, dst->pos, dmg, loss, act->pct1, act->pct2);
            continue;
        }

        const SkillDef* sk = (cmdKind == 2) ? FindSkill(skillId) : 0;
        if (sk && sk->kind == SKK_UNSUPPORTED) {
            Log("[SKILL] %s 依赖内丹/法宝系统（未移植），本次按物理处理\n", sk->name);
            sk = 0;
        }

        const double castProf = BattleSkillProf(src, skillId);
        if (cmdKind == 2 && sk && src.mp >= SkillMpCost(sk, castProf)
            && src.rage >= SkillRageCost(sk, castProf))
        {
            // ---------- 法术：走技能表（伤害 / 状态 / 吸血 / 法宝） ----------
            const double mpCost  = SkillMpCost(sk, castProf);
            const double rageCost = SkillRageCost(sk, castProf);
            const double mpBefore = src.mp;
            src.mp   -= mpCost;
            src.rage -= rageCost;
            Log("[SKILL] %s 熟练度=%.0f 消耗MP=%.0f：%.0f→%.0f\n",
                sk->name, castProf, mpCost, mpBefore, src.mp);

            // 化蝶：气血不足 30% 时服务端拒绝施放
            const bool isHuaDie = (sk->family == SKF_HDIE);
            if (isHuaDie && src.hp < src.maxHp * 0.3) {
                Log("[SKILL] %s 气血过低，无法施放\n", sk->name);
                continue;
            }

            Action cast;
            cast.kind   = ActKind::FaShu;
            cast.pos    = src.pos;
            cast.target = dst->pos;
            cast.id     = sk->id;
            cast.text   = NameOf(src.pos) + " 使用「" + (sk->name ? sk->name : "法术") + "」 → " + NameOf(dst->pos);
            pending_.push_back(cast);

            // lua 对象\法术\战斗.lua:17-24：
            //   战斗技能:法术施放 先判断 self.熟练度，再 self:添加熟练度(1)
            //   英雄那一位（playerIdx_，团队战斗里不一定是 1 号位）才回调；召唤兽/怪物不回调。
            if (!src.enemy && playerIdx_ >= 0 && playerIdx_ < (int)units_.size() &&
                &units_[playerIdx_] == &src && onHeroCastSkill)
                onHeroCastSkill(sk->id);

            const int nTarget = SkillTargetCount(sk, castProf);
            // 目标表：服务端 取法术目标（事件.lua:350-433）
            //   阵营按 法术.敌方可（对象位段 bit1）取我方/敌方；
            //   倩女幽魂/一曲销魂/银索金铃/大手印/锦襕袈裟 随首目标同侧；
            //   带排序函数的 26 个状态技按 速度/攻击 降序（狮王之怒/魔神附身按攻击）。
            std::vector<int> targets = PickSpellTargets(src, sk, nTarget, dst->pos);

            // 把整张目标表挂到刚 push 的 FaShu 上：客户端要按【每个目标】各画一份特效
            // （Lua 法术.lua: for v in self.目标 do self.动画:显示(v.x, v.y)）
            // 全屏技能（技能库.全屏）由客户端的 SkillFullscreen 判掉，只画一份并居中。
            pending_.back().targets.clear();
            for (size_t ti = 0; ti < targets.size(); ++ti) {
                int idx = targets[ti];
                if (idx < 0 || idx >= (int)units_.size()) continue;
                pending_.back().targets.push_back(units_[idx].pos);
            }
            Log("[SKILL] %s 目标表 %d 个（特效逐目标绘制）\n", sk->name,
                (int)pending_.back().targets.size());

            if (sk->kind == SKK_DMG) {
                std::vector<std::pair<int, double> > healList;   // (目标下标, 该目标的回血量)
                std::vector<int> healOrder;                      // 按出手目标顺序
                for (int ti : targets) {
                    Unit& t = units_[ti];
                    // 服务端 对象.lua:1427 被法术攻击：
                    //   if self.是否死亡 or self.是否无敌 or self.ev:BUFF被法术攻击前(src, self) == false
                    //       then return 数据 end
                    //   封印(401) 的 BUFF:BUFF被法术攻击前() 直接 return false →
                    //   法术【打不到】被封印的人：不掉血、不中毒、不吸血，只照画特效
                    if (CtrlOf(t.pos) == SCTRL_FENGYIN) {
                        Log("[SKILL] %s → pos%d 处于封印，被法术攻击前 拦截（0 伤害）\n",
                            sk->name, t.pos);
                        continue;
                    }
                    SkillResult r = SkillCastDamage(sk, src, t, castProf, rng_);
                    PushDamage(src.pos, t.pos, r.dmg, r.tag(), true);
                    shadowHp_[ti] -= r.dmg;
                    if (r.mpDrain > 0 && t.mp > 0)
                        t.mp = (t.mp > r.mpDrain) ? (t.mp - r.mpDrain) : 0;
                    if (r.selfHeal > 0) healList.push_back(std::make_pair(ti, r.selfHeal));
                    if (sk->ctrl == SCTRL_ZHONGDU) {
                        BuffInst b;
                        b.skillId = sk->id; b.buffId = sk->buffId; b.name = sk->buffName;
                        b.ctrl = SCTRL_ZHONGDU; b.rounds = SkillRounds(sk, castProf);
                        // 毒伤害 = 本次毒伤【全额】，回合开始结算、之后每回合 ×0.75；
                        // 挣脱率 = 100 - 基础命中率（各毒技基数不同，见 PoisonChance）
                        b.dotDmg = std::floor(r.dmg);
                        b.escape = 100.0 - PoisonChance(src, t, sk, castProf);
                        if (b.escape < 0) b.escape = 0;
                        if (b.escape > 100) b.escape = 100;
                        ActiveBuff ab; ab.pos = t.pos; ab.b = b;
                        buffs_.push_back(ab);
                        Action pe;
                        pe.kind = ActKind::JiaBF; pe.pos = src.pos; pe.target = t.pos;
                        pe.id = b.buffId; pe.value = b.rounds;
                        pending_.push_back(pe);
                    }
                    // 法系反震：法术打中后挨打方若还活着，会按 反震率 反弹给施法者
                    //   （服务端 对象.lua:1495-1502，与物攻同一个公式）
                    if (sk->name == 0 || std::strcmp(sk->name, "天魔解体") != 0)
                        TrySpellFanZhen(src, t, r.dmg);
                    Log("[SKILL] %s → pos%d dmg=%.0f tag=%d 扣蓝=%.0f%s\n", sk->name, t.pos, r.dmg,
                        r.tag(), r.mpDrain, sk->ctrl == SCTRL_ZHONGDU ? " 中毒" : "");
                }
                // 化蝶：施放后施法者气血变成 1 点（服务端 法术施放后）
                if (isHuaDie) {
                    double before = src.hp;
                    const int si = (int)(&src - &units_[0]);
                    src.hp = 1;
                    if (si >= 0 && si < (int)shadowHp_.size()) shadowHp_[si] = 1;
                    Action qx;
                    qx.kind = ActKind::QiXue; qx.pos = src.pos; qx.target = src.pos;
                    qx.value = 1.0 - before;
                    pending_.push_back(qx);
                    Log("[SKILL] 化蝶施放后 气血 %.0f → 1\n", before);
                }

                // 三尸回血（服务端 三尸派\吸血水蛭.lua:法术施放后 30-64）：
                //   候选 = 我方全体（含已死玩家；封印的不要），
                //   排序：已死优先，其次按 气血/最大气血 从低到高；
                //   第 i 个被打的目标，把它的吸血值回给排序后的第 i 个人（含复活）。
                if (!healList.empty()) {
                    std::vector<int> cand;      // 我方候选下标
                    for (size_t k = 0; k < units_.size(); ++k) {
                        const Unit& a = units_[k];
                        if (a.enemy != src.enemy) continue;
                        if (a.vanish) continue;
                        if (CtrlOf(a.pos) == SCTRL_FENGYIN) continue;
                        cand.push_back((int)k);
                    }
                    std::stable_sort(cand.begin(), cand.end(), [&](int a, int b) {
                        const Unit& ua = units_[a];
                        const Unit& ub = units_[b];
                        const bool da = (ShadowHpOf(a) <= 0);
                        const bool db = (ShadowHpOf(b) <= 0);
                        if (da != db) return da;         // 死的排前面
                        const double ra = ua.maxHp > 0 ? ShadowHpOf(a) / ua.maxHp : 0.0;
                        const double rb = ub.maxHp > 0 ? ShadowHpOf(b) / ub.maxHp : 0.0;
                        return ra < rb;
                    });
                    for (size_t hi = 0; hi < healList.size() && hi < cand.size(); ++hi) {
                        Unit& t = units_[cand[hi]];
                        double v = std::floor(healList[hi].second);
                        if (v <= 0) continue;
                        const bool wasDead = (ShadowHpOf(cand[hi]) <= 0);
                        if (!t.alive) {                       // 复活
                            t.alive  = true;
                            t.vanish = false;
                            t.hp     = 0;
                            Action rv;
                            rv.kind = ActKind::FuHuo; rv.pos = t.pos; rv.target = t.pos;
                            pending_.push_back(rv);
                        }
                        if (t.hp + v > t.maxHp) v = t.maxHp - t.hp;
                        if (v <= 0) continue;
                        t.hp += v;
                        if (cand[hi] < (int)shadowHp_.size()) shadowHp_[cand[hi]] = t.hp;
                        Action qx;
                        qx.kind = ActKind::QiXue; qx.pos = t.pos;
                        qx.target = t.pos; qx.value = v;
                        pending_.push_back(qx);
                        Log("[SKILL] 三尸回复 pos%d +%.0f%s\n", t.pos, v, wasDead ? "（复活）" : "");
                    }
                }
            } else {
                for (int ti : targets) {
                    Unit* t = &units_[ti];
                    BuffInst b;
                    if (!SkillCastState(sk, src, *t, castProf, rng_, &b)) continue;

                    // 大手印：只解【封印】（服务端 删除状态 401；原来这里按
                    //   ctrl != 无 判断，会把中毒/混乱一起解掉）
                    if (b.eff == SEFF_CLEAR) {
                        if (rng_.Roll100() > b.effV[0]) {
                            Log("[SKILL] 大手印 pos%d 解除失败 chance=%.1f\n", t->pos, b.effV[0]);
                            continue;
                        }
                        int n = 0;
                        for (size_t bi = 0; bi < buffs_.size(); ) {
                            if (buffs_[bi].pos == t->pos && buffs_[bi].b.ctrl == SCTRL_FENGYIN) {
                                RevertBuffStats(*t, buffs_[bi].b);
                                Action off;
                                off.kind = ActKind::JianBF; off.pos = t->pos; off.target = t->pos;
                                off.id = buffs_[bi].b.buffId;
                                pending_.push_back(off);
                                buffs_.erase(buffs_.begin() + bi);
                                ++n;
                            } else ++bi;
                        }
                        Log("[SKILL] 大手印 pos%d 解除 %d 个异常状态\n", t->pos, n);
                        continue;
                    }

                    // 服务端 事件.lua:468 添加BUFF：
                    //   if buff.名称 and self.ev:BUFF添加前(buff, self) ~= false then ...
                    //   封印(401) 的 BUFF:BUFF添加前(buff, 目标) 是
                    //       if buff.名称 ~= "封印" then return false end
                    //   → 身上已有封印的人，其它任何 BUFF 都加不上去（增益/减益/毒一样拦），
                    //     只有【封印本身】允许重新施加以刷新回合数。大手印是"解除"，不受此限（上面已 continue）。
                    if (CtrlOf(t->pos) == SCTRL_FENGYIN && b.ctrl != SCTRL_FENGYIN) {
                        Log("[SKILL] %s → pos%d 处于封印，BUFF添加前 拒绝叠加 %s\n",
                            sk->name, t->pos, b.name.c_str());
                        continue;
                    }
                    ApplyBuffStats(*t, b);
                    ActiveBuff ab; ab.pos = t->pos; ab.b = b;
                    // 同 id 的旧 BUFF 先回滚，避免叠加成两套加成
                    for (size_t bi = 0; bi < buffs_.size(); ++bi) {
                        if (buffs_[bi].pos == t->pos && buffs_[bi].b.buffId == b.buffId) {
                            RevertBuffStats(*t, buffs_[bi].b);
                            buffs_.erase(buffs_.begin() + bi);
                            break;
                        }
                    }
                    buffs_.push_back(ab);
                    // Lua BUFF:BUFF添加后 —— 异常状态之间互斥（见 BuffMutuallyExclusive）
                    for (size_t bi = 0; bi < buffs_.size(); ) {
                        if (buffs_[bi].pos == t->pos
                            && BuffMutuallyExclusive(b.ctrl, buffs_[bi].b.ctrl)) {
                            RevertBuffStats(*t, buffs_[bi].b);
                            Action off;
                            off.kind = ActKind::JianBF; off.pos = t->pos; off.target = t->pos;
                            off.id = buffs_[bi].b.buffId;
                            pending_.push_back(off);
                            Log("[SKILL] pos%d %s 覆盖掉 %s\n", t->pos,
                                b.name.c_str(), buffs_[bi].b.name.c_str());
                            buffs_.erase(buffs_.begin() + bi);
                        } else ++bi;
                    }
                    Action bf;
                    bf.kind = ActKind::JiaBF; bf.pos = src.pos; bf.target = t->pos;
                    bf.id = b.buffId; bf.value = b.rounds;
                    pending_.push_back(bf);
                    Log("[SKILL] %s → pos%d %s %d回合 效果%d\n", sk->name, t->pos,
                        b.name.c_str(), b.rounds, b.eff);
                }
            }

            // ---- 梅花三弄（内丹）：仙法命中后按几率法术连击 ----
            //   服务端 对象.lua:938-966 指令_使用法术 的 loop：
            //     * 每段 goto loop 会【重新取法术目标】，不沿用上一段的首目标；
            //     * 连击段跳过 "法术施放后" 事件，所以【不重复扣蓝】（原来每次 -= mpCost 是错的）；
            //     * 但每段施放前仍会判 "魔法 < 消耗mp" → 施放失败（蓝只扣一次，越放越少）。
            if (sk->kind == SKK_DMG && sk->family == SKF_XIANFA) {
                const NeidanParams* nspS = NeidanOf(src.pos);
                if (nspS && nspS->lianRate > 0) {
                    int extra = 0;
                    if (rng_.Roll100() < nspS->lianRate) extra = (int)nspS->lianCount;
                    Log("[NEIDAN] 法连 %s 几率%.2f%% → 追加 %d 次\n", sk->name, nspS->lianRate, extra);
                    for (int k = 0; k < extra; ++k) {
                        if (src.mp < mpCost) {
                            Log("[NEIDAN] 法连第%d次 魔法不足(%.0f<%.0f)，施放失败\n",
                                k + 1, src.mp, mpCost);
                            break;
                        }
                        std::vector<int> seg = PickSpellTargets(src, sk, nTarget, dst->pos);
                        if (seg.empty()) break;

                        Action rep;
                        rep.kind   = ActKind::FaShu;
                        rep.pos    = src.pos;
                        rep.target = units_[seg[0]].pos;
                        rep.id     = sk->id;
                        for (size_t si = 0; si < seg.size(); ++si) {
                            int idx = seg[si];
                            if (idx >= 0 && idx < (int)units_.size()) rep.targets.push_back(units_[idx].pos);
                        }
                        pending_.push_back(rep);

                        for (int ti : seg) {
                            Unit& t = units_[ti];
                            SkillResult r2 = SkillCastDamage(sk, src, t, castProf, rng_);
                            PushDamage(src.pos, t.pos, r2.dmg, r2.tag(), true);
                            shadowHp_[ti] -= r2.dmg;
                            TrySpellFanZhen(src, t, r2.dmg);      // 每段也各自掷反震
                            Log("[NEIDAN] 法连第%d次 → pos%d dmg=%.0f\n", k + 1, t.pos, r2.dmg);
                        }
                    }
                }
            }

            Action after;
            after.kind = ActKind::FaShuHou;
            after.pos  = src.pos;
            pending_.push_back(after);
            continue;
        }
            // ---------- 物理攻击（对象.lua:821 指令_物理攻击 的 loop）---------
            //  这一段把服务端的"打一下 → 附法 → 连击 loop → 反震 → 反击"整条链
            //  一次展开成动作序列；连击段不再判躲避/反击（对象.lua:1144）。
            {
            const NeidanParams* nsp = NeidanOf(src.pos);
            const int si = (int)(&src - &units_[0]);

            PhysResult pr = PhysGenerate(src, *dst, rng_, 0);

            // F11 演示（只在本场演示时覆盖，公式不动）：把连击/反击拉出来
            if (neidanDemo_) {
                if (pr.combo <= 0) pr.combo = 2;
                if (pr.fanji <= 0) pr.fanji = 2;
            }

            // 暗渡陈仓（物理攻击前事件）：两次【独立】掷骰
            //   服务端 暗渡陈仓.lua:15-26
            //     if 攻击方.躲避 then        if random(100) < 几率 then 攻击方.躲避 = false
            //     if 攻击方.反击次数 > 0 then if random(100) < 几率 then 攻击方.反击次数 = 0
            //   原来外层写成 && !pr.dodge，内层又判 pr.dodge，条件自相矛盾 → 整段是死代码。
            if (nsp && nsp->ignoreGap > 0) {
                if (pr.dodge && rng_.Roll100() < nsp->ignoreGap) {
                    pr.dodge = false;
                    Log("[NEIDAN] 暗渡陈仓 → 无视 pos%d 的躲闪\n", dst->pos);
                }
                if (pr.fanji > 0 && rng_.Roll100() < nsp->ignoreGap) {
                    pr.fanji = 0;
                    Log("[NEIDAN] 暗渡陈仓 → 无视 pos%d 的反击\n", dst->pos);
                }
            }

            // 孩子增益 金刚护体/铁布衫（服务端 对象.lua:1301-1311）：
            //   这一下物理攻击实际伤害 = 0，并消耗 1 次格挡（金刚 2 次 / 铁布衫 1 次）。
            //   只播一次挥击动作，不推 0 伤飘字、不走连击/反击。
            if (!pr.dodge && dst->childWuLi > 0) {
                dst->childWuLi--;
                Action atk;
                atk.kind   = ActKind::WuGong;
                atk.pos    = src.pos;
                atk.target = dst->pos;
                pending_.push_back(atk);
                Log("[CHILD] pos%d 孩子格挡物理（剩余 %d 次），0 伤害\n",
                    dst->pos, dst->childWuLi);
                continue;
            }

            Unit* cur        = dst;
            double init      = pr.initDmg;
            int    comboLeft = pr.combo;
            int    seg       = 0;
            int    curProtector = 0;
            while (cur && cur->alive)
            {
                const int ci = (int)(cur - &units_[0]);
                // 对象.lua 指令_物理攻击 的 loop：每一段出手前先判对象是否已死亡
                if (shadowHp_[ci] <= 0) {
                    Log("[BATTLE] pos%d 已倒地，pos%d 停止后续连击\n", cur->pos, src.pos);
                    break;
                }

                // 服务端 对象.lua:1271 被物理攻击：
                //   if self.是否死亡 or self.是否无敌 or self.ev:BUFF被物理攻击前(src, self) == false
                //       then return 数据 end
                //   封印(401) 的 BUFF:BUFF被物理攻击前() 直接 return false →
                //   这一下打空：攻击方照样起手（数据.物理攻击 是空包），
                //   挨打方不掉血 / 不播受击飘字 / 不触发保护、反震、反击、附法、连击
                if (CtrlOf(cur->pos) == SCTRL_FENGYIN) {
                    // 被物理攻击前 否决 = 这一下【打空】：不推 WuShang（原来推 0 值物伤会飘"0"），
                    // 也不触发保护/反震/反击/附法/隔山。
                    // 连击照 Lua 的口径继续挥：每一段 loop 都调一次 被物理攻击（第一次 + 连击次数），
                    // 客户端 ActionPlayer 对同一链的第二段起是原地重播攻击动作（物攻.lua 的 goto 连击）。
                    const int swings = 1 + (comboLeft > 0 ? comboLeft : 0);
                    for (int k2 = 0; k2 < swings; ++k2) {
                        Action atk;
                        atk.kind   = ActKind::WuGong;
                        atk.pos    = src.pos;
                        atk.target = cur->pos;
                        pending_.push_back(atk);
                    }
                    Log("[BATTLE] pos%d 处于封印，pos%d 挥空 %d 次（0 伤害、无受击飘字）\n",
                        cur->pos, src.pos, swings);
                    break;
                }

                // ---- 保护（服务端 对象.lua:1280-1291 + 客户端 物攻.lua:20-69 / 131-160）----
                //   Lua 的完整链路：
                //     1) 被物理攻击时，在【挨打方阵营的存活单位】里找 保护 == 挨打方位置 且 未已保护 的人；
                //     2) 保护者的伤害数据 = src:物理_生成保护()（伤害原样搬过去、伤害类型='保护'、
                //        躲避=false），挨打方的 src.伤害 被清成 0；
                //     3) 所以：挨打方 实际伤害 = 0（照样播 物伤：显示 0 + 动作_受击/防御），
                //        保护者吃满这份伤害且【不掷反震、不掷反击】（两者都判 伤害类型=='物理'）；
                //        已保护 只替挡一次 → 后续连击段照常打原目标（对象.lua:867 的 loop 继续）。
                {
                    // 服务端 对象.lua:1279 `if src.伤害类型 == '物理' and self:是否敌方(src)` ——
                    //   保护只替挡【敌方】的物理攻击：混乱打自己人/队友互殴时不会被保护顶掉
                    const bool vsEnemy = (src.enemy != cur->enemy);
                    const int pPos = (seg == 0 && !pr.dodge && vsEnemy) ? ProtectorOf(cur->pos) : 0;
                    if (pPos > 0) {
                        Unit* pr2 = At(pPos);
                        // 服务端 遍历我方存活：本回合已经被打倒的保护者不再替挡
                        if (pr2 && pr2->alive && shadowHp_[(int)(pr2 - &units_[0])] > 0) {
                            const int pi = (int)(pr2 - &units_[0]);

                            // 物攻（带 protector 字段）：两人一起抢位、起手出保护者的物伤、收尾一起回位
                            Action atk;
                            atk.kind          = ActKind::WuGong;
                            atk.pos           = src.pos;
                            atk.target        = cur->pos;
                            atk.protector     = pr2->pos;
                            atk.protectValue  = pr.dmg;
                            atk.protectTag    = pr.zm ? 1 : (pr.kb ? 2 : 0);
                            atk.protectDefend = pr2->defending;      // 保护者自己的 指令=='防御'
                            WakeOnHitKernel(pr2->pos);   // 保护者挨了这一下 → 昏睡一样解除
                            shadowHp_[pi]    -= pr.dmg;
                            atk.protectDead   = (shadowHp_[pi] <= 0);
                            atk.protectVanish = VanishOnDeath(*pr2);
                            atk.text = (seg == 0)
                                ? (NameOf(src.pos) + " 攻击 " + NameOf(cur->pos)
                                   + "（" + NameOf(pr2->pos) + " 替挡）")
                                : std::string();
                            pending_.push_back(atk);

                            // 原挨打方：数值 0，但物伤.lua 照样走 动作_受击/防御 分支
                            Action vhit;
                            vhit.kind   = ActKind::WuShang;
                            vhit.pos    = cur->pos;
                            vhit.target = cur->pos;
                            vhit.value  = 0;
                            vhit.tag    = 0;
                            vhit.defend = cur->defending;
                            pending_.push_back(vhit);

                            if (ci < (int)guardUsed_.size())
                                guardUsed_[ci] = true;   // 已保护 = true
                            curProtector = pr2->pos;

                            Log("[BATTLE] 保护：pos%d 替 pos%d 挡下 %.0f 伤害（已保护，原挨打方 0）\n",
                                pr2->pos, cur->pos, pr.dmg);

                            // 本段不掷反震/反击/隔山/附法（Lua 有 数据.保护 / 伤害类型='保护'）
                            // 连击：照 0.75 递推继续打原目标
                            if (comboLeft <= 0 || shadowHp_[si] <= 0) break;
                            comboLeft -= 1;
                            double d2 = PhysComboDamage(src, *cur, rng_, init, 0, 0);
                            init = std::floor(init * 0.75);
                            pr.dmg   = d2;
                            pr.dodge = false;
                            pr.kb    = false;
                            pr.zm    = false;
                            seg++;
                            Log("[NEIDAN] 保护后连击 → 第%d段 实伤=%.0f（打原目标 pos%d）\n",
                                seg + 1, d2, cur->pos);
                            continue;
                        }
                    }
                }

                Action atk;
                atk.kind   = ActKind::WuGong;
                atk.pos    = src.pos;
                atk.target = cur->pos;
                // 连击只在第一段播报一句，避免一串 "X 攻击 Y" 刷屏
                if (seg == 0) atk.text = NameOf(src.pos) + " 攻击 " + NameOf(cur->pos);
                pending_.push_back(atk);

                Action hit;
                hit.kind   = ActKind::WuShang;
                hit.pos    = cur->pos;
                hit.target = cur->pos;
                hit.dodge  = pr.dodge;
                hit.value  = pr.dmg;
                hit.tag    = pr.zm ? 1 : (pr.kb ? 2 : 0);
                // 物伤.lua:37 挨打方 指令=='防御' → 动作_防御；:60 t.消失 → 死后 2 秒删除
                hit.defend = cur->defending;
                hit.vanish = VanishOnDeath(*cur);
                if (!pr.dodge) {
                    WakeOnHitKernel(cur->pos);
                    shadowHp_[ci] -= pr.dmg;
                    hit.dead = (shadowHp_[ci] <= 0);
                }
                pending_.push_back(hit);
                Log("[NEIDAN] 物攻 第%d段 pos%d→pos%d dmg=%.0f%s 连击剩%d\n",
                    seg + 1, src.pos, cur->pos, pr.dmg, pr.dodge ? "(躲开)" : "", comboLeft);

                {
                    // 反震 / 隔山 / 附法 都要求这次物攻真的打中；反击不要求（对象.lua:1367
                    // 只看 数据.保护 与 反击次数 > 0，没判躲避）。
                    // ---- 反震（对象.lua:1360，万佛朝宗）----
                    //   伤害 = 本次物攻伤害 * 反震程度% - 攻击方抗反震
                    if (!pr.dodge && cur->fanZhenDeg > 0 && rng_.Roll100() <= cur->fanZhenRate) {
                        double dmgZ = std::floor(pr.dmg * cur->fanZhenDeg * 0.01) - src.kangFanZhen;
                        if (dmgZ < 1) dmgZ = 1;
                        Action z;
                        z.kind  = ActKind::FaShang;
                        z.pos   = src.pos;
                        z.target = src.pos;
                        z.value = dmgZ;
                        WakeOnHitKernel(src.pos);      // 反震也是伤害：被打的一方昏睡要解除
                        shadowHp_[si] -= dmgZ;
                        z.dead = (shadowHp_[si] <= 0);
                        z.vanish = VanishOnDeath(src);
                        pending_.push_back(z);
                        Log("[NEIDAN] 反震 pos%d → pos%d dmg=%.0f（率%.2f%% 程度%.2f%%）\n",
                            cur->pos, src.pos, dmgZ, cur->fanZhenRate, cur->fanZhenDeg);
                    }

                    // ---- 反击（对象.lua:1367，借力打力）----
                    //   目标没死 且 反击次数>0 → 用一个"反击"对象反打我方一次
                    if (cur->fanJiCount > 0 && pr.fanji > 0 && shadowHp_[ci] > 0) {
                        PhysResult cf = PhysGenerate(*cur, src, rng_, 1);   // type=1 不判躲闪/反击
                        Action fan;
                        fan.kind   = ActKind::WuFan;
                        fan.pos    = cur->pos;
                        fan.target = src.pos;
                        pending_.push_back(fan);

                        Action ch;
                        ch.kind   = ActKind::WuShang;
                        ch.pos    = src.pos;
                        ch.target = src.pos;
                        ch.value  = cf.dmg;
                        ch.tag    = cf.zm ? 1 : (cf.kb ? 2 : 0);
                        WakeOnHitKernel(src.pos);      // 反击也是伤害：昏睡解除
                        shadowHp_[si] -= cf.dmg;
                        ch.dead = (shadowHp_[si] <= 0);
                        ch.vanish = VanishOnDeath(src);
                        pending_.push_back(ch);
                        cur->fanJiCount -= 1;                              // 反击次数 -1
                        Log("[NEIDAN] 反击 pos%d → pos%d dmg=%.0f（剩 %.0f 次）\n",
                            cur->pos, src.pos, cf.dmg, cur->fanJiCount);
                    }

                    // ---- 隔山打牛（物理攻击事件）：命中后按几率溅射同阵营一个目标 ----
                    // F11 演示下隔山也强制触发，方便肉眼验收
                    // 反击可能已经把攻击方打死（Lua 物攻.lua 后段以 自己.是否死亡 判分支），
                    // 死者不再继续 隔山/附法/连击
                    const bool attackerDead = (shadowHp_[si] <= 0);
                    const bool geHit = (nsp && nsp->geShaPct > 0 && !attackerDead)
                        ? (neidanDemo_ ? true : (rng_.Roll100() < nsp->geShaRate)) : false;
                    if (!pr.dodge && geHit) {
                        // Lua 隔山打牛.lua：在攻击方"敌方"里随机一个，跳过
                        // 死亡 / 隐身 / 被封印 / 本次受击方本身
                        std::vector<Unit*> side;
                        for (auto& a : units_) {
                            if (&a == cur) continue;
                            if (!a.alive || a.vanish) continue;
                            if (a.enemy != cur->enemy) continue;   // 只挑受击方同阵营（= 攻击方的敌方）
                            if (CtrlOf(a.pos) == SCTRL_FENGYIN) continue;
                            side.push_back(&a);
                        }
                        if (!side.empty()) {
                            Unit* o = side[rng_.Range(0, (int)side.size() - 1)];
                            double dmgS = std::floor(pr.dmg * nsp->geShaPct * 0.01);
                            if (dmgS < 1) dmgS = 1;
                            const int oi = (int)(o - &units_[0]);
                            Action fs;
                            fs.kind   = ActKind::FaShang;
                            fs.pos    = o->pos;
                            fs.target = o->pos;
                            fs.value  = dmgS;
                            WakeOnHitKernel(o->pos);       // 隔山打牛也是伤害：昏睡解除
                            shadowHp_[oi] -= dmgS;
                            fs.dead = (shadowHp_[oi] <= 0);
                            fs.vanish = VanishOnDeath(*o);
                            pending_.push_back(fs);
                            Log("[NEIDAN] 隔山打牛 pos%d → pos%d dmg=%.0f（攻击%.0f 的 %.2f%%）\n",
                                cur->pos, o->pos, dmgS, pr.dmg, nsp->geShaPct);
                        }
                    }

                    // ---- 附法（对象.lua:839）：物理命中后随机一个"物理法术"直接打出 ----
                    if (!pr.dodge && !attackerDead && nsp && nsp->nFuFa > 0) {
                        const int pick = rng_.Range(0, nsp->nFuFa - 1);
                        const NeidanFuFa& f = nsp->fufa[pick];
                        if (rng_.Roll100() < f.rate) {
                            Action fu;
                            fu.kind   = ActKind::FuFa;
                            fu.pos    = src.pos;
                            fu.target = cur->pos;
                            fu.id     = f.skillId;
                            pending_.push_back(fu);

                            double dmgF = f.dmg;
                            Action fs;
                            fs.kind   = ActKind::FaShang;
                            fs.pos    = cur->pos;
                            fs.target = cur->pos;
                            fs.value  = dmgF;
                            WakeOnHitKernel(cur->pos);     // 附法也是伤害：昏睡解除
                            shadowHp_[ci] -= dmgF;
                            fs.dead = (shadowHp_[ci] <= 0);
                            fs.vanish = VanishOnDeath(*cur);
                            pending_.push_back(fs);
                            Log("[NEIDAN] 附法 %s → pos%d dmg=%.0f（几率%.2f%%）\n",
                                f.name, cur->pos, dmgF, f.rate);
                        } else {
                            Log("[NEIDAN] 附法 %s 未触发（几率%.2f%%）\n", f.name, f.rate);
                        }
                    }
                }

                // ---- 连击（对象.lua:867：没死 且 连击次数>0 → 初始伤害×0.75 再来一段）----
                if (comboLeft <= 0) break;
                if (shadowHp_[ci] <= 0) break;
                if (shadowHp_[si] <= 0) break;

                comboLeft -= 1;
                double d2 = PhysComboDamage(src, *cur, rng_, init, 0, 0);
                init = std::floor(init * 0.75);
                pr.dmg   = d2;
                pr.dodge = false;
                pr.kb    = false;
                pr.zm    = false;
                seg++;
                Log("[NEIDAN] 连击 → 第%d段 初始伤害=%.0f 实伤=%.0f\n", seg + 1, init, d2);
            }

            // 整条物攻链（反击/反震/隔山/附法）播完才回原位（Lua 物攻.lua 末尾）
            // 但 Lua 是 if not 自己.是否死亡 then —— 被反击/反震打死的攻击方
            // 不再推收尾动作，否则会把墓碑复位成站立帧（本轮用户反馈的问题）
            if (shadowHp_[si] <= 0) {
                if (curProtector > 0) {
                    // 攻击方阵亡，但保护者已经站出去，仍要跑回自己的战斗坐标
                    Action wend;
                    wend.kind      = ActKind::WuGongEnd;
                    wend.pos       = src.pos;
                    wend.target    = dst->pos;
                    wend.protector = curProtector;
                    pending_.push_back(wend);
                }
                Log("[BATTLE] pos%d 本回合已阵亡，整条物攻链不收尾（保持 die）\n", src.pos);
            } else {
            Action wend;
            wend.kind      = ActKind::WuGongEnd;
            wend.pos       = src.pos;
            wend.target    = dst->pos;
            wend.protector = curProtector;   // >0 时保护者和攻击方一起 快速移动回战斗坐标
            pending_.push_back(wend);
            }
        physDone: ;
            }
    }

    pendingReady_ = true;
    phase_        = Simulate;
    timer_        = 0.5f;       // 播放完成后再等半秒进下一阶段
    Log("[BATTLE] round %d simulate: %d actions\n", round_, (int)pending_.size());
}

std::vector<Action> BattleField::TakePending()
{
    std::vector<Action> out;
    out.swap(pending_);
    pendingReady_ = false;
    return out;
}

void BattleField::DoRoundEnd()
{
    // 逃跑成功时 OnFleeEnd 已经把 finished_ 置上（回合根本走不到这里）。
    // 这里只是兜底：万一动作被跳过，也别把逃跑的人当成还在场上的人继续下一回合。
    if (fleeOk_) {
        Log("[BATTLE] 玩家逃跑成功，战斗结束（兜底）\n");
        finished_ = true;
        phase_    = Finished;
        fleeOk_   = false;
        return;
    }
    TickBuffs();

    // ---- 内丹特效随机切换（服务端 战斗/对象/对象.lua:390-393）----
    //   if 内丹列表[2] then
    //       local i = math.random(#内丹列表)
    //       内丹列表[i]:切换内丹BUFF(self)
    //   end
    //   即：身上有 2 颗及以上内丹时，每回合结束从【全部内丹】随机选一颗重新挂；
    //   每颗按自己的 转生 0~3 取 _bid[转生+1] 对应的特效变体。
    //   服务端 BUFF 名称统一是"内丹特效"，BUFF添加前 会先删掉旧的，所以一只兽
    //   同一时刻只保留一个特效；这里用 JianBF(旧) + JiaBF(新) 复现同一效果。
    {
        bool any = false;
        for (size_t ci = 0; ci < units_.size(); ++ci)
        {
            Unit& u = units_[ci];
            if (!u.alive || u.vanish) continue;

            int ids[8];
            const int n = NeidanFxList(u, ids, 8);
            if (n < 2) continue;                    // lua 判的是 内丹列表[2]

            const int pick = rng_.Range(0, n - 1);
            const int old  = (ci < neidanFx_.size()) ? neidanFx_[ci] : 0;
            if (old > 0)
            {
                Action off;
                off.kind = ActKind::JianBF; off.pos = u.pos; off.target = u.pos;
                off.id   = old;
                pending_.push_back(off);
            }
            if (ci < neidanFx_.size()) neidanFx_[ci] = ids[pick];
            if (ci < neidanP_.size())  neidanP_[ci].fxId = ids[pick];   // 重新参战沿用它

            Action on;
            on.kind = ActKind::JiaBF; on.pos = u.pos; on.target = u.pos;
            on.id   = ids[pick];
            pending_.push_back(on);
            any = true;
            Log("[NEIDAN] 回合结束切换内丹特效 pos%d id=%d（%d 颗随机第 %d 颗）\n",
                u.pos, ids[pick], n, pick + 1);
        }
        if (any) pendingReady_ = true;              // 先让表现层摘旧挂新，再进下一回合
    }

    // ---- 孩子天资（服务端 对象.lua:399-447，回合结束判一次）----
    //   主人.孩子增益 = {} → 按 取孩子技能几率 掷骰：
    //     吸收/玄冰甲类固定 40% → 护盾值 = 几率
    //     金刚护体 = 2 次物理格挡 / 铁布衫 = 1 次
    //     龙腾/先发制人 → 主人速度 +200（下回合结束 -200）
    //     清心咒/莲台心法 解 301，破冰术/飞龙在天 解 401，解毒术/丹青妙手 解 101
    for (size_t ci = 0; ci < units_.size(); ++ci)
    {
        Unit& ch = units_[ci];
        if (!ch.isChild || !ch.alive) continue;
        Unit* own = At(ch.childOwnerPos);
        if (!own) continue;

        if (ch.childSpeedBuff) { own->speed -= 200; ch.childSpeedBuff = false; }
        // 主人.孩子增益 = {}
        own->shieldShui = own->shieldHuo = own->shieldLei = own->shieldFeng = own->shieldGuiHuo = 0;
        own->childWuLi = 0;

        for (int t = 0; t < 3; ++t)
        {
            const std::string& nm = ch.childTalent[t];
            if (nm.empty() || nm == "淘气" || nm == "天真" || nm == "好奇") continue;
            const double chance = ChildStore::SkillChance((long long)ch.childRating,
                                                          (long long)ch.childIntimacy,
                                                          (long long)ch.childXiaoxin, nm);
            int roll = rng_.Roll100();

            double* sh = 0;
            if      (nm == "水系吸收" || nm == "玄冰甲") sh = &own->shieldShui;
            else if (nm == "火系吸收" || nm == "烈火甲") sh = &own->shieldHuo;
            else if (nm == "雷系吸收" || nm == "天雷甲") sh = &own->shieldLei;
            else if (nm == "风系吸收" || nm == "狂风甲") sh = &own->shieldFeng;
            else if (nm == "鬼火吸收" || nm == "冥火甲") sh = &own->shieldGuiHuo;

            if (sh) {
                if (rng_.Roll100() <= 40) {
                    *sh += chance;      // lua 直接把几率当护盾值（技能脚本按点数扣）
                    Log("[CHILD] 天资 %s 生效：主人 pos%d 护盾 +%.0f\n", nm.c_str(), own->pos, chance);
                }
                continue;
            }
            if (roll > chance) continue;

            if (nm == "金刚护体") {
                own->childWuLi = 2;
                Log("[CHILD] 天资 金刚护体：pos%d 物理格挡 2 次\n", own->pos);
            } else if (nm == "铁布衫") {
                own->childWuLi = 1;
                Log("[CHILD] 天资 铁布衫：pos%d 物理格挡 1 次\n", own->pos);
            } else if (nm == "龙腾" || nm == "先发制人") {
                own->speed += 200;
                ch.childSpeedBuff = true;
                Log("[CHILD] 天资 %s：pos%d 速度 +200\n", nm.c_str(), own->pos);
            } else if (nm == "清心咒" || nm == "莲台心法") {
                buffs_.erase(std::remove_if(buffs_.begin(), buffs_.end(),
                    [&](const ActiveBuff& ab){ return ab.pos == own->pos && ab.b.ctrl == SCTRL_HUNLUAN; }),
                    buffs_.end());
                Log("[CHILD] 天资 %s：解除 pos%d 混乱\n", nm.c_str(), own->pos);
            } else if (nm == "破冰术" || nm == "飞龙在天") {
                buffs_.erase(std::remove_if(buffs_.begin(), buffs_.end(),
                    [&](const ActiveBuff& ab){ return ab.pos == own->pos && ab.b.ctrl == SCTRL_FENGYIN; }),
                    buffs_.end());
                Log("[CHILD] 天资 %s：解除 pos%d 封印\n", nm.c_str(), own->pos);
            } else if (nm == "解毒术" || nm == "丹青妙手") {
                buffs_.erase(std::remove_if(buffs_.begin(), buffs_.end(),
                    [&](const ActiveBuff& ab){ return ab.pos == own->pos && ab.b.ctrl == SCTRL_ZHONGDU; }),
                    buffs_.end());
                Log("[CHILD] 天资 %s：解除 pos%d 中毒\n", nm.c_str(), own->pos);
            }
        }
    }

    phase_ = RoundEnd;
    timer_ = 0.2f;
    CheckFinish();
    if (!finished_) Log("[BATTLE] round %d end\n", round_);
}

// ---------------------------------------------------------------------------
//  P5：伤害入动作队列（表现层在命中帧才落账，这里只保证顺序与死亡标记）
// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
//  战斗播报（左下聊天面板）
//    Say()    : 塞一条纯文字动作（TiShi + text），ActionPlayer 轮到它时写进聊天框，
//               所以聊天顺序 = 动作播放顺序，和画面上"谁先动手"完全一致。
//    NameOf() : 显示名，没有名字就退回 "位置N"。
// ---------------------------------------------------------------------------
void BattleField::Say(int pos, const std::string& text)
{
    if (text.empty()) return;
    Action a;
    a.kind = ActKind::TiShi;
    a.pos  = pos;
    a.text = text;
    pending_.push_back(a);
}

std::string BattleField::NameOf(int pos) const
{
    for (size_t i = 0; i < units_.size(); ++i)
        if (units_[i].pos == pos && !units_[i].name.empty()) return units_[i].name;
    char buf[32];
    snprintf(buf, sizeof(buf), "位置%d", pos);
    return buf;
}

void BattleField::PushDamage(int srcPos, int dstPos, double dmg, int tag, bool magic)
{
    Action hit;
    hit.kind   = magic ? ActKind::FaShang : ActKind::WuShang;
    hit.pos    = dstPos;
    hit.target = dstPos;
    hit.value  = dmg;
    hit.tag    = tag;
    (void)srcPos;
    Unit* t = At(dstPos);
    if (t) {
        WakeOnHitKernel(dstPos);      // 一打就醒（昏睡解除后会补一次出手）
        // 用【影子血量】判死：同一回合里前面几段（法连/连击/隔山）的伤害还没落账，
        // 拿真实 hp 算会永远算不出"这一段把它打死"（原来就是这么错的）。
        const int ti = (int)(t - &units_[0]);
        const double base = (ti >= 0 && ti < (int)shadowHp_.size()) ? shadowHp_[ti] : t->hp;
        hit.dead = (base - dmg <= 0);
        hit.vanish = VanishOnDeath(*t);
        // 被防御的物理伤害 → 目标播 动作_防御（物伤.lua:37）
        if (!magic) hit.defend = t->defending;
    }
    pending_.push_back(hit);
}

// ---------------------------------------------------------------------------
//  取法术目标（服务端 对象\对象.lua 取法术目标 -> 事件.lua:350-433）
//    1) 首目标钉在表头；
//    2) 候选 = 对方存活单位（含召唤兽），剔除【被封印】的；
//    3) 不足 n 个时随机补足（服务端 无排序函数的技能都是"首目标 + 随机"）。
//  返回 units_ 下标。原来这里是"按 units_ 数组顺序往后凑"，群法打到谁全靠站位，
//  与原版不一致；法连段也要靠它重新取目标（对象.lua:938 每段 goto loop）。
// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
//  取法术目标（服务端 战斗\对象\事件.lua:350-433 逐行照搬）
//
//    1) 阵营：函数名 = '取' + (法术.敌方可 and '敌方' or '我方') + (存活可用 and '存活' or '死亡')
//       法术.敌方可 / 己方可用 来自 沙盒.lua:428 解析技能脚本的 对象 位段
//       （bit0 = 己方可用, bit1 = 敌方可用），值见每个 skill/*.lua 的 对象 字段：
//         对象=1 → 只能加自己人（加攻/加速/加防/守护/法宝给自己那批）
//         对象=2 → 只能打敌人
//    2) 特例：倩女幽魂 / 一曲销魂 / 银索金铃 / 大手印 / 锦襕袈裟 → 跟随首目标的阵营
//    3) n 是数字时：
//         list = 取(敌/我)存活(首目标)          ← 首目标本身已从候选里排除
//         若技能带排序函数（type(fun)=='function'）：table.sort(list, fun)
//             狮王之怒 / 魔神附身 → 攻击降序，其余 → 速度降序
//         table.insert(list, 1, 首目标)
//         剔除 封印（法术.程府 与 大手印 例外）
//         有 fun → 直接取前 n 个；没有 fun → 首目标 + 随机补足 n-1 个
// ---------------------------------------------------------------------------
// 阵营判定 / 首目标同侧 / 排序键 三个函数在 SkillData.cpp 里（SkillTargetsAlly 等），
// 菜单选目标时也要用，所以放在公共层。
std::vector<int> BattleField::PickSpellTargets(const Unit& src, const SkillDef* sk, int n, int preferPos)
{
    std::vector<int> out;
    if (n < 1) n = 1;

    // ---- 阵营 ----
    bool wantEnemy = !src.enemy;                       // 默认打对方
    if (SkillTargetsAlly(sk)) wantEnemy = src.enemy;   // 增益类：打自己这边
    if (SkillFollowFirst(sk) && preferPos > 0) {
        const Unit* f = const_cast<BattleField*>(this)->At(preferPos);
        if (f) wantEnemy = f->enemy;
    }
    // 大手印/程府 不剔封印
    const bool keepFengYin = (sk && sk->name && std::strcmp(sk->name, "大手印") == 0);
    const int  sortKey     = SkillSortKey(sk);

    std::vector<int> cand;
    for (size_t i = 0; i < units_.size(); ++i) {
        const Unit& v = units_[i];
        if (!v.alive || v.vanish) continue;
        if (v.isChild) continue;                       // 孩子不在 遍历我方/遍历敌方
        if (v.enemy != wantEnemy) continue;
        if (i < shadowHp_.size() && shadowHp_[i] <= 0) continue;   // 本回合已倒地
        if (!keepFengYin && CtrlOf(v.pos) == SCTRL_FENGYIN) continue;
        cand.push_back((int)i);
    }

    // 首目标优先（事件.lua:393 insert(list,1,首目标)）
    int firstIdx = -1;
    if (preferPos > 0) {
        for (size_t k = 0; k < cand.size(); ++k) {
            if (units_[cand[k]].pos == preferPos) { firstIdx = cand[k]; cand.erase(cand.begin() + k); break; }
        }
    }

    if (sortKey > 0) {
        // 有排序函数：稳定降序（速度 or 攻击）
        std::stable_sort(cand.begin(), cand.end(), [&](int a, int b) {
            return sortKey == 2 ? (units_[a].atk > units_[b].atk)
                                : (units_[a].speed > units_[b].speed);
        });
        if (firstIdx >= 0) out.push_back(firstIdx);
        for (size_t k = 0; k < cand.size() && (int)out.size() < n; ++k) out.push_back(cand[k]);
    } else {
        if (firstIdx >= 0) out.push_back(firstIdx);
        while ((int)out.size() < n && !cand.empty()) {
            const int k = rng_.Range(0, (int)cand.size() - 1);
            out.push_back(cand[k]);
            cand.erase(cand.begin() + k);
        }
    }
    return out;
}

// 服务端 战斗\对象\事件.lua:642 随机敌方存活目标()：
//   对方全部存活单位（含召唤兽）里随机取一个，跳过被封印的
int BattleField::RandomOppositePos(int selfPos)
{
    const Unit* self = At(selfPos);
    if (!self) return 0;
    std::vector<int> cand;
    for (const Unit& v : units_) {
        if (!v.alive || v.vanish) continue;
        if (v.isChild) continue;                 // 服务端 遍历我方/敌方 不含 21..30
        if (v.enemy == self->enemy) continue;
        if (CtrlOf(v.pos) == SCTRL_FENGYIN) continue;
        cand.push_back(v.pos);
    }
    if (cand.empty()) return 0;
    return cand[rng_.Range(0, (int)cand.size() - 1)];
}
int BattleField::CtrlOf(int pos) const
{
    // 一个单位身上可能同时挂着好几个状态（比如先中毒再被昏睡）。
    // 原来这里返回"数组里第一个 ctrl != 无"的 BUFF —— 中毒(5) 先加进去后，
    // 后面再加昏睡/混乱/封印都会被中毒顶掉，出手判定就看不见真正该生效的控制。
    // 服务端 对象.lua 的 是否封印/是否昏睡/是否混乱 是各自独立判断的，
    // 这里改成按优先级挑最该生效的那个：封印 > 昏睡 > 混乱 > 遗忘 > 中毒。
    int best = SC_NONE_CTRL;
    int bestRank = 99;
    auto rank = [](int c) -> int {
        switch (c) {
        case SCTRL_FENGYIN: return 0;
        case SCTRL_HUNSHUI: return 1;
        case SCTRL_HUNLUAN: return 2;
        case SCTRL_YIWANG:  return 3;
        case SCTRL_ZHONGDU: return 4;
        default:            return 99;
        }
    };
    for (const ActiveBuff& ab : buffs_) {
        if (ab.pos != pos) continue;
        if (ab.b.ctrl == SC_NONE_CTRL) continue;
        const int r = rank(ab.b.ctrl);
        if (r < bestRank) { bestRank = r; best = ab.b.ctrl; }
    }
    return best;
}

bool BattleField::IsControlled(int pos) const
{
    int c = CtrlOf(pos);
    return c == SCTRL_FENGYIN || c == SCTRL_HUNSHUI;
}

// ---------------------------------------------------------------------------
//  回合开始的状态结算（服务端 战斗BUFF:BUFF回合开始）
//    Lua 战斗\对象\BUFF.lua:30 每回合开始把 回合数+1，然后调各法术脚本的
//    BUFF:BUFF回合开始 —— 混乱(301)/封印(401)/昏睡(201)/遗忘/中毒 全是同一句：
//        if math.random(100) < self.挣脱率 then self:删除() end
//    挣脱率 = 100 - 几率（在 添加到身上 时存进 BuffInst::escape）。
//    中毒 额外：没挣脱 → 目标 减少气血(毒伤害)，之后 毒伤害 = floor(*0.75)。
//    回合结束只判"回合数 >= 回合"（见 TickBuffs），不再扣血。
// ---------------------------------------------------------------------------
void BattleField::TickBuffRoundStart()
{
    bool any = false;
    for (size_t i = 0; i < buffs_.size(); ) {
        ActiveBuff& ab = buffs_[i];
        Unit* t = At(ab.pos);
        if (!t || !t->alive) { ++i; continue; }

        // ---- 1) 挣脱（Lua math.random(100) < 挣脱率，随机是 1..100）----
        if (ab.b.escape > 0 && rng_.Roll100() < ab.b.escape) {
            RevertBuffStats(*t, ab.b);            // 挣脱 = 那个 BUFF 直接删掉
            Action off;
            off.kind = ActKind::JianBF; off.pos = ab.pos; off.target = ab.pos;
            off.id = ab.b.buffId;
            pending_.push_back(off);
            any = true;
            Log("[SKILL] pos%d %s 挣脱成功（挣脱率%.0f%%）\n",
                ab.pos, ab.b.name.c_str(), ab.b.escape);
            buffs_.erase(buffs_.begin() + i);
            continue;
        }

        // ---- 2) 只有中毒继续结算掉血 ----
        if (ab.b.ctrl != SCTRL_ZHONGDU) { ++i; continue; }
        double d = std::floor(ab.b.dotDmg);
        if (d <= 0) { ++i; continue; }

        Action hit;
        hit.kind   = ActKind::FaShang;
        hit.pos    = ab.pos;
        hit.target = ab.pos;
        hit.value  = d;
        hit.dead   = (t->hp <= d);
        hit.tag    = 0;
        hit.vanish = VanishOnDeath(*t);
        pending_.push_back(hit);
        any = true;
        Log("[SKILL] 中毒 pos%d 回合开始 -%.0f（下一回合 %.0f）\n",
            ab.pos, d, std::floor(ab.b.dotDmg * 0.75));
        ab.b.dotDmg = std::floor(ab.b.dotDmg * 0.75);
        ++i;
    }
    if (any) pendingReady_ = true;      // 这批毒伤要先播完再开菜单
}

void BattleField::TickBuffs()
{
    bool any = false;
    for (size_t i = 0; i < buffs_.size(); ) {
        ActiveBuff& ab = buffs_[i];
        Unit* t = At(ab.pos);

        // 中毒掉血已改到【回合开始】（TickBuffRoundStart），这里只走到期

        if (ab.b.rounds > 0) --ab.b.rounds;
        if (ab.b.rounds <= 0) {
            if (t) RevertBuffStats(*t, ab.b);
            Action off;                       // 到期：摘掉身上的状态特效
            off.kind = ActKind::JianBF; off.pos = ab.pos; off.target = ab.pos;
            off.id = ab.b.buffId;
            pending_.push_back(off);
            any = true;
            Log("[BATTLE] 状态 %d 在 pos%d 到期（摘特效）\n", ab.b.buffId, ab.pos);
            buffs_.erase(buffs_.begin() + i);
            continue;
        }
        ++i;
    }
    // ★ 关键：这批 JianBF 必须让主循环取走播掉，否则下一回合 DoSimulate 的
    //   pending_.clear() 会把它们丢掉 —— 表现就是「状态到期了，身上的光效还在」
    //   （Lua 减BF.lua → 目标:删除BUFF(id) 是立即删的）
    if (any) pendingReady_ = true;
}

bool BattleField::AllDead(bool enemy) const
{
    bool any = false;
    for (const auto& u : units_) {
        if (u.enemy != enemy) continue;
        any = true;
        // ★ 孩子（21..30）**不参与胜负判定**：
        //   孩子没有气血、不能被攻击、也不出手（服务端 对象.lua:779-785；遍历我方/敌方
        //   不含 21..30），它只是站位参照。之前这里把孩子也算成"活着的敌方"，于是
        //   A 键调试编队（敌 11..15 每只都带一个孩子 26..30）把本体+召唤兽全清掉后，
        //   场上还剩下 5 个恒 alive 的孩子 → AllDead 永远 false → 战斗永远结束不了；
        //   自动战斗又会一直把"孩子"当目标提交指令（不可被攻击，白打）→ 无限回合空转。
        if (u.isChild) continue;
        if (u.alive) return false;
    }
    return any;
}

void BattleField::CheckFinish()
{
    if (AllDead(true) || AllDead(false)) {
        finished_ = true;
        phase_    = Finished;
        Log("[BATTLE] finished at round %d\n", round_);
    }
}

// ---------------------------------------------------------------------------
//  IBattleSink
// ---------------------------------------------------------------------------
void BattleField::OnDamage(int pos, double value, bool magic)
{
    Unit* u = At(pos);
    if (!u || !u->alive || value <= 0) return;

    // ★ 昏睡不在这里解除了。
    //   原来这里还有一句 WakeOnHit(pos)（"一打就醒"），但表现层的伤害是按动作队列
    //   重放的，比内核晚一个节拍。典型翻车：同一回合里 pos1 先被 落日熔金 打中、
    //   又被 迷魂醉 睡上 —— 重放到落日熔金那一帧的受击时 pos1 已经带着昏睡，
    //   这句就把昏睡撤掉了（没被打中却醒了），而且不走 减BF 动作，
    //   昏睡(201) 的环绕特效从此永远挂在人身上，看起来正是"昏睡受到攻击后不会清除"。
    //   正确口径（服务端 对象.lua 被物理攻击/被法术攻击）：内核在【生成这份伤害】时
    //   就 WakeOnHitKernel（会同时补一条 减BF 动作 + 登记本回合补出手），
    //   覆盖 物攻/法术/内丹/反震/反击/隔山/附法/保护替挡 全部伤害来源。

    if (u->hp > value) u->hp -= value;
    else              u->hp = 0;

    if (u->hp <= 0) {
        u->hp    = 0;
        u->alive = false;
        Log("[BATTLE] unit %d (%s) down (%s)\n", pos, u->name.c_str(), magic ? "magic" : "phys");
    }
}

void BattleField::OnDeath(int pos, bool vanish)
{
    Unit* u = At(pos);
    if (!u) return;
    u->alive  = false;
    u->hp     = 0;
    if (vanish) u->vanish = true;
}

void BattleField::OnVanish(int pos)
{
    Unit* u = At(pos);
    if (!u) return;
    u->vanish = true;                     // main 每帧按 u.vanish 把 unit 挪出画面
    Log("[BATTLE] unit %d (%s) 消失（死亡 2 秒）\n", pos, u->name.c_str());
}

void BattleField::OnFleeEnd()
{
    // 逃跑成功（服务端 对象.lua:1075-1104 指令_逃跑 → 战场:退出；客户端 逃跑.lua:26-27）：
    //   逃跑者与召唤兽从场上删除，本回合剩下的单位【不再出手】，战斗立刻结束
    fleeOk_   = true;
    finished_ = true;
    phase_    = Finished;
    Log("[BATTLE] 玩家逃跑成功，本回合剩余单位不再出手，战斗结束\n");
}

void BattleField::OnToast(const char* utf8)
{
    notice_    = utf8 ? utf8 : "";
    noticeTtl_ = 2.5f;
    Log("[BATTLE] 提示：%s\n", notice_.c_str());
}

bool BattleField::VanishOnDeath(const Unit& u) const
{
    // 服务端 对象.lua:134-135 —— 只有 是否召唤 / 是否怪物 是 true；
    // 玩家（含同伴）死后留墓碑。
    // 伙伴自带的召唤兽在服务端也是 是否召唤 = true（只是主人是机器人），所以同样消失。
    return u.enemy || u.isSummon || u.isPartnerPet;
}

int BattleField::PlayerUnitPos() const
{
    if (playerIdx_ >= 0 && playerIdx_ < (int)units_.size())
        return units_[playerIdx_].pos;
    for (size_t i = 0; i < units_.size(); ++i)
        if (!units_[i].enemy && !units_[i].isSummon && !units_[i].isChild &&
            !units_[i].isPartner && !units_[i].isPartnerPet && units_[i].alive)
            return units_[i].pos;
    return 0;
}

// ===========================================================================
//  P6：法系反震 / 即时胜负 / 保护 / 召唤 / 召还 / 捕捉 / 道具
// ===========================================================================

// ---- 用影子血量判"这个阵营还有没有人站着"（回合内即时胜负）----
bool BattleField::ShadowAlive(bool enemy) const
{
    for (size_t i = 0; i < units_.size(); ++i) {
        const Unit& u = units_[i];
        if (u.enemy != enemy) continue;
        // 孩子（21..25 / 26..30）不入 遍历我方/遍历敌方（服务端 对象.lua），
        //   因此也不参与"一方还有没有人站着"的判定——否则 1 血占位会一直挡住胜负。
        if (u.isChild) continue;
        if (!u.alive || u.vanish) continue;
        const double hp = (i < shadowHp_.size()) ? shadowHp_[i] : u.hp;
        if (hp > 0) return true;
    }
    return false;
}

// ---- 法系反震（服务端 对象.lua:1484-1503 被法术攻击 尾部）----
//   条件：挨打方 气血 > 0、法术名不是 天魔解体、没设 禁反震 标记
//   流程：random(100) <= 反震率 → 生成('反震', src)，伤害 = 本次伤害 * 反震程度% - 攻击方抗反震
void BattleField::TrySpellFanZhen(Unit& src, Unit& dst, double dmg)
{
    if (dmg <= 0) return;
    if (dst.fanZhenDeg <= 0 || dst.fanZhenRate <= 0) return;
    // 挨打方已经躺下就不反震（Lua: if self.气血 > 0）
    const int di = (int)(&dst - &units_[0]);
    if (ShadowHpOf(di) <= 0) return;
    if (rng_.Roll100() > dst.fanZhenRate) return;

    double dmgZ = std::floor(dmg * dst.fanZhenDeg * 0.01) - src.kangFanZhen;
    if (dmgZ < 1) dmgZ = 1;

    const int si = (int)(&src - &units_[0]);
    Action z;
    z.kind   = ActKind::FaShang;
    z.pos    = src.pos;
    z.target = src.pos;
    z.value  = dmgZ;
    WakeOnHitKernel(src.pos);          // 法系反震也是伤害：昏睡解除
    shadowHp_[si] -= dmgZ;
    z.dead = (shadowHp_[si] <= 0);
    z.vanish = VanishOnDeath(src);
    pending_.push_back(z);
    Log("[NEIDAN] 法反震 pos%d → pos%d dmg=%.0f（率%.2f%% 程度%.2f%%）\n",
        dst.pos, src.pos, dmgZ, dst.fanZhenRate, dst.fanZhenDeg);
}

// ---- 内核侧解除昏睡（会登记"本回合要补一次出手"）----
bool BattleField::WakeOnHitKernel(int pos)
{
    for (size_t i = 0; i < buffs_.size(); ++i) {
        if (buffs_[i].pos != pos || buffs_[i].b.ctrl != SCTRL_HUNSHUI) continue;
        Unit* t = At(pos);
        if (t) RevertBuffStats(*t, buffs_[i].b);
        Action off;
        off.kind = ActKind::JianBF; off.pos = pos; off.target = pos;
        off.id = buffs_[i].b.buffId;
        pending_.push_back(off);
        buffs_.erase(buffs_.begin() + i);
        wokeList_.push_back(pos);
        Log("[SKILL] pos%d 被打醒，昏睡解除\n", pos);
        return true;
    }
    return false;
}

// ---- 保护 ----
bool BattleField::SetGuard(int protectorPos, int targetPos)
{
    Unit* p = At(protectorPos);
    Unit* t = At(targetPos);
    if (!p || !t || !p->alive || !t->alive) return false;
    if (p->enemy != t->enemy) return false;          // 只能保护自己人
    if (protectorPos == targetPos) return false;     // 不能保护自己
    const int ti = (int)(t - &units_[0]);
    if ((int)guardOf_.size() != (int)units_.size()) guardOf_.assign(units_.size(), 0);
    if ((int)guardUsed_.size() != (int)units_.size()) guardUsed_.assign(units_.size(), false);
    guardOf_[ti]   = protectorPos;
    guardUsed_[ti] = false;
    return true;
}

int BattleField::ProtectorOf(int pos) const
{
    for (size_t i = 0; i < units_.size(); ++i) {
        if (units_[i].pos != pos) continue;
        if (i >= guardOf_.size()) return 0;
        if (i < guardUsed_.size() && guardUsed_[i]) return 0;
        return guardOf_[i];
    }
    return 0;
}

// ---- 召唤 / 召还：位置 +5 的那一格（服务端 加入(位置+5) / 退出(位置+5)）----
int BattleField::SummonSlotPos() const
{
    for (const Unit& u : units_)
        if (u.isSummon && !u.enemy && u.alive && !u.vanish) return u.pos;
    return 0;
}

bool BattleField::SummonOnField() const { return SummonSlotPos() != 0; }

bool BattleField::SendSummonBack(bool quiet, int actorPos)
{
    const int slot = SummonSlotPos();
    if (slot == 0) { if (!quiet) Log("[BATTLE] 召还失败：场上没有召唤兽\n"); return false; }
    SetUnitPresent(slot, false);
    Action a; a.kind = ActKind::ZhaoHuanBack;
    a.pos = (actorPos > 0) ? actorPos : slot;     // 主人做收回动作
    a.target = slot;
    pending_.push_back(a);
    Log("[BATTLE] 召还 pos%d（召唤兽退场）\n", slot);
    return true;
}

bool BattleField::SendSummonBack() { return SendSummonBack(false); }

bool BattleField::SummonReserveOut(int idx, int actorPos)
{
    // 找出召唤兽那一格：优先在场的那只，其次找编制里 isSummon 的占位
    int slot = SummonSlotPos();
    if (slot == 0) {
        for (const Unit& u : units_) if (u.isSummon && !u.enemy) { slot = u.pos; break; }
    }
    if (slot == 0) { Log("[BATTLE] 召唤失败：没有召唤兽格位\n"); return false; }

    if (idx >= 0 && idx < (int)summonReserve_.size()) {
        for (size_t i = 0; i < units_.size(); ++i) {
            if (units_[i].pos != slot) continue;
            Unit& dst = units_[i];

            // ★ 对齐 lua 战斗\对象\对象.lua:1014 指令_召唤 —— 服务端是
            //     local r = self:取召唤信息(位置+5); r.指令 = nil
            //     战场:加入(位置+5, v)  ← 这里【新建一个战斗对象】
            //   新对象的 BUFF列表 是空的、指令默认'物理'，旧兽身上的封印/昏睡/中毒、
            //   内丹特效、指令/目标、保护关系都不会带过来。
            //
            //   原来这里直接 dst = tpl 就地覆盖，位置 6 这条 BUFF 记录还留在 buffs_ 里，
            //   于是新召唤兽"继承"了旧兽的封印：
            //     怪物 随机敌方存活目标()（事件.lua:642）里 `not v:取BUFF('封印')` 直接把它筛掉，
            //     表现就是「怪物看不见新加入的召唤兽，一直打英雄」。
            //   同一格残留的 shadowHp_（旧兽=0）也会让当回合后面出手的怪判它"已倒地"而改打別处。
            int clearedBuff = 0;
            for (size_t b = 0; b < buffs_.size(); ) {
                if (buffs_[b].pos == slot) {
                    Action off;
                    off.kind = ActKind::JianBF; off.pos = slot; off.target = slot;
                    off.id = buffs_[b].b.buffId;
                    pending_.push_back(off);
                    buffs_.erase(buffs_.begin() + b);
                    ++clearedBuff;
                } else ++b;
            }
            if (i < neidanFx_.size() && neidanFx_[i] > 0) {
                Action off;
                off.kind = ActKind::JianBF; off.pos = slot; off.target = slot;
                off.id = neidanFx_[i];
                pending_.push_back(off);
                neidanFx_[i] = 0;
            }

            Unit  tpl = summonReserve_[idx];
            dst        = tpl;
            dst.pos    = slot;
            dst.enemy  = false;
            dst.isSummon = true;
            dst.alive  = true;
            dst.vanish = false;
            // 上场气血/魔法 = 召唤兽自己的当前值（lua 对象\对象\对象.lua:50 战斗对象:初始化
            //   self.气血 = 对象.气血 / self.魔法 = 对象.魔法；召唤兽这层由 召唤:战斗_结束 写回），
            //   不是满血。没有记录（<=0）才按死亡 10% 留底兜底。
            dst.hp     = (tpl.hp > 0.0) ? std::min(tpl.hp, dst.maxHp)
                                        : std::max(1.0, std::floor(dst.maxHp * 0.1));
            dst.mp     = (tpl.mp >= 0.0) ? std::min(tpl.mp, dst.maxMp) : dst.maxMp;
            // 影子血量跟着新兽走：否则本回合内后面出手的单位仍把它当"已倒地"
            if (i < shadowHp_.size()) shadowHp_[i] = dst.hp;
            // 旧兽的指令/目标/保护关系不能留给新兽（lua：新对象 指令='物理'、目标=nil）
            if (i < cmds_.size()) { cmds_[i].kind = 1; cmds_[i].target = 0; cmds_[i].skill = 0; }
            if (i < guardOf_.size())   guardOf_[i]   = 0;
            if (i < guardUsed_.size()) guardUsed_[i] = false;
            if (i < neidanP_.size()) {                 // 换兽 = 内丹重算
                neidanP_[i] = NeidanCompute(dst);
                NeidanApplyPassive(dst, neidanP_[i]);
            }
            // 内丹特效：服务端召唤兽参战会再走一遍 切换内丹BUFF（原来换兽后特效会丢）
            if (i < neidanFx_.size() && i < neidanP_.size()) {
                const int fx = neidanP_[i].fxId;
                if (fx > 0) {
                    neidanFx_[i] = fx;
                    Action on;
                    on.kind = ActKind::JiaBF; on.pos = slot; on.target = slot;
                    on.id = fx;
                    pending_.push_back(on);
                }
            }
            summonReserve_.erase(summonReserve_.begin() + idx);
            Action a; a.kind = ActKind::ZhaoHuan;
            a.pos = (actorPos > 0) ? actorPos : slot;      // 主人结印，召唤兽登场
            a.target = slot;
            pending_.push_back(a);
            Log("[BATTLE] 召唤 %s 上场 pos%d（清掉旧兽残留 BUFF %d 个，目标/指令已重置）\n",
                dst.name.c_str(), slot, clearedBuff);
            return true;
        }
        return false;
    }
    // 没有备用列表：把召还下去的那只放回来
    if (!SetUnitPresent(slot, true)) { Log("[BATTLE] 召唤失败：pos%d 无法回场\n", slot); return false; }
    Action a; a.kind = ActKind::ZhaoHuan;
    a.pos = (actorPos > 0) ? actorPos : slot;
    a.target = slot;
    pending_.push_back(a);
    Log("[BATTLE] 召唤 pos%d 回场\n", slot);
    return true;
}

// ---- 捕捉（服务端 对象.lua:1037-1073 指令_捕捉）----
bool BattleField::Catchable(int pos) const
{
    const Unit* t = 0;
    for (const Unit& u : units_) if (u.pos == pos) { t = &u; break; }
    if (!t || !t->alive || t->vanish) return false;
    if (!t->enemy || t->isHero) return false;                  // 只能抓野怪
    if (!t->catchable) return false;                           // lua 可以捕捉 = false（头领 / 不可捕捉）
    for (const ActiveBuff& ab : buffs_)
        if (ab.pos == t->pos && ab.b.ctrl == SCTRL_FENGYIN) return false;   // 被封印的抓不了
    const std::string& base = t->originName.empty() ? t->name : t->originName;
    return SummonByName(base.c_str()) != 0;                 // 召唤库里有原型才抓得住
}

// ---- 道具：静态表来自 数据库\物品库.lua + scripts\item（生成于 src\war\BattleItemTable.cpp）----
// 规则（沙盒.lua:292-333）：条件&1 = 战斗是否可用，对象&1 人物 / &2 召唤
static const BattleItemDef* BattleItemUsable(int i)
{
    const BattleItemDef* d = BattleItemAt(i);
    if (!d || !d->battle || d->kind == 0 || d->custom) return 0;   // 专属脚本效果未实现，不进战斗列表
    return d;
}

int BattleField::ItemCount()
{
    int n = 0;
    for (int i = 0; i < BattleItemCount(); ++i) if (BattleItemUsable(i)) ++n;
    return n;
}

const char* BattleField::ItemName(int i)
{
    int k = 0;
    for (int j = 0; j < BattleItemCount(); ++j) {
        if (!BattleItemUsable(j)) continue;
        if (k++ == i) return BattleItemAt(j)->name;
    }
    return "";
}

int BattleField::ItemId(int i)
{
    int k = 0;
    for (int j = 0; j < BattleItemCount(); ++j) {
        if (!BattleItemUsable(j)) continue;
        if (k++ == i) return BattleItemAt(j)->id;
    }
    return 0;
}

bool BattleField::ItemUsableOnSummon(int i)
{
    int k = 0;
    for (int j = 0; j < BattleItemCount(); ++j) {
        if (!BattleItemUsable(j)) continue;
        if (k++ == i) return BattleItemAt(j)->summon;
    }
    return false;
}

int BattleField::ItemKind(int i)
{
    int k = 0;
    for (int j = 0; j < BattleItemCount(); ++j) {
        if (!BattleItemUsable(j)) continue;
        if (k++ == i) return BattleItemAt(j)->kind;
    }
    return 0;
}

int BattleField::ItemValue(int i)
{
    int k = 0;
    for (int j = 0; j < BattleItemCount(); ++j) {
        if (!BattleItemUsable(j)) continue;
        if (k++ == i) return BattleItemAt(j)->value;
    }
    return 0;
}


// ===========================================================================
//  指令实现（DoSimulate 里调用）
// ===========================================================================
void BattleField::DoProtect(int srcIdx, int dstPos)
{
    Unit& src = units_[srcIdx];
    Unit* t = At(dstPos);
    // Lua 保护只点【己方存活对象】，且不能点自己（SetGuard 里同样拦一道）
    if (!t || t->enemy != src.enemy || !t->alive || t->vanish || t == &src) {
        Log("[BATTLE] pos%d 保护目标 pos%d 非法（只能保护己方存活对象、不能保护自己）\n",
            src.pos, dstPos);
        return;
    }
    if (!SetGuard(src.pos, t->pos)) {
        Log("[BATTLE] pos%d 保护 pos%d 失败\n", src.pos, t->pos);
        return;
    }
    // Lua 里"点保护"只建立 保护 关系，当场没有任何动作可播（物攻.lua:20-26 才是
    // 抢位的那一刻）。所以这里不再推独立的 保护 动作，等物理攻击落到被保护者身上时
    // 由 WuGong(protector=…) 一并表现。
    Say(src.pos, src.name + " 保护 " + t->name);
    Log("[BATTLE] pos%d 保护 pos%d（本回合替挡一次物理伤害）\n", src.pos, t->pos);
}

void BattleField::DoSummonCall(int srcIdx, int slotIdx)
{
    Unit& src = units_[srcIdx];
    // lua 战斗\对象\对象.lua:1014 指令_召唤：
    //   local 召唤 = self.战场:加入(self.位置 + 5, v)   -- 无条件覆盖那一格
    // 所以服务端【不要求先召还】，场上有兽时再点召唤就是直接把这一格换成新的那只，
    // 旧兽随旧对象一起消失（没有召还动作、也没有回写气血）。
    // 原来这里遇到"召唤兽已经在场"就直接失败，与 lua 不一致。
    if (SummonOnField())
        Log("[BATTLE] pos%d 召唤：场上有召唤兽，按 lua 直接替换 pos%d\n",
            src.pos, SummonSlotPos());
    SummonReserveOut(slotIdx, src.pos);
    // 播报：召唤兽名（替换/新招都一样，直接报场上那一格的名字）
    {
        const std::string nm = NameOf(src.pos + 5);
        Say(src.pos, NameOf(src.pos) + " 召唤 " + nm);
    }
}

void BattleField::DoSummonBack(int srcIdx)
{
    Unit& src = units_[srcIdx];
    if (!SendSummonBack(false, src.pos)) Log("[BATTLE] pos%d 召还失败\n", src.pos);
    else Say(src.pos, NameOf(src.pos) + " 召还了召唤兽");
}

void BattleField::DoCatch(int srcIdx, int dstPos)
{
    Unit& src = units_[srcIdx];
    Unit* t   = At(dstPos);

    Action act;
    act.kind = ActKind::BuZhuo; act.pos = src.pos; act.target = dstPos;
    act.value = 0;
    act.text  = src.name + " 捕捉 " + NameOf(dstPos);

    if (!t || !Catchable(dstPos)) {
        pending_.push_back(act);
        Log("[BATTLE] 捕捉失败：pos%d 不是可捕捉的野怪\n", dstPos);
        return;
    }

    // 服务端 指令_捕捉：成功率 = 100（PVE 没有额外折扣），成功就生成一只召唤兽
    // 目标.原名：宝宝/头领的显示名带后缀，查召唤库要用原名
    const std::string baseName = t->originName.empty() ? t->name : t->originName;
    const SummonTpl* base = SummonByName(baseName.c_str());
    if (!base)
    {
        pending_.push_back(act);
        Log("[BATTLE] 捕捉失败：召唤库没有原型 %s\n", baseName.c_str());
        return;
    }
    SummonTpl tpl = *base;
    // 5 项随机（成长/初血/初法/初攻/初敏）：random(800,1000)/1000；
    //   原始值 < 1 的项取 (1-随机)+1（即 1.0~1.2），其余直接乘
    auto rollv = [&](float v) -> float {
        const double r = rng_.Range(800, 1000) / 1000.0;
        const double k = (v < 1.0f) ? (2.0 - r) : r;
        return (float)(v * k);
    };
    tpl.grow = rollv(tpl.grow);
    tpl.hp0  = (int)std::floor(rollv((float)tpl.hp0));
    tpl.mp0  = (int)std::floor(rollv((float)tpl.mp0));
    tpl.atk0 = (int)std::floor(rollv((float)tpl.atk0));
    tpl.spd0 = (int)std::floor(rollv((float)tpl.spd0));

    Unit ns;
    BuildSummonUnit(&tpl, (int)t->level, 0, 0.0, 0, 0, 0, 0, ns);
    // 技能计算（算法.lua:160-242）：新抓的兽亲密 0，天生技能里的被动项本场就生效
    {
        std::vector<std::string> names;
        if (tpl.skills && tpl.skills[0]) {
            std::string all = tpl.skills;
            size_t p0 = 0;
            while (p0 <= all.size()) {
                size_t p1 = all.find('|', p0);
                names.push_back(all.substr(p0, (p1 == std::string::npos) ? std::string::npos : p1 - p0));
                if (p1 == std::string::npos) break;
                p0 = p1 + 1;
            }
        }
        SummonSkillBonus sb;
        if (!names.empty() && ComputeSummonSkillBonus(names, 0.0, &sb))
            ApplySummonSkillBonus(sb, ns);
    }
    ns.isSummon = true;
    ns.enemy    = false;
    ns.originName = tpl.name;      // 召唤兽模板原名（不带“宝宝/头领”）
    ns.prof = 15000.0;
    // 天生技能：新抓到的兽本场就能用（和下一场从存档重建时同一套解析）
    if (tpl.skills && tpl.skills[0]) {
        std::string all = tpl.skills;
        size_t p0 = 0;
        while (p0 <= all.size()) {
            size_t p1 = all.find('|', p0);
            std::string nm = all.substr(p0, (p1 == std::string::npos) ? std::string::npos : p1 - p0);
            const SkillDef* sd = FindSkillByName(nm.c_str());
            if (sd && (sd->kind == SKK_DMG || sd->kind == SKK_STATE))
                ns.skills.push_back(sd->id);
            if (p1 == std::string::npos) break;
            p0 = p1 + 1;
        }
    }
    summonReserve_.push_back(ns);

    // lua 指令_捕捉 成功后立刻 self.对象:召唤_添加(召唤)，这里交给 main 落「召唤」表；
    // 不落库的话战斗对象销毁 = 抓到的兽消失，下一场仍读不到。
    if (onSummonCaptured)
    {
        CapturedSummon cs;
        cs.name  = tpl.name ? tpl.name : baseName;
        cs.shape = tpl.shape;
        cs.type  = tpl.type;
        cs.level = (int)t->level;
        cs.grow  = tpl.grow;
        cs.hp0   = tpl.hp0;
        cs.mp0   = tpl.mp0;
        cs.atk0  = tpl.atk0;
        cs.spd0  = tpl.spd0;
        onSummonCaptured(cs);
    }

    // 目标退出战场：Lua 指令_捕捉 只是 战场:退出(目标.位置)，客户端 捕捉.lua:40
    //   在法宝动画播完后 删除对象 —— 所以这里【不】推 死亡(SiWang) 动作（捕捉不播死亡），
    //   只把战斗状态置死，等 BuZhuo 动作播完由表现层 OnVanish 摘掉。
    const int ti = (int)(t - &units_[0]);
    t->hp = 0; t->alive = false;
    if (ti < (int)shadowHp_.size()) shadowHp_[ti] = 0;

    act.value = 1;
    pending_.push_back(act);
    Log("[BATTLE] 捕捉成功：%s(Lv%.0f) → 备用召唤兽（成长%.2f 初血%d 初攻%d 初敏%d）\n",
        t->name.c_str(), t->level, tpl.grow, tpl.hp0, tpl.atk0, tpl.spd0);
}

void BattleField::DoUseItem(int srcIdx, int dstPos, int itemId){
    Unit& src = units_[srcIdx];
    Unit* t   = At(dstPos);
    if (!t || !t->alive) { Log("[BATTLE] 道具：pos%d 无效目标\n", dstPos); return; }

    const BattleItemDef* def = BattleItemById(itemId);
    if (!def || !def->battle)
    {
        Log("[BATTLE] 道具 id=%d 不在战斗可用表里\n", itemId);
        OnToast("该道具战斗时不能使用。");
        return;
    }
    if (t->isSummon && !def->summon)
    {
        Log("[BATTLE] %s 对召唤兽不可用\n", def->name);
        OnToast("这个道具对召唤兽不能使用。");
        return;
    }
    if (t->isHero && !def->hero)
    {
        Log("[BATTLE] %s 对人物不可用\n", def->name);
        OnToast("这个道具对人物不能使用。");
        return;
    }
    if (def->custom)
    {
        Log("[BATTLE] %s：专属脚本效果未移植\n", def->name);
        OnToast("这个道具的战斗效果还没有移植。");
        return;
    }
    // ★ 双加药识别：lua 里 清风白雪 这类是 对象:双加(a,b)（脚本 类型=3），
    //   战斗走 战斗/对象/事件.lua:592-603 战斗对象:双加 → 增加气血(a,2) + 增加魔法(b,2)，
    //   客户端 气血.lua:20-24 特效==2 → 添加动画('add_hpmp')，魔法.lua:18-20 特效==2 不加动画。
    const int  scriptType = ItemScriptType(def->name);
    const bool dualItem   = ((scriptType & 3) == 3);
    if (!dualItem && def->kind != 1 && def->kind != 2)
    {
        Log("[BATTLE] %s：没有可直接执行的战斗效果\n", def->name);
        OnToast("这个道具的战斗效果还没有移植。");
        return;
    }

    // ★ 先算"实际生效量"，再决定要不要真的用掉这件药。
    //   以前是先 Take 再判满：满血时药被吃掉、却既不治疗也不出数字，
    //   表现上就是"点了没反应、还少了一瓶"。服务端 增加气血 也是封顶到最大气血，
    //   一点都加不进去时按"用不了"处理（不消耗）。
    const int ti   = (int)(t - &units_[0]);
    double    v    = def->value;
    const double hpRoom = (double)(t->maxHp - t->hp);
    const double mpRoom = (double)(t->maxMp - t->mp);
    double hpV = (dualItem || def->kind == 1) ? std::min(v, hpRoom) : 0.0;
    double mpV = (dualItem || def->kind == 2) ? std::min(v, mpRoom) : 0.0;
    if (hpV <= 0.0 && mpV <= 0.0)
    {
        Log("[BATTLE] %s：pos%d 气血/魔法都满了（%.0f/%.0f、%.0f/%.0f）→ 不消耗\n",
            def->name, t->pos, t->hp, t->maxHp, t->mp, t->maxMp);
        OnToast(dualItem ? "你的气血和魔法都已经满了。"
                         : (def->kind == 1 ? "你的气血已经满了。" : "你的魔法已经满了。"));
        return;
    }

    // 背包校验（服务端 对象.lua:970 从 self.对象.物品 取实例）：没有就不消耗、不播动作
    if (!Inventory::Get().Take(itemId, 1)) {
        Log("[BATTLE] 背包里没有 %s（id=%d）\n", def->name, itemId);
        OnToast("背包里已经没有这个道具了。");
        return;
    }

    // 扣掉了：出手动作 + 目标侧数据
    Action use;
    use.kind = ActKind::DaoJu; use.pos = src.pos; use.target = dstPos; use.id = itemId;
    use.text = src.name + " 使用道具「" + def->name + "」 → " + NameOf(dstPos);
    pending_.push_back(use);

    if (dualItem) {
        // 双加：气血那条带 特效=2（add_hpmp），魔法那条也带 特效=2 但客户端不加动画
        if (hpV > 0.0) {
            t->hp += hpV;
            if (ti < (int)shadowHp_.size()) shadowHp_[ti] = t->hp;
        }
        Action qx; qx.kind = ActKind::QiXue; qx.pos = t->pos; qx.target = t->pos;
        qx.value = hpV; qx.fx = 2;
        pending_.push_back(qx);
        if (mpV > 0.0) {
            t->mp += mpV;
            Action mf; mf.kind = ActKind::MoFa; mf.pos = t->pos; mf.target = t->pos;
            mf.value = mpV; mf.fx = 2;
            pending_.push_back(mf);
        }
        Log("[BATTLE] 道具 %s（双加） → pos%d 气血 +%.0f（%.0f/%.0f） 魔法 +%.0f（%.0f/%.0f）\n",
            def->name, t->pos, hpV, t->hp, t->maxHp, mpV, t->mp, t->maxMp);
        char msg[200];
        snprintf(msg, sizeof(msg), "%s：气血 +%.0f / 魔法 +%.0f", def->name, hpV, mpV);
        OnToast(msg);
    }
    else if (def->kind == 1) {
        t->hp += hpV;
        if (ti < (int)shadowHp_.size()) shadowHp_[ti] = t->hp;
        Action qx; qx.kind = ActKind::QiXue; qx.pos = t->pos; qx.target = t->pos;
        qx.value = hpV; qx.fx = 1;
        pending_.push_back(qx);
        Log("[BATTLE] 道具 %s → pos%d 气血 +%.0f（%.0f/%.0f）\n", def->name, t->pos, hpV, t->hp, t->maxHp);
        // 让玩家明确知道"加了、加了多少"（Lua 靠绿数字，这里再补一句文字）
        char msg[160];
        snprintf(msg, sizeof(msg), "%s：气血 +%.0f（%.0f/%.0f）", def->name, hpV, t->hp, t->maxHp);
        OnToast(msg);
    }
    else {
        t->mp += mpV;
        Action mf; mf.kind = ActKind::MoFa; mf.pos = t->pos; mf.target = t->pos;
        mf.value = mpV; mf.fx = 1;
        pending_.push_back(mf);
        Log("[BATTLE] 道具 %s → pos%d 魔法 +%.0f（%.0f/%.0f）\n", def->name, t->pos, mpV, t->mp, t->maxMp);
        char msg[160];
        snprintf(msg, sizeof(msg), "%s：魔法 +%.0f（%.0f/%.0f）", def->name, mpV, t->mp, t->maxMp);
        OnToast(msg);
    }
}

// 自检钩子：GDXY2_BATTLEUSE_ITEM=<道具名> —— 找 1 号位活着的人物，让它对自身用这件道具。
//   等价鼠标流程：战斗菜单「道具」→ 选中该药 → 点自己，用来核对 DoUseItem 的数值与 addon。
bool BattleField::DebugUseItemByName(const char* name)
{
    if (!name || !*name) return false;
    const BattleItemDef* def = BattleItemByName(name);
    if (!def) { Log("[BATTLE] 自检：战斗道具表里没有 %s\n", name); return false; }
    // 玩家操作的单位由 PlayerUnitPos() 决定（isHero 不是每个入口都会置，调试战斗里就是 false）
    const int ppos = PlayerUnitPos();
    Unit* u = ppos ? At(ppos) : nullptr;
    if (!u || !u->alive) {
        Log("[BATTLE] 自检：没有可操作的玩家单位（PlayerUnitPos=%d），跳过 %s\n", ppos, name);
        return false;
    }
    const int idx = (int)(u - &units_[0]);
    // 可选：先把主角血/蓝压到指定百分比（GDXY2_BATTLEUSE_HPMP="10,10"），
    //   否则满血时药不生效、看不到数字和 addon。
    if (const char* hp = getenv("GDXY2_BATTLEUSE_HPMP")) {
        int hpPct = atoi(hp), mpPct = hpPct;
        const char* comma = strchr(hp, ',');
        if (comma) mpPct = atoi(comma + 1);
        u->hp = u->maxHp * hpPct / 100.0;
        u->mp = u->maxMp * mpPct / 100.0;
        if (idx < (int)shadowHp_.size()) shadowHp_[idx] = u->hp;
        Log("[BATTLE] 自检：先把 pos%d 压到 气血 %.0f/%.0f 魔法 %.0f/%.0f\n",
            ppos, u->hp, u->maxHp, u->mp, u->maxMp);
    }
    // 可选：把主角速度拉满（GDXY2_BATTLEUSE_SPEED=9999），保证本回合先手出招，
    //   否则调试战斗里主角慢于野怪，药还没出手就被打倒（看不到动作/数字/addon）。
    if (const char* sp = getenv("GDXY2_BATTLEUSE_SPEED"))
        u->speed = atof(sp);
    Log("[BATTLE] 自检：%s（id=%d kind=%d）→ 对 pos%d 使用（气血 %.0f/%.0f 魔法 %.0f/%.0f 速 %.0f）\n",
        name, def->id, def->kind, ppos, u->hp, u->maxHp, u->mp, u->maxMp, u->speed);
    // 走真正的鼠标指令路径：战斗菜单「道具」→ 选药 → 点自己 = SubmitCommand(10, 自己, 道具id)
    //   （直接用 DoUseItem 会绕开回合排序，主角慢于敌人时还没出手就被打死，看不到动作）
    SubmitCommand(10, ppos, def->id);
    return true;
}

