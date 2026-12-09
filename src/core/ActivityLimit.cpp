// 活动限制次数实现：由 main.cpp 的两个 lambda 原样搬出（B3 拆分）
// 红线：
//   1) 日期格式、key 拼接方式、落库时机、日志文本全部未改；
//   2) 先 Set 计数再 Set 日期，顺序与原来一致（中间不落库）；
//   3) 跨日重置返回 0，而不是先返回旧值 —— 与原来一致。
//   4) 单机没有服务端 0 点定时器 → ActivityMidnightTick 由登录 + 主循环补，
//      存储仍在角色 数据 blob（不写 daily.txt）。

#include "core/ActivityLimit.hpp"

#include <time.h>

#include <string>
#include <vector>

#include "core/DatabaseInit.hpp"   // RoleInfo / U() / LuaValue
#include "core/RoleGrowth.hpp"     // RoleSaveData
#include "utils.hpp"               // Log

// ---- 活动限制次数（对应 lua `取活动限制次数/增加活动限制次数`）----
// 存角色 blob：`活动次数_<key>` + `活动次数日期_<key>`（YYYYMMDD），跨日自动清零。
int ActivityUsed(RoleInfo& role, const std::string& key)
{
    std::time_t tt = std::time(nullptr);
    std::tm* lt = std::localtime(&tt);
    const long long today = (long long)(lt->tm_year + 1900) * 10000
                          + (long long)(lt->tm_mon + 1) * 100 + lt->tm_mday;
    const std::string dateKey = std::string("活动次数日期_") + key;
    const std::string cntKey  = std::string("活动次数_") + key;
    if (role.DataNumDefault(dateKey.c_str(), 0) != today)
    {
        role.data.Set(U(cntKey.c_str()), LuaValue::Num(0));
        role.data.Set(U(dateKey.c_str()), LuaValue::Num(today));
        std::string aerr;
        RoleSaveData(role, &aerr);
        Log("[ACTLIMIT] %s 跨日重置（%lld）\n", key.c_str(), today);
        return 0;
    }
    return (int)role.DataNumDefault(cntKey.c_str(), 0);
}

int ActivityBump(RoleInfo& role, const std::string& key)
{
    const int n = ActivityUsed(role, key) + 1;
    role.data.Set(U((std::string("活动次数_") + key).c_str()), LuaValue::Num(n));
    std::string berr;
    RoleSaveData(role, &berr);
    Log("[ACTLIMIT] %s 次数 %d\n", key.c_str(), n);
    return n;
}

// 每日 0 点刷新：lua 世界.lua:224 到点 `__活动限制 = {}`，
//   单机没有“服务端定时器”，只能由主循环 periodically 调这里。
//   存储口径不变：仍全部写在 角色.数据（blob）里，不另开 daily.txt。
void ActivityMidnightTick(RoleInfo& role)
{
    std::time_t tt = std::time(nullptr);
    std::tm* lt = std::localtime(&tt);
    const long long today = (long long)(lt->tm_year + 1900) * 10000
                          + (long long)(lt->tm_mon + 1) * 100 + lt->tm_mday;

    if (role.data.type != LuaValue::Type::Table || !role.data.tab) return;
    if (role.DataNumDefault("活动次数_刷新日", 0) == today) return;   // 今天已经刷过

    const std::string cntPre  = U("活动次数_");        // 「活动次数_」本身不是前缀于「活动次数日期_」，但顺序仍先判日期
    const std::string datePre = U("活动次数日期_");
    const std::string markKey = U("活动次数_刷新日");
    int cleared = 0;

    // ① 先按【原来的日期】判定哪些计数要清（顺序很重要：先判定，再改日期键）
    std::vector<std::string> stale;
    for (auto& kv : role.data.AsTable())
    {
        const std::string& k = kv.first;
        if (k == markKey) continue;
        if (k.size() < cntPre.size() || k.compare(0, cntPre.size(), cntPre) != 0) continue;
        const std::string suffix = k.substr(cntPre.size());
        const long long d = role.DataNumDefault((datePre + suffix).c_str(), 0);
        if (d != today)
        {
            if (kv.second.type == LuaValue::Type::Number && kv.second.num != 0) ++cleared;
            stale.push_back(k);
        }
    }
    // ② 日期键统一写成今天（含没有计数键的孤立日期键）
    for (auto& kv : role.data.AsTable())
        if (kv.first.size() >= datePre.size() && kv.first.compare(0, datePre.size(), datePre) == 0)
            kv.second = LuaValue::Num(today);
    // ③ 清零
    for (size_t i = 0; i < stale.size(); ++i)
        role.data.Set(stale[i].c_str(), LuaValue::Num(0));
    role.data.Set(markKey.c_str(), LuaValue::Num(today));

    std::string err;
    RoleSaveData(role, &err);
    Log("[ACTLIMIT] 跨日刷新 %lld：清掉 %d 个活动次数（存 数据 blob）\n", today, cleared);
}
