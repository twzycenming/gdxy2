// SummonStore.hpp
//  单机版召唤兽存档：对齐 lua 服务端 对象\召唤\召唤.lua + 数据库\存档.lua + 存档属性_召唤.lua
//   - 表「召唤」列： nid/rid/外形/原形/原名/等级/获得时间/丢弃时间/数据
//   - 数据 = cmsgpack 包：成长/初血/初法/初攻/初敏/根骨/灵性/力量/敏捷/亲密/转生/
//           技能/领悟技能/内丹/是否参战/是否观看/名称颜色……（与 lua 存档同口径）
//   - 战斗侧 BuildSummonUnit 只吃模板 + 等级 + 加点；这里负责把存档字段还原成
//     模板副本和加点差值（根骨 - (等级-1)），再交给 SummonData 组 Unit。
#pragma once

#include <map>
#include <string>
#include <vector>

namespace SummonStore
{
    // 服务端 对象\法术\内丹.lua 存档字段（数据库\存档属性_内丹.lua）：
    //   技能/等级/经验/元气/最大元气/转生/点化
    struct Neidan
    {
        std::string name;          // 技能名（lua 存档字段「技能」）
        int         level = 1;
        long long   exp = 0;
        int         yuanqi = 6000;
        int         maxYuanqi = 6000;
        int         reincarn = 0;
        int         dianhua = 0;
    };

    // lua 沙盒\接口.lua:86-93 生成召唤的技能格子默认值
    //   类型 > 5：已开 2 / 封印 2 / 未开启 4
    //   其他    ：已开 1 / 封印 2 / 未开启 5
    struct SkillSlots
    {
        int opened = 1;     // 已开
        int sealed = 2;     // 封印
        int closed = 5;     // 未开启
    };

    // 属性窗口/战斗共用的四维结果（算法.lua:42-45）
    struct Stats
    {
        int maxHp = 0;
        int maxMp = 0;
        int atk = 0;
        int speed = 0;
    };

    struct Summon
    {
        std::string nid;
        long long   rid = 0;
        int         shape = 0;          // 外形（列 外形）
        int         originShape = 0;    // 原形（列 原形，客户端头像用）
        std::string originName;         // 原名（= 召唤库模板名）
        std::string name;               // 名称（数据.名称，缺省回落 原名）
        int         level = 0;
        long long   obtained = 0;       // 获得时间
        long long   discarded = 0;      // 丢弃时间

        int         reincarn = 0;       // 转生
        int         feisheng = 0;       // 飞升（0~3；lua 召唤.飞升，仅神兽可用）
        bool        huaxing = false;    // 化形（lua 召唤.化形）
        std::string feishengInit;       // 飞升初值：初血/初法/初攻/初敏（空=未选）
        double      intimacy = 0.0;     // 亲密
        int         loyalty = 100;      // 忠诚
        int         gugen = 0;          // 根骨
        int         ling = 0;           // 灵性
        int         li = 0;             // 力量
        int         min = 0;            // 敏捷
        int         potential = 0;      // 潜力
        int         dianhua = 0;        // 点化（龙之骨上限/装备判断用）

        // 服务端 召唤:使用龙之骨 / 使用龙涎丸 的存档字段
        int         dragonBoneCount = 0;
        int         dragonBoneHp = 0;
        int         dragonBoneMp = 0;
        int         dragonBoneAtk = 0;
        int         dragonBoneSpd = 0;
        int         longyanCount = 0;   // 龙涎丸次数
        long long   dyeColor = 0x01010101LL; // 染色；lua 存档默认 0x01010101=方案1（恒等色）

        bool        hasInitial = false; // 数据里有 成长/初值 → 覆盖模板
        float       grow = 0.0f;        // 成长
        int         hp0 = 0, mp0 = 0, atk0 = 0, spd0 = 0;

        int         type = 0;           // 召唤库 类型（1 血 / 2 攻 / 3 法）
        long long   nameColor = 3077448959LL; // lua 生成召唤 默认橙色
        bool        active = false;     // 是否参战
        bool        watching = false;   // 是否观看

        int         hp = -1, maxHp = 0; // 战斗后气血（-1 = 没存过）
        int         mp = -1, maxMp = 0;
        long long   exp = 0;            // 经验
        long long   maxExp = 0;         // 最大经验

        SkillSlots  skillSlots;         // 技能格子
        std::vector<std::string> learnedSkills; // 领悟技能（技能格子已开部分上阵）
        std::vector<std::string> skills;   // 后天/领悟技能名（天生技能由模板提供）
        // lua 数据.炼妖：数组，每个元素是 { 抗混乱=xx } / { 抗风=xx,抗水=xx,... }。
        // 炼妖窗口每次成功追加一项，卧龙丹清空；属性/抗性窗口按项求和。
        std::vector<std::map<std::string, double>> refine;
        std::vector<Neidan>      neidan;
    };

