#pragma once
// ============================================================================
//  BattleTypes.h  --  pure C++ battle kernel types (ported from lua-Server)
//
//  Field-name mapping to the server scripts (战斗\对象\对象.lua):
//      hp / maxHp        <- 气血 / 最大气血
//      mp / maxMp        <- 魔法 / 最大魔法
//      atk               <- 攻击          atkBonus <- 加成攻击
//      resist.jin..tu    <- 抗性.金/木/水/火/土   (the five-element value)
//      resist.defense    <- 抗性.防御
//      resist.kangShui   <- 抗性.抗水
//      resist.kangWuli   <- 抗性.物理吸收
//      resist.kuangBaoRate / zhiMingRate <- 抗性.狂暴几率 / 致命几率
//      resist.qiangKe    <- 抗性.强力克金...
//      qiangKeAdd        <- 增加强克效果   noAttrDmg <- 无属性伤害
//
//  NOTE: the server keeps 五行, 抗xx, 强力克xx, 狂暴几率, 致命几率 all inside
//  one table called "抗性", and the no-attribute check uses *separate* plain
//  fields 攻击方.金/木/水/火/土.  Both are modelled here exactly as in Lua.
// ============================================================================

#include <vector>
#include <string>
#include <cstdint>
#include <cmath>
#include <algorithm>

// ---------------------------------------------------------------------------
// Deterministic RNG standing in for Lua's math.random().
//   Next01()   == math.random()      -> [0, 1)
//   Range(a,b) == math.random(a,b)   -> [a, b] inclusive
//   Roll100()  == math.random(100)   -> [1, 100]
// The stream is an LCG on purpose: same seed => same sequence, so a battle can
// be replayed and diffed line-by-line against the server output.
// ---------------------------------------------------------------------------
struct Rng
{
    uint32_t s;
    Rng() : s(0x12345678u) {}
    explicit Rng(uint32_t seed) : s(seed ? seed : 0x12345678u) {}
    uint32_t NextRaw() { s = s * 1103515245u + 12345u; return s; }
    double   Next01()  { return (double)((NextRaw() >> 8) & 0xFFFFFFu) / 16777216.0; }
    int      Range(int lo, int hi)
    {
        if (hi <= lo) return lo;
        return lo + (int)((NextRaw() >> 8) % (uint32_t)(hi - lo + 1));
    }
    int      Roll100() { return Range(1, 100); }
};

// ---------- five elements -------------------------------------------------
struct Wuxing  { double jin = 0, mu = 0, shui = 0, huo = 0, tu = 0; };
struct QiangKe { double jin = 0, mu = 0, shui = 0, huo = 0, tu = 0; };

struct Resist
{
    // Lua: 抗性.金/木/水/火/土  --  the unit's five-element values (percent)
    double jin = 0, mu = 0, shui = 0, huo = 0, tu = 0;

    double defense     = 0;   // 抗性.防御
    double kangShui    = 0;   // 抗性.抗水
    double kangHuo     = 0;
    double kangLei     = 0;
    double kangFeng    = 0;
    double kangGuiHuo  = 0;
    double kangWuli    = 0;   // 抗性.物理吸收
    double kangLianJi  = 0;   // 抗连击率
    double kangZhiMing = 0;   // 抗致命几率

    double kuangBaoRate = 0;  // 抗性.狂暴几率  (yes, it lives in the resist table)
    double zhiMingRate  = 0;  // 抗性.致命几率

    double kangDu         = 0;  // 抗毒伤害
    double kangZhongDu    = 0;  // 抗中毒
    double kangSanShi     = 0;  // 抗三尸虫
    double kangWuShuXing  = 0;  // 抗无属性伤害
    double kangZhenShe    = 0;  // 抗震慑

    QiangKe qiangKe;            // 抗性.强力克X

    // --- P5：控制类抗性（服务端 抗性.抗混乱/抗封印/抗昏睡/抗遗忘） -------------
    double kangHunLuan    = 0;
    double kangFengYin    = 0;
    double kangHunShui    = 0;
    double kangYiWang     = 0;
    // --- P5：抗震慑拆成"气血/魔法"两段（服务端 抗震慑气血 / 抗震慑魔法） ------
    double kangZhenSheHp  = 0;
    double kangZhenSheMp  = 0;
};

