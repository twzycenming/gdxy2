#pragma once
// ============================================================================
//  BattleField.h  --  the five-phase turn loop (port of 战斗\战场.lua:_战斗循环)
//
//  The server drives it with a coroutine that yields on every "wait for the
//  client to finish playing".  Here the same five stages are an explicit state
//  machine, advanced by Update(dt); a stage only leaves when the view reports
//  "playback idle", so the timing semantics are preserved.
//
//    EnterBattle   <- _阶段_进入战斗  (wait for intro)        10s timeout
//    RoundStart    <- _阶段_回合开始  (wait for round banner)  2s
//    Menu          <- _阶段_打开菜单  (wait for commands)     5s / auto
//    Simulate      <- _阶段_回合演算  (wait for action playback) 30s
//    RoundEnd      <- _阶段_回合结束  (wait for round end)     2s
// ============================================================================

#include "BattleTypes.h"
#include "SkillCast.h"
#include "Neidan.h"
#include <functional>
#include <vector>

class BattleField : public IBattleSink
{
public:
    enum Phase
    {
        None = 0,
        Enter,          // 进入战斗
        RoundStart,     // 回合开始
        Menu,           // 打开菜单（AI 自动出招）
        Simulate,       // 回合演算（动作播放中）
        RoundEnd,       // 回合结束
        Finished
    };

    BattleField();

    // ---- 组建 -------------------------------------------------------------
    void Clear();
    Unit& AddUnit(int pos, bool enemy, const std::string& name);
    void Begin();                     // 进入战斗（名字避开 Phase::Enter）

    // 召唤兽进队/离队：present=false → alive=false + vanish（退出出手顺序与画面），
    // 同时把 shadowHp 对齐；present=true → 满血回位。
    bool SetUnitPresent(int pos, bool present);

    // ---- 推进 -------------------------------------------------------------
    void Update(float dt);
    void SetViewBusy(bool busy) { viewBusy_ = busy; }

    // ---- P4：玩家指令菜单 -------------------------------------------------
    // 菜单阶段（phase_==Menu）里主循环把 UI 收集到的指令回填进来；
    // 等满 menuTimeout 还没回填就按"默认物理攻击第一个活敌"出手（对齐服务端超时口径）。
    bool  MenuWaiting() const { return phase_ == Menu; }
    float MenuLeft()    const { return (phase_ == Menu) ? timer_ : 0.0f; }
    void  SubmitCommand(int kind, int target, int skill = 0);   // 1物理 2法术 4防御 5逃跑

    // 菜单倒计时冻结：战斗中打开道具窗（选药）时把 timer_ 停住，
    // 否则本项目 5 秒倒计时会在选药途中抢先提交"默认物理攻击"。
    void  SetMenuPaused(bool on) { menuPaused_ = on; }
    bool  MenuPaused()   const { return menuPaused_; }

    // ---- 召唤兽指令（Lua 战斗_召唤菜单.lua：法术 / 道具 / 防御 / 保护，物理=点目标）----
    // 英雄先出、召唤兽后出：SubmitCommand 之后召唤兽在场就停下等它，
    // 由 SubmitSummonCommand 回填；超时按默认物理出手。
    bool SummonWaiting() const { return summonPending_; }
    void SubmitSummonCommand(int kind, int target, int skill = 0);
    int  PlayerSummonIndex() const;
    // 我方召唤兽的技能表 = 天生技能 + 主动内丹（1209~1212）。
    // 主动内丹不算"法术"：不花 MP，改花自己的气血/魔法，菜单里单独标注，
    // 提交时 SubmitSummonCommand 会把 kind=2 转成 kind=3（走 NeidanCastActive）。
    const std::vector<int>& SummonSkills(double* prof = 0) const;

    // 该位置能主动施放的内丹技能 id（没有就返回空表）
    std::vector<int> NeidanActivesAt(int pos) const;

    // 内丹常驻特效：返回 id（1301~1317，0 = 没有）；name 非空时回填内丹名（UTF-8）
    int NeidanFxAt(int pos, const char** name = 0) const;
    // 指令菜单倒计时。lua 服务端 辅助\战斗_倒时.lua 口径是 60 秒（misc/war/60.tcp 起数），
    // 这里默认就按 60 秒；要快速跑战斗自检可设 GDXY2_MENUTIME=5
    float menuTimeout   = 60.0f;

