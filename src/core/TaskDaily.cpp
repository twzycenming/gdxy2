#include "core/TaskDaily.hpp"

#include "core/DatabaseInit.hpp"
#include "core/QuestStore.hpp"
#include "utils.hpp"

#include <cmath>
#include <cstdlib>

namespace
{

// 六条日常打怪任务的奖励公式（严格照 lua 掉落包）
const TaskDaily::Def kDefs[] = {
    // 抓鬼任务：银子 2000，经验 (10000 + 等级*500) * (1 + 次数*0.12)，活力 5，队长 三界符
    { "scripts/task/日常/日常_抓鬼任务.lua", "日常_抓鬼任务", "抓鬼次数", 10, 10000, 500, 0.12, 2000, 0.0, 0, 0, 5,
      "三界符", 0, 0, 0, 0, "引导_抓鬼任务" },

    // 鬼王任务：银子 1000*(1+次数*0.12)，经验 (16000 + 等级*700)*(1+次数*0.14)，
    //           活力 10，队长 鬼狱灵反符；lua 用 `等级>=142 或 <=90`（判断等级是否高于(142)
    //           or 判断等级是否低于(90)）→ 只在召唤兽经验分支，区间是 91..141
    //           次数上限 7（lua 日常_鬼王任务.lua 生成怪物：>7 回 1）
    { "scripts/task/日常/日常_鬼王任务.lua", "日常_鬼王任务", "鬼王次数", 7, 16000, 700, 0.14, 1000, 0.12, 0, 0, 10,
      "鬼狱灵反符", 141, 91, 0, 0, "引导_鬼王任务" },

    // 天庭任务：银子 2000*(1+次数*0.22)，经验 (13000 + 等级*600)*(1+次数*0.13)，
    //           活力 15；lua `判断等级是否高于(142)` = 等级>=142 只给召唤兽经验（1.0 倍）
    { "scripts/task/日常/日常_天庭任务.lua", "日常_天庭任务", "天庭次数", 10, 13000, 600, 0.13, 2000, 0.22, 0, 0, 15,
      "", 141, 0, 0, 0, "引导_天庭任务" },

    // 修罗任务：银子 3000*(1+次数*0.12)，经验 (50000 + 等级*1500)*(1+次数*0.072)，
    //           活力 15，队长 灵兽天行符；次数上限 7（lua 日常_修罗任务.lua：>7 回 1）
    { "scripts/task/日常/日常_修罗任务.lua", "日常_修罗任务", "修罗次数", 7, 50000, 1500, 0.072, 3000, 0.12, 0, 0, 15,
      "灵兽天行符", 0, 0, 0, 0, "引导_修罗任务" },

    // 降魔任务：银子 1500*(1+次数*0.12)，经验 (25000 + 等级*1000)*(1+次数*0.072)，
    //           队长 宝象遁行符；lua 的条件是 `判断等级是否高于(142) and 判断等级是否低于(90)`
    //           —— 恒假（>=142 且 <=90 不可能），所以没有「只给召唤兽经验」分支，恒发人物经验
    { "scripts/task/日常/日常_降魔任务.lua", "日常_降魔任务", "降魔次数", 10, 25000, 1000, 0.072, 1500, 0.12, 0, 0, 0,
      "宝象遁行符", 0, 0, 0, 0, "" },

    // 帮派任务：银子 = 等级*120 + 次数*2000，
    //           经验 = floor((等级*1000 + 10000) * (1 + 次数/10) * 2)，
    //           活动次数 > 30 → 经验减半、银子归零
    { "scripts/task/日常/日常_帮派任务.lua", "日常_帮派任务", "帮派次数", 10, 10000, 1000, 0.0, 0, 0.0, 120, 2000, 0,
      "", 0, 0, 1, 1, "" },
};

long long LevelOf(const RoleInfo& role)
{
    // 本工程角色等级权威值在「角色数据表」的 等级（row 里没有这一列），
    // 旧存档/其它入口可能只写 row，所以两级兜底
    long long lv = role.DataNumDefault("等级", 0);
    if (lv <= 0) lv = role.DBNum("等级");
    return lv > 0 ? lv : 1;
}

}   // namespace

