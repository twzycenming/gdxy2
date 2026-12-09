#include <vector>
#include "core/GameData.hpp"   // 运行时数据表（.inc 已改为从 data/tables/*.dat 装配）

#include "RoleGrowth.hpp"
#include "DatabaseInit.hpp"
#include "utils.hpp"

#include <cmath>
#include <cstdio>

// ============================================================================
//  RoleGrowth.cpp -- 英雄成长链路（对齐 lua 服务端）
//
//  lua 依据：
//    对象/角色/接口.lua  接口:添加经验 / 接口:添加等级
//    对象/角色/算法.lua  角色:基础属性计算 / 角色:取升级经验 / 角色:取等级上限
//    数据库/经验库.lua   人物经验库[转生+1][等级+1]
//
//  RoleExpTable.inc 由 lua 的 经验库.lua 原样导出：
//    行 1 = 未转生（转生 0），行 2~4 = 1~3 转，行 5 = 飞升
//    C++ 0 基下标 = 等级（对应 lua 的 [等级+1]）
// ============================================================================

namespace
{

#include "RoleExpTable.inc"

struct ExpRowRef { const long long* v; int n; };

const ExpRowRef kRows[5] =
{
    { kExpRow1.data(), kExpRow1N },
    { kExpRow2.data(), kExpRow2N },
    { kExpRow3.data(), kExpRow3N },
    { kExpRow4.data(), kExpRow4N },
    { kExpRow5.data(), kExpRow5N }
};

long long Level0(const RoleInfo& r)
{
    long long lv = r.DataNum("等级");
    if (lv <= 0) lv = r.DBNum("等级");
    return lv;
}

long long Reincarn(const RoleInfo& r)
{
    long long t = r.DataNum("转生");
    return t < 0 ? 0 : t;
}

} // namespace

// lua 角色:取升级经验 —— 表里没有就回 999999999
long long RoleExpNeed(long long reincarn, long long level)
{
    int row = (int)reincarn;
    if (row < 0) row = 0;
    if (row > 4) row = 4;

    if (level < 0) level = 0;
    if (level >= kRows[row].n)
        return 999999999;

    return kRows[row].v[level];
}

// lua 角色:取等级上限 —— 转生值 {102,122,142,180}（飞升 200 级本工程未接入）
int RoleLevelCap(long long reincarn)
{
    static const int kCap[4] = { 102, 122, 142, 180 };
    int i = (int)reincarn;
    if (i < 0) i = 0;
    if (i > 3) i = 3;
    return kCap[i];
}

// lua 角色:基础属性计算 —— 只算等级/四维/种族带来的基础值（装备/法宝/内丹暂不参与）
void RoleRecalcStats(RoleInfo& r, bool refill, bool forceBase)
{
    if (!r.HasData()) return;

    const long long lv   = Level0(r);
    const long long race = (r.DataNum("种族") > 0) ? r.DataNum("种族") : r.DBNum("种族");
    // lua: 根骨 = self.装备属性.根骨 + self.根骨（装备属性表缺失时按 0）
    //  旧存档的数据 blob 可能没有写四维（lua 存档属性默认值就是 0）→ 用 DataNumDefault，
    //  不再刷 “LuaValue 中不存在字段: 根骨/灵性/力量/敏捷”
    const long long gg   = r.DataNumDefault("根骨") + r.DataNum2("装备属性", "根骨");
    const long long lx   = r.DataNumDefault("灵性") + r.DataNum2("装备属性", "灵性");
    const long long ll   = r.DataNumDefault("力量") + r.DataNum2("装备属性", "力量");
    const long long mj   = r.DataNumDefault("敏捷") + r.DataNum2("装备属性", "敏捷");
    const double e = (100.0 - (double)lv) / 5.0;   // lua: (100 - 等级) / 5

    double hp = 0, mp = 0, atk = 0, spd = 0;
    switch (race)
    {
    case 2:  // 魔
        hp  = (lv + e) * (double)gg * 1.1  + 330;
        mp  = (lv + e) * (double)lx * 0.6  + 210;
        atk = (lv + e) * (double)ll * 1.3 / 5 + 80;
        spd = (10 + (double)mj) * 1.0;
        break;
    case 3:  // 仙
        hp  = (lv + e) * (double)gg * 1.0  + 300;
        mp  = (lv + e) * (double)lx * 1.4  + 390;
        atk = (lv + e) * (double)ll * 0.7 / 5 + 70;
        spd = (10 + (double)mj) * 1.0;
        break;
    case 4:  // 鬼
        hp  = (lv + e) * (double)gg * 1.25 + 270;
        mp  = (lv + e) * (double)lx * 1.05 + 350;
        atk = (lv + e) * (double)ll * 0.95 / 5 + 80;
        spd = (10 + (double)mj) * 0.85;
        break;
    default: // 人
        hp  = (lv + e) * (double)gg * 1.2  + 360;
        mp  = (lv + e) * (double)lx * 1.0  + 300;
        atk = (lv + e) * (double)ll * 0.95 / 5 + 70;
        spd = (10 + (double)mj) * 0.8;
        break;
    }

    const long long hpMax = (long long)hp;
    const long long mpMax = (long long)mp;
    // C++ 端还没有装备系统：lua 存档里的 最大气血/魔法/攻击/速度 含装备/称谓加成，
    // 直接覆盖会把老存档（如 35 级 5176 血）削成裸装值。这里取"只升不降"：
    // 计算结果高于存量才写入，否则保留存档值，避免加点/升级把玩家属性改小。
    auto keepMax = [&r, forceBase](const char* key, long long calc)
    {
        const long long old = r.DataNum(key);
        const long long v = (forceBase || calc > old) ? calc : old;
        r.data.Set(U(key), LuaValue::Num(v));
        return v;
    };
    const long long hpMax2 = keepMax("最大气血", hpMax);
    const long long mpMax2 = keepMax("最大魔法", mpMax);
    keepMax("攻击", (long long)atk);
    keepMax("速度", (long long)spd);

    // lua 刷新属性：refill(=来源1) 直接回满；否则只把越界/为 0 的拉回上限
    long long hpCur = r.DataNum("气血");
    long long mpCur = r.DataNum("魔法");
    if (refill || hpCur > hpMax2 || hpCur <= 0) hpCur = hpMax2;
    if (refill || mpCur > mpMax2 || mpCur <= 0) mpCur = mpMax2;
    r.data.Set(U("气血"), LuaValue::Num(hpCur));
    r.data.Set(U("魔法"), LuaValue::Num(mpCur));

    r.data.Set(U("最大经验"), LuaValue::Num(RoleExpNeed(Reincarn(r), lv)));
}