// ---------------------------------------------------------------------------
//  P5：法术侧属性（服务端都散在单位身上：加强水 / 忽视抗水 / 水系狂暴几率 …）
//  下标与 Elem 一致：0 无 / 1 水 / 2 火 / 3 雷 / 4 风 / 5 鬼火 / 6 毒 / 7 三尸虫
// ---------------------------------------------------------------------------
struct MagicAttr
{
    double amp[8]     = { 0 };   // 加强X（百分比）
    double pierce[8]  = { 0 };   // 忽视抗X（点，直接进 (1+忽视/100-抗/100)）
    double kbRate[8]  = { 0 };   // X系狂暴几率（%）
    double kbDeg[8]   = { 0 };   // X系狂暴程度（%）
    double resKb[8]   = { 0 };   // 抗X法狂暴率（挨打方，%）

    double ampAtkSpell = 0;      // 加强加攻法术
    double ampDefSpell = 0;      // 加强加防法术
    double ampSpdSpell = 0;      // 加强加速法术
    double ampSanShiHeal = 0;    // 加强三尸虫回血程度
    double ampZhenShe = 0;       // 加强震慑
    double pierceZhenShe = 0;    // 忽视抗震慑

    // 控制类：下标 = SkillCtrl（1 混乱 / 2 封印 / 3 昏睡 / 4 遗忘 / 5 中毒）
    double ampCtrl[6]    = { 0 };  // 加强混乱/加强封印/…
    double pierceCtrl[6] = { 0 };  // 忽视抗混乱/忽视抗封/…
};

enum class Elem { None = 0, Shui, Huo, Lei, Feng, GuiHuo, Du, SanShi };

// 内丹实例：服务端存档 内丹 = { {名称=..., 等级=..., 转生=...}, ... }
// 内丹属于召唤兽自己的属性，参战即生效（公式吃 召唤.亲密/转生/等级）
struct NeidanInst
{
    int         skillId  = 0;       // 内丹技能 id（还没建表时靠 name 匹配）
    const char* name     = "";
    int         level    = 0;       // 内丹等级（self.等级）
    int         reincarn = 0;       // 内丹转生（self.转生）
};

struct Unit
{
    int         pos   = 0;
    bool        enemy = false;
    bool        alive = true;
    bool        vanish = false;      // 是否消失（死后从场上移除）
    std::string name;
    // 野怪显示名可能带「宝宝/头领」后缀；捕捉/召唤库查表要用原名（lua 目标.原名）
    std::string originName;
    // lua 野怪对象「可以捕捉」：头领=false、宝宝/普通=true（不能只凭召唤库有同名就抓）
    bool        catchable = false;
    // 这只单位来自「召唤」表哪一行（战斗结束回写气血/魔法用；0 = 非存档召唤兽）
    std::string summonNid;
    // 孩子（服务端 对象.lua:25-38）：位置 21..25，不出手、不作为攻击目标，
    // 只在回合结束给主人上「孩子增益」。孩子不入 遍历我方/遍历敌方，所以不可选。
    bool        isChild = false;
    // 队友（同一场团队战斗里别的客户端控制的人物/召唤兽）：
    //   站位由队长决定，敌人可以把他当目标，但指令不由本进程出（他自己那边在跑）。
    bool        isMate = false;
    // 伙伴（机器人）：lua 界面_伙伴.lua「参战」→ 服务端 角色_招募机器人
    //   机器人是我方队伍成员（位置 2..5），指令由 战斗\对象\对象.lua:558 机器人指令() 自己出：
    //   日常用 partnerSkill 施法，辅助 partnerAuxSkill 每 5 回合一次（冷却记在 partnerAuxCd）。
    //   ★ 玩家指令菜单不能接管它（DoMenu 里直接 continue，PlayerUnitPos 也跳过）。
    bool        isPartner      = false;
    int         partnerSkill   = 0;   // 日常法术 id（0 = 没有 → 走物理）
    int         partnerAuxSkill = 0;  // 辅助法术 id（0 = 没有辅助技能）
    int         partnerAuxCd   = 0;   // 辅助法术冷却：上次使用的回合数 + 5
    // 伙伴自带的召唤兽（lua 机器人生成.lua: 每个机器人 1 只，位置 = 人物 + 5，
    //   战斗召唤指令 = '物理'）。★ 它【不是】玩家的召唤兽：isSummon 恒为 false，
    //   所以 SummonSlotPos / 召唤 / 召还 / 换兽 / 召唤菜单 全部碰不到它。
    bool        isPartnerPet   = false;
    int         partnerOwnerPos = 0;  // 主人位置（= 人格伙伴的 pos）
    int         childOwnerPos = 0;   // 21..25 -> 1..5
    // 孩子天资（服务端 对象.lua:399-447）：回合结束按几率给主人上「孩子增益」
    std::string childTalent[3];
    double      childRating = 0, childIntimacy = 0, childXiaoxin = 0;
    bool        childSpeedBuff = false;   // 本回合给主人加过 200 速度
    // 主人身上的孩子物理格挡次数：金刚护体=2 / 铁布衫=1（对象.lua:1301-1311）
    int         childWuLi = 0;

