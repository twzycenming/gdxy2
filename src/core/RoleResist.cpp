#include <vector>
#include "core/GameData.hpp"   // 运行时数据表（.inc 已改为从 data/tables/*.dat 装配）

#include "core/RoleResist.hpp"
#include "core/utils.hpp"

#include "ResistTable.inc"

#include <cmath>
#include <cstdio>

namespace
{
// lua 算法.lua 的 抗性上限 表（只压 封印/昏睡/混乱/遗忘/中毒 五项）
struct ResistCap
{
    double fengYin, hunShui, hunLuan, yiWang, zhongDu;
};

ResistCap CapOf(int raceId)
{
    switch (raceId)
    {
    case 1: return { 140, 140, 140, 140, 100 };   // 人
    case 4: return { 120, 120, 120, 140, 110 };   // 鬼
    default: return { 110, 110, 110, 110, 110 };  // 魔 / 仙
    }
}

void Add(std::map<std::string, double>& m, const char* key, double v)
{
    m[key] += v;
}

// lua 算法.lua 装备抗性计算 的 75 上限表（注意只压装备这一层，天生抗性之后再加）
void CapEquipResist(std::map<std::string, double>& m)
{
    static const char* kCap75[] = {
        "抗风", "抗火", "抗水", "抗雷", "抗鬼火",
        "抗震慑", "抗震慑气血", "抗震慑魔法", "物理吸收",
        "连击率", "致命几率", "反击率", "狂暴几率",
        "命中率", "躲闪率", "反震率", "反震程度",
    };
    for (auto& kv : m)
        for (const char* k : kCap75)
            if (kv.first == k && kv.second > 75.0)
                kv.second = 75.0;
}

// 抗性上限计算：人/鬼/魔仙 对 封印/昏睡/混乱/遗忘/中毒 的压顶
void ApplyRaceCaps(int raceId, std::map<std::string, double>& m)
{
    ResistCap cap = CapOf(raceId);
    struct { const char* key; double cap; } caps[] = {
        { "抗封印", cap.fengYin },
        { "抗昏睡", cap.hunShui },
        { "抗混乱", cap.hunLuan },
        { "抗遗忘", cap.yiWang },
        { "抗中毒", cap.zhongDu },
    };
    for (auto& c : caps)
    {
        auto it = m.find(c.key);
        if (it != m.end() && it->second > c.cap)
            it->second = c.cap;
    }
}

// 读角色 数据 blob 的「装备抗性」表（lua 装备:穿上 累积出来的那层）
// lua: 装备抗性计算() 先 self.抗性[k] += 装备抗性[k]，再压 75 上限
void MergeEquipResist(const RoleInfo& role, std::map<std::string, double>& out)
{
    if (!role.HasData()) return;
    const std::string key = U("装备抗性");
    if (!role.data.Has(key)) return;
    const LuaValue& tab = role.data[key];
    if (tab.type != LuaValue::Type::Table) return;

    std::map<std::string, double> equip;
    for (const auto& kv : tab.AsTable())
    {
        const double v = (double)kv.second.AsNum();
        if (v != 0.0) equip[kv.first] += v;
    }
    CapEquipResist(equip);

    for (const auto& kv : equip)
    {
        out[kv.first] += kv.second;
        Log("[RESIST] 装备抗性 %s=%+.4f\n", kv.first.c_str(), kv.second);
    }
}

std::string FormatValue(const char* name, double v)
{
    bool integer = false;
    for (int g = 0; g < kResistGroupCount; ++g)
        for (int i = 0; i < kResistLibCounts[g]; ++i)
            if (std::string(kResistLibs[g][i].name) == name)
            {
                integer = kResistLibs[g][i].integer;
                break;
            }

    char buf[64];
    if (integer)
        snprintf(buf, sizeof(buf), "%lld", (long long)std::floor(v + 1e-9));
    else
        snprintf(buf, sizeof(buf), "%.2f", v);
    return buf;
}
} // namespace