// lua 接口:添加等级
void RoleAddLevel(RoleInfo& r)
{
    if (!r.HasData()) return;

    const long long lv = Level0(r);
    r.data.Set(U("等级"), LuaValue::Num(lv + 1));
    r.data.Set(U("根骨"), LuaValue::Num(r.DataNum("根骨") + 1));
    r.data.Set(U("灵性"), LuaValue::Num(r.DataNum("灵性") + 1));
    r.data.Set(U("力量"), LuaValue::Num(r.DataNum("力量") + 1));
    r.data.Set(U("敏捷"), LuaValue::Num(r.DataNum("敏捷") + 1));
    r.data.Set(U("潜力"), LuaValue::Num(r.DataNum("潜力") + 4));
    r.data.Set(U("最大经验"), LuaValue::Num(RoleExpNeed(Reincarn(r), lv + 1)));

    RoleRecalcStats(r, true);
}

// 按钮用：升 1 级（到等级上限就拒绝）
bool RoleAddLevelOnce(RoleInfo& r, std::string* err)
{
    if (!r.HasData()) { if (err) *err = "角色数据为空"; return false; }

    const long long lv = Level0(r);
    if (lv >= RoleLevelCap(Reincarn(r)))
    {
        if (err) *err = "已到等级上限";
        return false;
    }
    RoleAddLevel(r);
    return true;
}

// lua 接口:转生处理 —— 条件/结果都按 lua；装备/任务/称谓/技能这些依赖系统未接入，跳过
bool RoleReincarn(RoleInfo& r, std::string* err)
{
    if (!r.HasData()) { if (err) *err = "角色数据为空"; return false; }

    static const long long kNeed[3] = { 102, 122, 142 };   // _转生等级需求[转生+1]
    static const long long kNewLv[3] = { 15, 15, 60 };      // 转生dj = {15,15,60}

    const long long t = Reincarn(r);
    if (t >= 3) { if (err) *err = "最高3转"; return false; }

    const long long lv = Level0(r);
    if (lv < kNeed[t])
    {
        char buf[80];
        snprintf(buf, sizeof(buf), "转生需 %lld 级（当前 %lld）", kNeed[t], lv);
        if (err) *err = buf;
        return false;
    }

    const long long nt = t + 1;
    r.data.Set(U("转生"), LuaValue::Num(nt));
    r.data.Set(U("等级"), LuaValue::Num(kNewLv[t]));
    r.data.Set(U("经验"), LuaValue::Num(0));

    // lua 角色_人物洗点：四维=等级、潜力=等级*4 + 转生*60，然后刷新属性
    const long long nlv = kNewLv[t];
    r.data.Set(U("根骨"), LuaValue::Num(nlv));
    r.data.Set(U("灵性"), LuaValue::Num(nlv));
    r.data.Set(U("力量"), LuaValue::Num(nlv));
    r.data.Set(U("敏捷"), LuaValue::Num(nlv));
    r.data.Set(U("潜力"), LuaValue::Num(nlv * 4 + nt * 60));
    r.data.Set(U("最大经验"), LuaValue::Num(RoleExpNeed(nt, nlv)));

    // 转生按 lua 语义必须先卸装备 → 属性按裸装重算（forceBase），否则会把 102 级的血量留下来
    RoleRecalcStats(r, true, true);
    return true;
}