    double level = 1;
    double hp = 1, maxHp = 1;
    double mp = 0, maxMp = 0;

    double atk = 0, atkBonus = 0, speed = 0;
    double hitRate = 0, dodgeRate = 0, ignoreDodge = 0;

    double comboRate = 0, comboCount = 0;
    double fanJiRate = 0, fanJiCount = 0, ignoreFanJi = 0;

    double ignoreDefRate = 0, ignoreDefDegree = 0;   // 忽视防御几率 / 忽视防御程度

    double noAttrDmg = 0;        // 无属性伤害
    double qiangKeAdd = 0;       // 增加强克效果

    // --- water element set (龙卷雨击) ---
    double ampShui    = 0;       // 加强水
    double pierceShui = 0;       // 忽视抗水
    double shuiKbRate = 0;       // 水系狂暴几率
    double shuiKbDeg  = 0;       // 水系狂暴程度
    double shuiRes    = 0;       // 抗水法狂暴率 (挨打方)
    double shuiKang   = 0;       // 挨打方.抗水   (plain field, NOT 抗性.抗水)
    double kaiTian    = 0;       // 开天辟地

    bool   defending  = false;   // 指令 == '防御'

    double fanZhenRate = 0, fanZhenDeg = 0, kangFanZhen = 0;

    Resist resist;

    // P5：法术侧属性表 + 委托孩子增益护盾（0 = 没有）
    MagicAttr magic;
    double    shieldShui = 0, shieldHuo = 0, shieldLei = 0, shieldFeng = 0, shieldGuiHuo = 0;
    double    openTian = 0;        // 开天辟地（内丹，%概率无视抗性；0 = 没有）
    double    rage = 0;            // 怨气（法宝技能的第二种消耗）
    double    daShiChui = 0;      // 大势锤：忽视防御程度加成（%）
    bool      isHero = false;      // 玩家单位（用于胜负判定/菜单）

    // P5：召唤兽（服务端 对象/召唤）
    bool      isSummon  = false;
    int       shape     = 0;       // 外形 id
    double    intimacy  = 0;       // 亲密（内丹公式要用）
    int       reincarn  = 0;       // 转生
    std::vector<NeidanInst> neidan;   // 内丹（自身属性，参战生效）

    // P5：会的技能 id + 熟练度（服务端 技能.熟练度；门派技能上限 25000）
    std::vector<int> skills;
    // 英雄每个技能的独立熟练度，与 skills 按下标一一对应；召唤兽/怪物仍使用 prof。
    std::vector<double> skillProfs;
    double    prof = 1000.0;

    // 敌方 AI 的「施法几率」（对应 lua 战斗初始化 表里的 施法几率）
    //   -1 = 表里没写 → 对象.lua 的 指令 = {'物理','法术'}[math.random(2)] 50/50
    //    0 = 写死 0   → 永远物理
    //   >0 = 掷 100 面骰比较（>= 才放法术）
    int       castChance = -1;
};