    // ---- P6：指令（保护 / 召唤 / 召还 / 捕捉 / 道具）-------------------------
    //   Cmd::kind：1物理 2法术 3内丹 4防御 5逃跑 6保护 7召唤 8召还 9捕捉 10道具
    int  SummonSlotPos() const;                 // 我方召唤兽在场位置（0 = 不在场）
    bool SummonReserveOut(int idx, int actorPos = 0);  // 把备用召唤兽放上场（idx<0 = 复用在场的这只）
    bool SendSummonBack();                      // 召还：把在场召唤兽收回去
    bool SummonOnField() const;                 // 现在有没有召唤兽在场上
    bool SendSummonBack(bool quiet, int actorPos = 0);
    // 多召唤列表：main 侧把身上的召唤兽塞进来，战斗里"召唤"就是从这里取一只
    void SetSummonReserve(const std::vector<Unit>& list) { summonReserve_ = list; }
    const std::vector<Unit>& SummonReserve() const { return summonReserve_; }
    int  SummonReserveCount() const { return (int)summonReserve_.size(); }
    bool SetGuard(int protectorPos, int targetPos);    // 保护：protector 保护 target
    int  ProtectorOf(int pos) const;            // 该位置此刻由谁保护（0 = 没人）
    bool Catchable(int pos) const;              // 该目标能不能被捕捉
    // 战斗道具最小集（服务端 item/*.lua 里的"战斗可用"子集，抽成静态表）
    static int  ItemCount();
    static const char* ItemName(int i);
    static int  ItemId(int i);
    static bool ItemUsableOnSummon(int i);
    static int  ItemKind(int i);                // 1 气血 / 2 魔法 / 0 无
    static int  ItemValue(int i);

    // ---- P5：玩家（1 号位英雄）能用的技能（技能 id 列表 + 各技能熟练度） ------------
    void SetHeroSkills(const std::vector<int>& ids, double prof,
                       const std::vector<double>& skillProfs);
    const std::vector<int>& HeroSkills() const { return heroSkills_; }
    const std::vector<double>& HeroSkillProfs() const { return heroSkillProfs_; }
    double HeroProf() const { return heroProf_; }

    // 英雄成功施放一个门派技能时回调技能 id；main 用它回写「技能」表熟练度。
    // lua 对象\法术\战斗.lua:22 在 战斗技能:法术施放 里 self:添加熟练度(1)。
    std::function<void(int skillId)> onHeroCastSkill;

    // 捕捉成功回调：lua 战斗\对象\对象.lua:1037-1067 指令_捕捉
    //   目标.原名查召唤库 → 五项随机 → 生成召唤 → self.对象:召唤_添加 + 战场:退出
    // BattleField 只负责战斗内结果；落库由 main 回调到 SummonStore。
    struct CapturedSummon
    {
        std::string name;       // 目标.原名（召唤库模板名）
        int         shape = 0;
        int         type = 0;
        int         level = 0;
        float       grow = 0.0f;
        int         hp0 = 0, mp0 = 0, atk0 = 0, spd0 = 0;
    };
    std::function<void(const CapturedSummon&)> onSummonCaptured;

    // ---- P5.2：内丹（内丹属于召唤兽自身属性，参战即生效）--------------------
    // 参数在这里按服务端公式一次算好并缓存，被动属性在 Begin() 落到单位身上
    const NeidanParams* NeidanOf(int pos) const;

    // F11 演示开关：本场战斗内把召唤兽的连击率/反击率拉满，方便肉眼验收
    // 「连击 / 反击」表现（不改公式、只在演示时覆盖两个字段）
    void SetNeidanDemo(bool on) { neidanDemo_ = on; }
    // 测试口径：强制某位置的连击率/段数（不受内丹公式限制）
    void SetForceCombo(int pos, double rate, double count);
    // 测试口径：强制某位置的反击率/每回合次数
    void SetForceCounter(int pos, double rate, double count);
    bool NeidanDemo() const { return neidanDemo_; }

