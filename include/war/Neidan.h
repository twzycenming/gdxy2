#pragma once
// ============================================================================
//  Neidan.h  --  召唤兽内丹（服务端 lua\scripts-Server配置\skill\内丹\*.lua 的
//  纯 C++ 移植，不引任何 Lua 运行时）
//
//  口径（和用户确认过）：
//    * 内丹存在召唤兽自身属性里（Unit::neidan），**参战就生效**；
//    * 内丹作用在召唤兽自己身上，不是挂给英雄；
//    * 离队/进队只是队伍管理，跟内丹是否生效无关。
//
//  公式公共部分（服务端 初始化.lua:207 内丹系数调整 + 各内丹 取几率/取内丹）：
//      数值 = floor( (sqrt(召唤.等级*内丹.等级*0.04)*(1+0.25*内丹.转生)
//                     + pow(亲密,1/6)*内丹系数调整(召唤.转生,内丹.转生)*内丹.等级/50 )
//                    * 1000 ) * factor
//    factor 按内丹类别不同：几率类 0.000005、物理法术(附法) 0.000004、
//    躲闪率/反击率 0.00001；百分比 = ceil(数值*10000)/100。
// ============================================================================

#include "BattleTypes.h"

// 物理法术（附法）：召唤兽物理攻击命中后，按几率替换成一次元素法术伤害
struct NeidanFuFa
{
    int         skillId = 0;
    const char* name    = "";
    int         elem    = 0;    // SkillElem（1水 2火 3雷 4风）
    double      rate    = 0;    // 触发几率（%）
    double      dmg     = 0;    // 法术伤害（与攻方最大魔法有关）
};

// 主动内丹（类型 1，对象 2 = 对敌一个目标）
struct NeidanActive
{
    int         skillId = 0;
    const char* name    = "";
    int         kind    = 0;    // 1 HP→HP  2 HP→MP  3 MP→MP  4 MP→HP
    double      pct1    = 0;    // 牺牲比例（%）
    double      pct2    = 0;    // 换取/伤害比例（%）
};

struct NeidanParams
{
    bool   ok = false;

    // ---- 被动属性（参战即生效）----
    double fanZhenRate  = 0;    // 万佛朝宗：反震率（%）
    double fanZhenDeg   = 0;    // 万佛朝宗：反震程度（%）
    double dodgeAdd     = 0;    // 凌波微步：躲闪率（%）
    double kaiTian      = 0;    // 开天辟地：仙法几率无视抗性（%）
    double spellKbRate  = 0;    // 红颜白发：四系狂暴几率（%）
    double spellKbDeg   = 0;    // 红颜白发：四系狂暴程度（%）
    double counterRate  = 0;    // 借力打力：反击率（%）
    double counterCount = 0;    // 借力打力：反击次数上限
    double lianRate     = 0;    // 梅花三弄：法术连击几率（%）
    double lianCount    = 0;    // 梅花三弄：法术连击次数

    // ---- 事件 ----
    double geShaRate = 0;       // 隔山打牛：几率（%）
    double geShaPct  = 0;       // 隔山打牛：伤害 = 本次物攻伤害 * 该比例
    double ignoreGap = 0;       // 暗渡陈仓：无视对方躲闪/反击几率（%）
    NeidanFuFa fufa[5];         // 附法（祝融取火/大海无量/霹雳流星/乘风破浪/浩然正气）
    int        nFuFa = 0;

    NeidanActive act[4];        // 主动内丹（分光化影/天魔解体/小楼夜哭/青面獠牙）
    int          nAct = 0;

    // ---- 内丹特效 BUFF（服务端 各内丹 切换内丹BUFF：BUFF.id = _bid[转生+1]）----
    // 17 个内丹共 4 组 id（1301~1317），名称统一是"内丹特效"，BUFF添加前 会把
    // 上一个"内丹特效"删掉，所以场上一只召唤兽同时只留一个。
    // 服务端 进入战斗 只挂 内丹列表[1]（第一颗）；回合结束 若内丹列表[2] 存在，
    // 再从全部内丹里随机选一颗重挂（对象.lua:248、390）。
    // 0 = 没有内丹 或 该内丹没有特效码。
    int          fxId = 0;
    // 这个特效是哪个内丹挂上去的（UTF-8，最长 4 字 + 结尾）。
    // 仅用于日志排查；lua 战斗画面不显示内丹名称。
    char         fxName[40] = { 0 };
};

// ---- 内丹特效 id：按 内丹名 + 内丹转生(0~3) 取 _bid[转生+1] -----------------
// 1301/1302/1303/1314 红颜白发·开天辟地·梅花三弄·万佛朝宗
// 1304/1305/1306/1315 借力打力·隔山打牛·暗渡陈仓·浩然正气·凌波微步
// 1307/1308/1309/1316 祝融取火·大海无量·霹雳流星·乘风破浪
// 1310/1311/1312/1317 天魔解体·分光化影·青面獠牙·小楼夜哭
int NeidanFxId(const char* name, int reincarn);

// ---- 列出该单位身上所有可用内丹的特效 id（顺序 = Unit::neidan 顺序）-------
// 服务端 对象.lua:138 `内丹列表`：只收 元气>0 的内丹；这里以 level>0 近似，
// 顺便过滤掉没有特效码的未知内丹。返回写入 out 的个数。
int NeidanFxList(const Unit& u, int* out, int cap);

// ---- 内丹特效 id 属于哪一组（图标栏配色用）----------------------------------
//   1 = 1301~1303/1314（万佛朝宗·开天辟地·梅花三弄·红颜白发）
//   2 = 1304~1306/1315（借力打力·隔山打牛·暗渡陈仓·浩然正气·凌波微步）
//   3 = 1307~1309/1316（祝融取火·大海无量·霹雳流星·乘风破浪）
//   4 = 1310~1312/1317（天魔解体·分光化影·青面獠牙·小楼夜哭）
//   0 = 不是内丹特效 id
int NeidanFxGroup(int fxId);

// ---- 服务端 初始化.lua:207 内丹系数调整(召唤转生, 内丹转生) -----------------
double NeidanCoef(int summonZs, int ndZs);

// ---- 遍历 Unit::neidan，把 17 个内丹的公式全部算出来 ----------------------
NeidanParams NeidanCompute(const Unit& u);

// ---- 把被动属性写到单位身上（服务端 计算(召唤) 系列）----------------------
void NeidanApplyPassive(Unit& u, const NeidanParams& p);

// ---- 主动内丹：算出"打多少 / 自己掉多少"（气血魔法都按当前值）-------------
// 返回 false = 气血 <= 1，服务端直接 return（不能放）
bool NeidanCastActive(const Unit& src, const NeidanActive& a, double* dmg, double* selfLoss);

// ---- 主动内丹技能 id（菜单/日志用）---------------------------------------
bool IsNeidanActiveId(int id);