// ---------- action contract (回合数据.lua) --------------------------------
enum class ActKind
{
    WuGong = 0,     // 物攻(位置,目标)
    WuShang,        // 物伤(数值,防御,死亡,消失)
    WuGongEnd,      // 物攻收尾：等整链(反击/附法/隔山)播完再回原位（物攻.lua 末尾）
    WuFan,          // 物反(目标)
    FuFa,           // 附法(id,目标)
    FaShu,          // 法术(id,目标)
    FaShuHou,       // 法术后
    FaShang,        // 法伤(数值,死亡,消失)
    DaoJu, ZhaoHuan, ZhaoHuanBack, BuZhuo, TaoPao,
    TiShi, HanHua,
    QiXue, MoFa,
    SiWang, FuHuo, JiaBF, JianBF,
    BaoHu           // 保护：pos 保护者、target 被保护者（Lua 保护.lua / 物理_生成保护）
};

struct Action
{
    ActKind     kind   = ActKind::TiShi;
    int         pos    = 0;     // 动作归属（物攻/法术 = 施法者）
    int         target = 0;     // 目标位置
    double      value  = 0;     // 物伤/法伤/气血/魔法数值
    int         id     = 0;     // 法术 / BUFF id
    bool        defend = false;
    bool        dead   = false;
    bool        vanish = false;
    bool        dodge  = false;
    int         tag    = 0;     // 0=普通 1=致命 2=狂暴
    // 法术的【全部目标位置】：Lua 法术.lua 的 t.目标 是整张表，
    // 播放时 for i,v in self.目标 do self.动画:显示(v.x,v.y) —— 每个目标各画一份特效。
    // 只对 FaShu 有意义；空了就退回 target 单点。
    std::vector<int> targets;
    // 气血/魔法这类"只改数字/条、不改目标动作"的动作（Lua 气血.lua/魔法.lua 都没有 动作_xxx）
    bool        noAnim = false;
    // Lua 数据 的【特效】字段（服务端 增加气血(v,特效) / 增加魔法(v,特效)）：
    //   1 = 单加 → 气血 add_hp / 魔法 add_mp（气血.lua:20-24、魔法.lua:18-20）
    //   2 = 双加 → 气血 add_hpmp（气血.lua:20-24），魔法在特效 2 时不加动画
    //   0 = 不带特效（例如 双加减出来的魔法那条）
    int         fx = 0;
    // ---- 保护（物攻.lua:20-69 / 服务端 对象.lua:1280-1291）----
    //   本段物攻由 protector 抢位替 target 挡下：原挨打方 实际伤害 = 0，
    //   protector 自己播一份物伤（物攻.lua:66 保护:播放战斗(目标.保护)）。
    int         protector = 0;        // 保护者位置（0 = 没有）
    double      protectValue = 0;     // 保护者吃到的伤害
    int         protectTag = 0;
    bool        protectDefend = false;// 保护者自己的 指令=='防御'
    bool        protectDead = false;
    bool        protectVanish = false;
    // 喊话（lua 战斗\回合数据.lua:83 战斗数据:喊话）：ActKind::HanHua 的富文本内容
    std::string text;
};

// playback-side callback: the kernel computed the number already, the view
// decides *when* it lands (at the hit frame), so the HP bar drops in sync.
struct IBattleSink
{
    virtual ~IBattleSink() {}
    virtual void OnDamage(int pos, double value, bool magic) = 0;
    virtual void OnDeath(int pos, bool vanish) = 0;
    // 死亡 2 秒后彻底消失（Lua 物伤.lua:60 / 法伤.lua:19 —— 自己.是否删除 = os.time()+2）
    virtual void OnVanish(int pos) { (void)pos; }
    // 逃跑成功（客户端 逃跑.lua 演完、服务端 指令_逃跑 成功即 退出战斗）：
    //   本回合剩下的单位不再出手，战斗直接结束
    virtual void OnFleeEnd() {}
    // 战斗中的文字提示（Lua 窗口层:提示窗口）：
    //   用道具被拒（气血已满 / 对召唤兽或人物不可用 / 背包里没了）之类要让玩家看见
    virtual void OnToast(const char* utf8) { (void)utf8; }
};