    bool  HasPending() const { return pendingReady_; }
    std::vector<Action> TakePending();
    bool  FinishedAll() const { return finished_; }   // 名字避开 Phase::Finished
    // 测试钩子：直接把战斗置为胜利结束（GDXY2_BATTLEWIN 用，正常游戏不调用）
    void  ForceFinish();
    // 测试钩子：让 1 号位（活着的人物）在战斗里直接对自身用药（GDXY2_BATTLEUSE_ITEM 用）
    bool  DebugUseItemByName(const char* name);
#ifdef GDXY2_ENABLE_DEBUG_HOOKS
    // 自检用：给某格挂一个控制类 BUFF（默认封印），验证"新召唤兽会不会继承旧兽残留状态"
    void  DbgApplyBuff(int pos, int ctrl, int rounds);
    // 自检用：按真实 BUFF id 挂状态特效（核对 effect/<id>.tca 素材）
    void  DbgApplyBuffFx(int pos, int buffId, int rounds);
    int   DbgCtrlOf(int pos) const { return CtrlOf(pos); }
#endif
    Phase phase() const { return phase_; }
    int   Round() const { return round_; }

    std::vector<Unit>& Units() { return units_; }
    Unit* At(int pos);

    // 玩家操作的单位（1 号位英雄）的位置号；没有则 0
    int PlayerUnitPos() const;

    // ---- IBattleSink：动作播到命中帧时才真正落账 --------------------------
    void OnDamage(int pos, double value, bool magic) override;
    void OnDeath(int pos, bool vanish) override;
    // 死亡 2 秒后彻底消失（Lua 物伤.lua:60 / 法伤.lua:19 自己.是否删除 = os.time()+2）
    void OnVanish(int pos) override;
    // 逃跑成功（客户端 逃跑.lua 演完）：本回合剩余单位不再出手，战斗直接结束
    void OnFleeEnd() override;
    // 战斗中提示（Lua 窗口层:提示窗口）：主循环每帧取走显示
    void OnToast(const char* utf8) override;
    const std::string& NoticeText() const { return notice_; }
    void ClearNotice() { notice_.clear(); noticeTtl_ = 0.0f; }

    // ---- 规则开关（对应服务端 __配置） ------------------------------------
    bool   luanMin   = true;    // 乱敏
    int    maxRounds = 150;     // 回合上限
    double skillProf = 1000.0;  // 龙卷雨击 熟练度

private:
    void DoRoundStart();
    void DoMenu();
    void DoSimulate();
    void DoRoundEnd();
    void CheckFinish();

    bool AllDead(bool enemy) const;
    int  FirstAliveEnemy() const;
int  RandomOppositePos(int selfPos);   // 服务端 随机敌方存活目标()（含召唤兽）
    int  LowestHpEnemy() const;

    // 死后是否从场上消失（服务端 对象.lua:135 是否消失 = 是否召唤 or 是否怪物）
    bool VanishOnDeath(const Unit& u) const;

private:
    Phase  phase_        = None;
    float  timer_        = 0.0f;
    int    round_        = 0;
    bool   finished_     = false;
    bool   viewBusy_     = false;
    bool   pendingReady_ = false;
    bool   menuPaused_   = false;   // 菜单倒计时冻结（战斗中开着道具窗选药）
    std::string notice_;            // 战斗中最后一次提示文本（主循环取走后清空）
    float  noticeTtl_    = 0.0f;

    std::vector<Unit>   units_;
    std::vector<Action> pending_;
    Rng                 rng_;

    std::vector<double> shadowHp_;   // 本回合伤害的"影子血量"，用于判定后续单位是否已死
    // 喊话节流：记录每个位置最后一次喊话的回合（== round_ 表示本回合已说过）
    int                 shoutRound_[31] = { 0 };
    // 召唤兽离场时记下的气血/魔法（lua 对象\召唤\战斗.lua:50 战斗_结束 写回召唤本体，
    // 死亡按 10% 留底）；再上场时按这份值回场，而不是满血。
    std::vector<double> offHp_, offMp_;
    std::vector<NeidanParams> neidanP_;   // 按 units_ 下标缓存的内丹参数
    std::vector<int>          neidanFx_;  // 每个单位挂着的"内丹特效"id（0=无），离队时要摘掉
    bool                      neidanDemo_ = false;
    bool                      summonPending_ = false;   // 等待召唤兽指令
    int                 playerIdx_ = -1;   // 玩家操作的单位下标（现在是 1 号位英雄）
    // 主角这一格的下标（倒地也记）。lua 服务端 打开菜单 对倒地的玩家照样开菜单，
    // 执行自动 也照样把这一格和召唤兽那一格的指令一起交掉；C++ 的自动战斗要靠它
    // 判断"英雄倒地时还要不要等英雄指令"（详见 BattleField::SubmitCommand）。
    int                 heroIdx_   = -1;