namespace TaskDaily
{

const Def* All(int* outN)
{
    if (outN) *outN = (int)(sizeof(kDefs) / sizeof(kDefs[0]));
    return kDefs;
}

const Def* Find(const std::string& quest)
{
    int n = 0;
    const Def* all = All(&n);
    for (int i = 0; i < n; ++i)
        if (quest == all[i].quest) return &all[i];
    return nullptr;
}

const Def* FindByScript(const std::string& scriptPath)
{
    int n = 0;
    const Def* all = All(&n);
    for (int i = 0; i < n; ++i)
        if (scriptPath == all[i].script) return &all[i];
    return nullptr;
}

int Counter(const RoleInfo& role, const Def& d)
{
    // lua 存档口径：对象\角色\数据.lua:179 `self.其它 = MYF.容错表(self.其它)`
    //   → 次数在 数据.其它.<xx>次数，缺键由容错表 __index 返回 0
    const std::string key = U(d.counterKey);
    if (role.HasData() && role.data.Has("其它"))
    {
        const LuaValue& o = role.data["其它"];
        if (o.type == LuaValue::Type::Table && o.Has(key))
            return (int)o[key].AsNum();
    }
    // 旧存档兼容：本工程早期把键直接写在 数据 根上，读到就用它（写回时会挪进 其它）
    const long long v = role.DataNumDefault(d.counterKey, 0);
    return (int)(v > 0 ? v : 0);
}

int Bump(RoleInfo& role, const Def& d)
{
    int n = Counter(role, d) + 1;
    if (n > d.counterMax || n < 1) n = 1;      // lua: if 次数 > 上限 then 次数 = 1
    if (role.data.type == LuaValue::Type::Nil) role.data = LuaValue::Tab();
    if (!role.data.Has("其它")) role.data.Set("其它", LuaValue::Tab());
    LuaValue& other = role.data["其它"];
    if (other.type != LuaValue::Type::Table) other = LuaValue::Tab();
    other.Set(U(d.counterKey), LuaValue::Num(n));
    return n;
}

Reward Calc(const RoleInfo& role, const Def& d, bool isCaptain)
{
    Reward r;
    const long long lv = LevelOf(role);
    r.count = Counter(role, d);

    // 先按 lua 掉落包把「经验」算出来：等级区间只决定「给不给人物」，
    //   区间外 lua 是 `添加参战召唤兽经验(经验) 后 return`（日常_天庭任务.lua:156、
    //   日常_鬼王任务.lua:183），召唤兽照样拿这份经验，所以这里不能提前清 0。
    if (d.expMode == 1)
    {
        // 帮派公式
        const double e = (double)(lv * 1000 + 10000) * (1.0 + (double)r.count / 10.0) * 2.0;
        r.exp = (long long)std::floor(e);
        r.silver = (int)(lv * d.silverLv + (long long)r.count * d.silverPerCount);
        // 活动限制次数 > 30：经验减半、银子归零（本项目按轮次近似：次数上限 10，这里保留判断位）
        if (d.overflowHalf > 0)
        {
            const long long used = role.DataNumDefault(U("帮派任务活动次数").c_str(), 0);
            if (used > 30)
            {
                r.exp /= 2;
                r.silver = 0;
            }
        }
    }
    else
    {
        const double e = ((double)d.expFlat + (double)lv * d.expLv) * (1.0 + (double)r.count * d.expK);
        r.exp = (long long)std::floor(e);
        r.silver = (int)std::floor((double)d.silverFlat * (1.0 + (double)r.count * d.silverK));
    }

    // 等级区间外：lua 只 添加参战召唤兽经验(经验) 后 return —— 不给人物经验/银子/活力/队长符
    if ((d.levelHigh > 0 && lv > d.levelHigh) || (d.levelLow > 0 && lv < d.levelLow))
    {
        r.noRoleExp = true;
        char buf[160];
        if (d.levelHigh > 0 && d.levelLow > 0)
            snprintf(buf, sizeof buf, "该任务适合 %d-%d 级玩家，本次只给召唤兽经验。",
                     d.levelLow, d.levelHigh);
        else
            snprintf(buf, sizeof buf, "该任务适合 %d 级以下玩家，本次只给召唤兽经验。", d.levelHigh);
        r.note = buf;
        r.silver = 0;
        r.huoli = 0;
        r.item.clear();
        return r;
    }

    r.huoli = d.huoli;
    if (isCaptain && d.captainItem && *d.captainItem) r.item = d.captainItem;
    return r;
}

bool Save(const RoleInfo& role, long long roleId)
{
    if (roleId <= 0) return false;
    return SaveRoleData(roleId, role.data);
}

}   // namespace TaskDaily