    // 捕捉成功时由 BattleField 回调上来的五项随机结果（对象.lua:指令_捕捉）
    struct Capture
    {
        std::string name;      // 目标.原名（模板名，不带“宝宝/头领”后缀）
        int         shape = 0;
        int         type = 0;
        int         level = 0;
        float       grow = 0.0f;
        int         hp0 = 0, mp0 = 0, atk0 = 0, spd0 = 0;
    };

    // 服务端 角色:召唤_添加：数量上限 = 10 + 转生*3
    int MaxCarry(int roleReincarn = 0);

    // 读整张「召唤」表；行顺序 = rowid（对应 lua 召唤/顺序）
    bool LoadAll(long long roleId, std::vector<Summon>& out);
    int  Count(long long roleId);

    // 捕捉落库：对象.lua:指令_捕捉 → __沙盒.生成召唤 → 角色:召唤_添加，
    // 存档口径为「召唤」表一行；第一只自动设为参战（否则角色没有参战召唤）
    int AddCaptured(long long roleId, const Capture& c, std::string* err = nullptr,
                    Summon* out = nullptr);

    // 按模板名新建一只（新手剧情 小五叶/小浪淘沙 用；等级 = lua 默认 0）
    int AddNamed(long long roleId, const std::string& name, int level = 0,
                 std::string* err = nullptr, Summon* out = nullptr);

    // 首次进战斗仍没有召唤兽时，补新手剧情第 2 步的两只（只补一次；已有行不动）
    bool EnsureStarterIfEmpty(long long roleId, std::vector<Summon>* out = nullptr);

    // 战斗结束回写参战召唤兽的气血/魔法/忠诚（lua 召唤:战斗_结束）
    bool SaveBattleState(long long roleId, const std::string& nid,
                         int hp, int maxHp, int mp, int maxMp, int loyalty);

    // GM 验收：把参战召唤兽造成「可转生」状态
    //   转生=0 / 等级=100（0 转门槛 {100,120,140}）/ 亲密=100000 / 四维=等级 / 潜力=等级*4
    //   没有参战召唤兽时先按新手剧情补一只小五叶。outNid/outName 回传被改的那只。
    bool GmReincarnReady(long long roleId, std::string* outNid = nullptr,
                         std::string* outName = nullptr, std::string* err = nullptr);

    // ==================== 经验（战斗/任务结算） ====================
    //  lua 三处口径：
    //   对象\召唤\接口.lua:172 接口:添加经验 —— 召兽本体加经验/逐级升级
    //   对象\召唤\接口.lua:221 接口:添加内丹经验 —— 身上每颗内丹按同一份经验加
    //   对象\角色\接口.lua:1090 接口:添加任务经验 —— 人物经验 + 召兽 n*1.5 + 内丹 n*1.5
    //  ownerLevel / ownerReincarn = 主人 等级/转生：lua 算法.lua:132 取等级上限 用它们
    //  （未转生：召兽不得超过主人 15 级；已转生：160 级以上不得高于主人）。传 0 表示未知，
    //  只按转生档位 {100,120,140,170} 封顶。
    bool AddExp(long long roleId, const std::string& nid, long long n,
                long long ownerLevel = 0, int ownerReincarn = 0,
                int* outLevels = nullptr, std::string* err = nullptr);

    //  outLines（可空）：lua 每加一颗内丹经验就一条 提示窗口：
    //    "#Y<召兽名>的内丹#G<技能>#Y获得了#R<n>#Y点经验"
    bool AddNeidanExp(long long roleId, const std::string& nid, long long n,
                      long long ownerLevel = 0, int ownerReincarn = 0,
                      std::string* err = nullptr,
                      std::vector<std::string>* outLines = nullptr);

    //  战斗结算入口：取「是否参战」那只，按 rate 倍（lua 任务结算固定 1.5）加
    //  召兽经验 + 内丹经验；rate = 0 表示脚本只给人物经验（如 lua 日常_帮派任务:190）
    //  outLines（可空）：逐条 提示窗口 文案（召兽一条 + 每颗内丹一条），与 lua 原文一致：
    //    "#Y你的召唤兽#R<名>#Y获得了<n>#Y点经验。"
    bool GrantBattleExp(long long roleId, long long n, double rate = 1.5,
                        long long ownerLevel = 0, int ownerReincarn = 0,
                        std::string* outName = nullptr, int* outLevels = nullptr,
                        std::vector<std::string>* outLines = nullptr);