    // ---- P5：技能与 BUFF ----
    std::vector<int>    heroSkills_;
    std::vector<double> heroSkillProfs_;
    double              heroProf_ = 1000.0;
    // SummonSkills() 返回的是"天生技能 + 主动内丹"的合成表，不能直接给 units_ 里的
    // vector 引用，所以缓存一份（每次调用重算，条数最多 4+4=8，代价可忽略）
    mutable std::vector<int> summonView_;
    struct ActiveBuff { int pos; BuffInst b; };
    std::vector<ActiveBuff> buffs_;

    void PushDamage(int srcPos, int dstPos, double dmg, int tag, bool magic);
    // 战斗播报：往动作队列塞一条"纯文字"动作（ActKind::TiShi + text），
    // 由 ActionPlayer 轮到它时写进左下聊天面板（谁对谁用了什么）。
    void Say(int pos, const std::string& text);
    // 单位显示名（带位置兜底，日志/播报都能用）
    std::string NameOf(int pos) const;
    // 取法术目标（服务端 事件.lua:350-433）：
    //   首目标钉表头 → (带排序函数的技能按 速度/攻击 降序 或 随机补足) → 剔封印
    //   阵营按 法术.敌方可/己方可用（对象 bit0/bit1）决定，大手印等随首目标同侧
    std::vector<int> PickSpellTargets(const Unit& src, const SkillDef* sk, int n, int preferPos);
    void TickBuffs();                 // 回合结束：到期回滚（中毒已改到回合开始结算）
    void TickBuffRoundStart();       // 回合开始：所有控制状态 掷挣脱；中毒再加 掉血 → 毒伤 ×0.75
    void TrySpellFanZhen(Unit& src, Unit& dst, double dmg);   // 法系反震（万佛朝宗）
    bool ShadowAlive(bool enemy) const;   // 用影子血量判阵营还有没有人（回合内即时胜负）
    double ShadowHpOf(int idx) const {    // 影子血量（回合内还没落账的血量）
        return (idx >= 0 && idx < (int)shadowHp_.size()) ? shadowHp_[idx] : 0.0; }
    bool WakeOnHitKernel(int pos);    // 受击解除昏睡，并登记"本回合被叫醒，要补一次出手"
    int  SkillOwnerIndex() const;
    bool IsControlled(int pos) const; // 被封印/昏睡/混乱/遗忘 → 本回合不能出手
    int  CtrlOf(int pos) const;       // 取该位置当前的控制类型（SCTRL_*），没有返回 SC_NONE_CTRL

    // ---- P6 指令实现（在 DoSimulate 里按 cmdKind 分支）----
    void DoProtect(int srcIdx, int dstPos);
    void DoSummonCall(int srcIdx, int slotIdx);
    void DoSummonBack(int srcIdx);
    void DoCatch(int srcIdx, int dstPos);
    void DoUseItem(int srcIdx, int dstPos, int itemId);

    struct Cmd { int kind = 1; int target = 0; int skill = 0; };   // kind: 见上（1..10）
    std::vector<Cmd> cmds_;          // 按 units_ 下标

    // ---- P6：保护关系 / 召唤兽备用位 / 回合内即时胜负 / 昏睡补出手 ----
    std::vector<int>  guardOf_;       // 按 units_ 下标：谁在保护它（0 = 没人），每回合重置
    std::vector<bool> guardUsed_;     // 本回合这份保护是否已经替挡过（Lua:已保护）
    std::vector<Unit> summonReserve_; // 备用召唤兽（召唤指令换上场；空 = 只有场上这只）
    std::vector<int>  wokeList_;      // 本回合被叫醒、还没出手的单位（要插回出手顺序）
    bool              earlyEnd_ = false;   // 回合内已经分出胜负（剩余单位不再出手）
    bool              fleeOk_   = false;    // 本回合玩家逃跑成功（esc_ok 播完、回合结束后退出战斗）
};