// lua 接口:添加经验
bool RoleAddExp(RoleInfo& r, long long n){
    if (!r.HasData()) return false;

    long long lv  = Level0(r);
    const int cap = RoleLevelCap(Reincarn(r));
    if (lv >= cap)
    {
        // lua 取等级上限 会把越界经验夹到 最大经验 - 1
        long long mx = r.DataNum("最大经验");
        if (mx > 0 && r.DataNum("经验") > mx)
            r.data.Set(U("经验"), LuaValue::Num(mx - 1));
        return false;
    }

    long long exp = r.DataNum("经验") + n;
    r.data.Set(U("经验"), LuaValue::Num(exp));

    long long maxExp = r.DataNum("最大经验");
    if (maxExp <= 0) maxExp = RoleExpNeed(Reincarn(r), lv);

    while (exp >= maxExp && lv < cap)
    {
        exp -= maxExp;
        r.data.Set(U("经验"), LuaValue::Num(exp));
        RoleAddLevel(r);

        lv     = Level0(r);
        maxExp = r.DataNum("最大经验");
        if (maxExp <= 0) maxExp = RoleExpNeed(Reincarn(r), lv);
    }
    return true;
}

// lua 角色_星梦石洗点(属性)
bool RoleReduceAttribute(RoleInfo& r, const std::string& attr, std::string* err)
{
    if (!r.HasData()) { if (err) *err = "角色数据为空"; return false; }
    static const char* kKeys[4] = { "根骨", "灵性", "力量", "敏捷" };
    bool valid = false;
    for (const char* k : kKeys) if (attr == k) { valid = true; break; }
    if (!valid) { if (err) *err = "未知属性"; return false; }

    const long long lv  = r.DataNum("等级");
    const long long cur = r.DataNum(attr.c_str());
    if (cur <= lv + 5) { if (err) *err = "你没有可扣的属性点了"; return false; }

    // lua: self[属性] = self[属性] - 5; self.潜力 = self.潜力 + 5000000
    r.data.Set(U(attr.c_str()), LuaValue::Num(cur - 5));
    r.data.Set(U("潜力"), LuaValue::Num(r.DataNum("潜力") + 5000000));
    RoleRecalcStats(r, false);
    return true;
}

// lua 接口:人物洗点
bool RoleResetAllAttributes(RoleInfo& r, std::string* err)
{
    if (!r.HasData()) { if (err) *err = "角色数据为空"; return false; }
    const long long lv = r.DataNum("等级");
    const long long nt = r.DataNum("转生");
    r.data.Set(U("根骨"), LuaValue::Num(lv));
    r.data.Set(U("灵性"), LuaValue::Num(lv));
    r.data.Set(U("力量"), LuaValue::Num(lv));
    r.data.Set(U("敏捷"), LuaValue::Num(lv));
    r.data.Set(U("潜力"), LuaValue::Num(lv * 4 + nt * 60));
    RoleRecalcStats(r, true, true);
    return true;
}

// 加点落库
bool RoleSaveAllocatedPoints(RoleInfo& r, const int add[4], std::string* err)
{
    if (!r.HasData()) { if (err) *err = "角色数据为空"; return false; }

    const int total = add[0] + add[1] + add[2] + add[3];
    if (total <= 0) { if (err) *err = "没有可保存的加点"; return false; }

    const long long pot = r.DataNum("潜力");
    if (total > pot) { if (err) *err = "潜力不足"; return false; }

    static const char* kKeys[4] = { "根骨", "灵性", "力量", "敏捷" };
    for (int i = 0; i < 4; ++i)
    {
        if (add[i] <= 0) continue;
        r.data.Set(U(kKeys[i]), LuaValue::Num(r.DataNum(kKeys[i]) + add[i]));
    }
    r.data.Set(U("潜力"), LuaValue::Num(pot - total));
    RoleRecalcStats(r, false);

    if (!SaveRoleData(r.DBNum("id"), r.data))
    {
        if (err) *err = GetDatabaseError();
        return false;
    }
    return true;
}

// 经验/等级落库（按钮 +经验 这类临时入口用；正式存档走 lua 全量覆盖语义）
bool RoleSaveData(RoleInfo& r, std::string* err)
{
    if (!r.HasData()) { if (err) *err = "角色数据为空"; return false; }

    if (!SaveRoleData(r.DBNum("id"), r.data))
    {
        if (err) *err = GetDatabaseError();
        return false;
    }
    SaveRoleField(r.DBNum("id"), U("等级"), (int64_t)Level0(r));
    return true;
}