void RoleComputeResist(int raceId, long long level, std::map<std::string, double>& out)
{
    out.clear();

    // 算法.lua: 天生抗性计算 —— 临时等级 162 封顶
    double lv = (level > 162) ? 162.0 : (double)level;
    if (lv < 0) lv = 0;

    switch (raceId)
    {
    case 1: // 人：四抗 +0.25/级
        Add(out, "抗混乱", lv * 0.25);
        Add(out, "抗封印", lv * 0.25);
        Add(out, "抗昏睡", lv * 0.25);
        Add(out, "抗中毒", lv * 0.25);
        break;

    case 2: // 魔：物理吸收 + 四抗 0.125，四系法抗 0.083，致命/狂暴 +5
        Add(out, "物理吸收", lv * 0.125);
        Add(out, "抗混乱", lv * 0.125);
        Add(out, "抗封印", lv * 0.125);
        Add(out, "抗昏睡", lv * 0.125);
        Add(out, "抗中毒", lv * 0.125);
        Add(out, "抗风", lv * 0.083);
        Add(out, "抗火", lv * 0.083);
        Add(out, "抗水", lv * 0.083);
        Add(out, "抗雷", lv * 0.083);
        Add(out, "致命几率", 5.0);
        Add(out, "狂暴几率", 5.0);
        break;

    case 3: // 仙：四系法抗 0.25/级
        Add(out, "抗风", lv * 0.25);
        Add(out, "抗火", lv * 0.25);
        Add(out, "抗水", lv * 0.25);
        Add(out, "抗雷", lv * 0.25);
        break;

    case 4: // 鬼：躲闪/命中、六抗、抗三尸虫，四系负抗，上善若水 -100/级
        Add(out, "躲闪率", lv * 0.25);
        Add(out, "抗混乱", lv * 0.166);
        Add(out, "抗封印", lv * 0.166);
        Add(out, "抗昏睡", lv * 0.166);
        Add(out, "抗中毒", lv * 0.166);
        Add(out, "抗遗忘", lv * 0.166);
        Add(out, "抗鬼火", lv * 0.166);
        Add(out, "抗三尸虫", lv * 120.0);
        Add(out, "命中率", lv * 0.083);
        Add(out, "抗风", -lv * 0.125);
        Add(out, "抗火", -lv * 0.125);
        Add(out, "抗水", -lv * 0.125);
        Add(out, "抗雷", -lv * 0.125);
        Add(out, "上善若水", -lv * 100.0);
        break;

    default: // 种族不认识：任何抗性都没有（lua 抗性上限 表 __index 会 print 后返回空表）
        break;
    }

    // 抗性上限计算（lua 同样在最后一步压顶）
    ApplyRaceCaps(raceId, out);

    // 0 值项在 lua 窗口里不会显示（角色_打开抗性窗口 只取 ~= 0），这里直接剔掉
    for (auto it = out.begin(); it != out.end(); )
    {
        if (std::fabs(it->second) < 1e-9)
            it = out.erase(it);
        else
            ++it;
    }
}

void RoleComputeResist(const RoleInfo& role, std::map<std::string, double>& out)
{
    int race = (int)role.DataNum("种族");
    if (race <= 0) race = (int)role.DBNum("种族");
    long long level = role.DataHas("等级") ? role.DataNum("等级") : role.DBNum("等级");
    RoleComputeResist(race, level, out);

    // lua 刷新属性 顺序：装备抗性计算 → 天生抗性计算 → 抗性上限计算
    // 这里先算天生 + 上限，再把「装备抗性」那层并进来；装备自身已按 75 压过，
    // 并入后只需对 封印/昏睡/混乱/遗忘/中毒 再压一次种族上限。
    MergeEquipResist(role, out);
    ApplyRaceCaps(race, out);

    // lua 窗口只显示非 0 项
    for (auto it = out.begin(); it != out.end(); )
    {
        if (std::fabs(it->second) < 1e-9)
            it = out.erase(it);
        else
            ++it;
    }
}

std::vector<std::vector<ResistRow>> RoleResistGroupRows(const std::map<std::string, double>& vals)
{
    std::vector<std::vector<ResistRow>> groups(kResistGroupCount);

    for (int g = 0; g < kResistGroupCount; ++g)
    {
        // lua: 每攒够 2 项加一行（末尾剩 1 项也加一行）
        std::vector<ResistRow> pending;
        for (int i = 0; i < kResistLibCounts[g]; ++i)
        {
            const ResistLibItem& item = kResistLibs[g][i];
            auto it = vals.find(item.name);
            if (it == vals.end())
                continue;

            ResistRow row;
            row.name  = item.name;
            row.value = FormatValue(item.name, it->second);
            pending.push_back(row);

            if (pending.size() >= 2)
            {
                groups[g].push_back(pending[0]);
                groups[g].push_back(pending[1]);
                pending.clear();
            }
        }
        if (!pending.empty())
        {
            groups[g].push_back(pending[0]);
            ResistRow empty; empty.name.clear(); empty.value.clear();
            groups[g].push_back(empty);       // 占位，保证四列对齐
        }
    }
    return groups;
}

void RoleLogResist(const char* tag, int raceId, long long level,
                   const std::map<std::string, double>& vals)
{
    std::string line;
    char buf[96];
    for (const auto& kv : vals)
    {
        snprintf(buf, sizeof(buf), "%s=%.4f ", kv.first.c_str(), kv.second);
        line += buf;
    }
    Log("[RESIST] %s 种族=%d 等级=%lld 项数=%d %s\n",
        tag ? tag : "", raceId, level, (int)vals.size(), line.c_str());
}