    // ---- 召唤属性窗口/服务端通信.lua 的写入接口 ----
    // 天生技能（召唤库模板，按 外形/类型 → 原名 取）+ 存档 技能/领悟技能，合并去重。
    // 给「技能计算」用：lua self.技能 只含天生+领悟，内丹在 self.内丹 里单独算。
    void CollectSkillNames(const Summon& s, std::vector<std::string>* out);
    // 算法.lua:42-45：按存档最终四维重算 最大气血/最大魔法/攻击/速度
    bool ComputeStats(const Summon& s, Stats* out);
    // 对象/召唤/算法.lua:121 取升级经验：召唤兽经验库[等级+1]（0 基数组）
    long long ExpNeed(int level);
    // 按属性窗口预览（本地加点后的四维）
    bool ComputeStats(int level, int reincarn, float grow,
                      int hp0, int mp0, int atk0, int spd0,
                      int gugen, int ling, int li, int min, Stats* out);

    // 通信.lua:27 召唤_改名：仅改 名称
    bool Rename(long long roleId, const std::string& nid, const std::string& name,
                std::string* err = nullptr);
    // 通信.lua:88 召唤_加点：四维加值 + 扣潜力 + 刷新属性
    bool AddPoints(long long roleId, const std::string& nid,
                   int gugen, int ling, int li, int min,
                   std::string* err = nullptr, Summon* out = nullptr);
    // 召唤.lua:344 洗点处理：四维归等级，潜力 = 等级*4 + 转生*30
    bool ResetPoints(long long roleId, const std::string& nid,
                     std::string* err = nullptr, Summon* out = nullptr);
    // 通信.lua:42/153 参战、观看：全表只保留一只
    bool SetActive(long long roleId, const std::string& nid, bool active,
                   std::string* err = nullptr);
    bool SetWatching(long long roleId, const std::string& nid, bool watching,
                     std::string* err = nullptr);
    // 通信.lua:173 召唤_驯养：优先高级宠物口粮(+5)，其次宠物口粮(+2)，忠诚封顶 100
    bool Train(long long roleId, const std::string& nid,
               int* outLoyalty = nullptr, std::string* err = nullptr);
    // 通信.lua:130 召唤_放生：有内丹/参战中不能放生
    bool Release(long long roleId, const std::string& nid, std::string* err = nullptr);

    // ---- lua 对象\召唤\接口.lua:637 接口:转生处理（灵兽仙 1|我要转生召唤兽）----
    //   转生>=3 → "#Y目前最高转生3转"
    //   等级 < {100,120,140}[转生+1] → "#Y等级不满足转生条件"
    //   亲密 < {100000,200000,300000}[转生+1] → "#Y亲密不满足转生条件"
    //   扣亲密、转生+1、等级=0、四维=0、潜力=转生*30、成长+0.1、血法补满 → "#Y转生成功！"
    struct ReincarnOutcome
    {
        int         code = 0;   // 0=失败（msg 为提示原文） 1=成功
        std::string msg;        // 已带 #Y 色码，与 lua 逐字一致
        std::string effect;     // 日志摘要
    };
    ReincarnOutcome Reincarnate(long long roleId, const std::string& nid);

    // 自检/GM：直写存档字段 飞升（0~3）与 化形（true/false）
    //   lua 存档层没有独立列，二者都在「数据」包里（召唤.lua:143 / 接口.lua:661-666）
    bool SetFeishengHuaxing(long long roleId, const std::string& nid,
                            int feisheng, bool huaxing, std::string* err = nullptr);

    // ---- lua 对象\召唤\接口.lua:738 接口:飞升处理（天宫 神兽大将 1|我的神兽需要飞升）----
    //   类型 < 5 → "#Y只有神兽才可以飞升！"
    //   飞升 >= 3 → "#Y一只召唤兽最多只能飞升3次"
    //   门槛 {0转50, 0转100, 1转100}；第 3 次扣 5000000 银子（"你身上的银两不足！"）
    //   外形 {2030,2031,2032,2035,2036,2037} → {2011,2070,2071,2065,2064,2023}
    //   第1次 成长+0.1 且 原型=旧外形；第2次 成长+0.05；第3次 只置飞升并返回 code=2（弹初值菜单）
    struct FeishengOutcome
    {
        int         code = 0;   // 0=失败 1=成功 2=成功（第3次，需要弹初值菜单）
        std::string msg;        // 已带 #Y 色码（银子不足那条原文无 #Y）
        std::string effect;     // 日志摘要
        int         newShape = 0;
    };
    FeishengOutcome Feisheng(long long roleId, const std::string& nid);

    // 接口.lua:803 飞升3处理：飞升必须==3、未选过初值；初血/初法/初攻/初敏 +60
    FeishengOutcome FeishengChoose(long long roleId, const std::string& nid,
                                   const std::string& which);

    // 接口.lua:675 神兽更换造型：类型>=5、按「原形」找造型表、未解锁提示、扣 1000000
    //   variant = 原始外观 / 一飞外观 / 二飞外观
    FeishengOutcome ChangeShape(long long roleId, const std::string& nid,
                                const std::string& variant);

    // GM 验收：造一只「神兽」参战兽（类型>=5，默认超级蝙蝠 Lv100 0转，成长 1.3）
    //   已有类型>=5 的召唤兽则复用并重置等级/转生/飞升初值，方便反复点神兽大将
    bool GmDivineBeastReady(long long roleId, std::string* outNid = nullptr,
                            std::string* outName = nullptr, std::string* err = nullptr);

    // GM 验收：直改参战召唤兽的 转生/等级（飞升2→3 的门槛是 1转100，靠正常流程造不出来）
    bool SetReincarnLevel(long long roleId, const std::string& nid, int reincarn, int level,
                          std::string* err = nullptr);

    // 接口.lua:1419 角色:兑换神兽 —— 90 个「神兽碎片」随机换一只神兽
    //   code: 1 成功 / 2 召唤兽位满 / 3 碎片不足（无/不够）/ 4 扣碎片或落库失败
    //   位满时 lua return 字符串（走 NPC 对话框），其余走提示窗口
    int ExchangeDivineBeast(long long roleId,
                            std::string* outBeast = nullptr, std::string* outMsg = nullptr);

    // ---- lua 角色:角色_召唤物品使用(i, 召唤) → item:使用(召唤.接口) ----
    //   bagSlotIndex 是 Inventory 的 0 基格子（= lua 物品[i] 的 i-1）。
    //   口径：只有 召唤是否可用 的道具能进 召唤兽物品 窗口；本函数按道具名分发效果。
    struct ItemUseOutcome
    {
        int         code = 0;   // 0=不能用（msg 为提示） 1=用成功 2=用成功且这格用完
        std::string msg;        // 提示文本（与 lua 提示窗口同文案，已去 #Y/#R 色码）
        std::string effect;     // 效果摘要（写日志用）
    };
    ItemUseOutcome UseItemOnSummon(long long roleId, const std::string& nid, int bagSlotIndex);

    // ---- 内丹栏（lua 界面\窗口\召唤\内丹栏.lua + 对象\法术\内丹.lua）----
    //  最大经验 = 数据库/经验库.lua 内丹经验库[等级]；等级上限 = {100,120,140,170,200}[转生+点化]
    long long NeidanExpOf(int level);                  // 该等级升下一级所需经验（0 基数组 → 1 基入参）
    int       NeidanLevelCap(const Neidan& nd);        // 内丹:刷新等级上限
    int       NeidanMaxYuanqi(const Neidan& nd);       // 6000 + 等级*25

    // 通信.lua:489 召唤_内丹经验转换：
    //   满级 → 转生（内丹转生不可高于召唤兽）；否则把召唤兽 20% 经验（每次≥500）喂给内丹
    //   outLines = lua 的提示窗口文案（已带 #Y/#R 色码，与原文逐字一致）
    bool NeidanConvertExp(long long roleId, const std::string& nid,
                          const std::string& ndName,
                          std::vector<std::string>* outLines = nullptr,
                          std::string* err = nullptr);

    // 通信.lua:469 召唤_吐出内丹：内丹等级 -3（最低 1）变成背包里的「召唤兽内丹」
    bool NeidanSpit(long long roleId, const std::string& nid,
                    const std::string& ndName, std::string* err = nullptr);

#ifdef GDXY2_ENABLE_DEBUG_HOOKS
    // 自检：给真实存档里的召唤兽塞一颗内丹（与「使用内丹」同一写库路径）
    bool DebugGiveNeidan(long long roleId, const std::string& nid, const std::string& skill,
                         int level, int reincarn, int dianhua, long long exp, int yuanqi,
                         std::string* err = nullptr);
#endif

    // ---- lua 对象/召唤/通信.lua:326 召唤_炼妖(q) ----
    struct RefineOutcome
    {
        int         code = 0;   // 0=失败 1=成功 2=成功且这格用完
        std::string msg;
        std::string effect;
    };
    RefineOutcome Refine(long long roleId, const std::string& nid, int bagSlotIndex);
} // namespace SummonStore
