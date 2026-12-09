#include "core/TaskBuff.hpp"

#include "core/LuaValue.hpp"
#include "core/QuestStore.hpp"
#include "utils.hpp"

#include <ctime>

namespace
{

// lua\scripts-Server配置\task\buff\*.lua 逐个对齐（2026-11 批 1）
const TaskBuff::Def kDefs[] = {
    // 名称          经验× 禁暗雷 全满  回血池     回蓝池     时  分  上限 样式
    { "双倍时间",       2,  false, false, 0,          0,          1,  0,  660, 1, nullptr },
    { "五倍时间",       5,  false, false, 0,          0,          1,  0,  1,   1, nullptr },
    { "祝福券",         3,  false, false, 0,          0,          1,  0,  24,  1, nullptr },   // 三倍时间，上限 24 小时
    { "摄妖香",         0,  true,  false, 0,          0,          1,  0,  0,   1, nullptr },   // 任务触发暗雷 → false
    { "夺命香",         0,  false, false, 0,          0,          1,  0,  0,   1, nullptr },   // 野外强制 PK（单机只留计时）
    { "六脉化神丸",     0,  false, false, 5000000,    5000000,    48, 0,  0,   2, nullptr },
    { "玉枢返虚丸",     0,  false, false, 10000000,   10000000,   72, 0,  0,   2, nullptr },
    { "疏筋理气丸",     0,  false, false, 1000000,    1000000,    24, 0,  0,   2, nullptr },
    { "vip特权100",     0,  false, true,  0,          0,          0,  0,  0,   3, "#Yvip特权#r#Y战斗结束恢复自己和召唤兽的气血和魔法" },
    { "变身卡",         0,  false, false, 0,          0,          10, 0,  0,   1, nullptr },   // 36000 秒，外形待接
    { "移魂换魄简",     0,  false, false, 0,          0,          0,  30, 0,   1, nullptr },   // 30 分钟，固定外形 2064（待接）
    { "驯养召唤兽",     0,  false, false, 0,          0,          0,  0,  0,   1, nullptr },   // 待召唤兽系统
    { "驯养坐骑",       0,  false, false, 0,          0,          0,  0,  0,   1, nullptr },   // 待坐骑系统
};

// lua NPC菜单 → 添加任务(玩家, 小时)
struct GrantRule { const char* script; const char* flag; const char* quest; int hours; };
const GrantRule kRules[] = {
    // 长安 一品侍卫：1|领取一小时  2|领取两小时  3|领取四小时
    { "npc/长安/一品侍卫.lua",   "1", "双倍时间", 1 },
    { "npc/长安/一品侍卫.lua",   "2", "双倍时间", 2 },
    { "npc/长安/一品侍卫.lua",   "3", "双倍时间", 4 },
    // 宝象国 一品侍卫：1|领取一小时（每天 1 小时）
    { "npc/宝象国/一品侍卫.lua", "1", "五倍时间", 1 },
};

const LuaValue* Field(const LuaValue& data, const char* key)
{
    if (data.type != LuaValue::Type::Table || !data.tab) return nullptr;
    auto it = data.tab->find(std::string(key));
    return it == data.tab->end() ? nullptr : &it->second;
}

long long NumOf(const LuaValue& data, const char* key, long long def = 0)
{
    const LuaValue* v = Field(data, key);
    return (v && v->type == LuaValue::Type::Number) ? v->num : def;
}

bool BoolOf(const LuaValue& data, const char* key)
{
    const LuaValue* v = Field(data, key);
    return (v && v->type == LuaValue::Type::Bool) ? v->b : false;
}

long long Now() { return (long long)std::time(nullptr); }

// lua 对象:添加任务('摄妖香') → 任务_添加：先确认库里已有这条任务行，再写 数据
//   道具入口（背包右键）以前没走 QuestStore::AddQuest，GrantHours 直接
//   UPDATE「任务」表的 数据 列；行不存在时 UPDATE 影响 0 行但 SQLite 仍返回成功，
//   于是「提示用了摄妖香 / 日志写计时 60 分钟」，回读却是 0 分钟，
//   WildDisabled 恒为 false → 野外照常遇敌。这里按 lua 补「建行」这一步。
bool EnsureQuestRow(long long roleId, const std::string& name, std::string* err)
{
    if (roleId <= 0) return false;
    if (QuestStore::HasQuest(roleId, name)) return true;

    std::string e;
    const int added = QuestStore::AddQuest(roleId, name, &e, 1);
    if (added > 0 || QuestStore::HasQuest(roleId, name))
    {
        Log("[BUFF] 任务行缺失 → 按 lua 对象:添加任务 建行 %s\n", name.c_str());
        return true;
    }
    if (err) *err = e.empty() ? ("任务行不存在且无法建行：" + name) : e;
    Log("[BUFF] 任务行缺失且建行失败 %s：%s\n", name.c_str(), err ? err->c_str() : e.c_str());
    return false;
}

// 读一条 buff 的剩余秒数（不区分是否池类）
long long RemainOf(long long roleId, const std::string& name)
{
    LuaValue data;
    if (!QuestStore::ReadData(roleId, name, &data)) return 0;
    if (BoolOf(data, "冻结")) return NumOf(data, "剩余时间") > 0 ? NumOf(data, "剩余时间") : 0;
    const long long expire = NumOf(data, "时间");
    if (expire <= 0) return 0;
    const long long left = expire - Now();
    return left > 0 ? left : 0;
}

}   // namespace

namespace TaskBuff
{

const Def* Find(const std::string& name)
{
    // lua 物品脚本写的是「祝福劵」，表里是「祝福券」；两种写法都认
    std::string key = name;
    if (key == "祝福劵") key = "祝福券";
    for (const auto& d : kDefs)
        if (key == d.name) return &d;
    return nullptr;
}

const Def* All(int* count)
{
    if (count) *count = (int)(sizeof(kDefs) / sizeof(kDefs[0]));
    return kDefs;
}

int HoursOf(const std::string& npcScript, const std::string& flag)
{
    for (const auto& r : kRules)
        if (npcScript == r.script && flag == r.flag) return r.hours;
    return 0;
}

long long Remaining(long long roleId, const std::string& name)
{
    if (roleId <= 0 || name.empty()) return 0;
    const Def* def = Find(name);
    if (def && def->hours <= 0 && def->minutes <= 0 && def->hpPool <= 0 && !def->fullHeal) {
        // 不限期 buff（vip / 驯养）：有这条任务就算“在”，返回 1 表示有效
        LuaValue data;
        if (!QuestStore::ReadData(roleId, name, &data)) return 0;
        return 1;
    }
    return RemainOf(roleId, name);
}

bool GrantHours(long long roleId, const std::string& name, int hours, std::string* err)
{
    const Def* def = Find(name);
    if (!def || hours <= 0) return false;
    if (!EnsureQuestRow(roleId, name, err)) return false;

    LuaValue data;
    QuestStore::ReadData(roleId, name, &data);
    if (data.type != LuaValue::Type::Table || !data.tab) data = LuaValue::Tab();

    const long long now = Now();
    const bool frozen = BoolOf(data, "冻结");
    const long long expire = NumOf(data, "时间");
    if (frozen)
    {
        if (err) *err = "时间处于冻结状态，无法叠加";
        Log("[BUFF] %s 处于冻结状态，拒绝叠加时长\n", name.c_str());
        return false;
    }

    // lua 增加时长：self.时间 = os.time() + 时间*3600 + 剩余时间
    const long long left = expire > now ? expire - now : 0;
    const long long add = (long long)hours * 3600;
    if (def->maxHours > 0 && left + add > (long long)def->maxHours * 3600)
    {
        if (err) *err = "超出可领取上限";
        Log("[BUFF] %s 超出上限（已剩 %lld 秒，本次 %d 小时，上限 %d 小时）\n",
            name.c_str(), left, hours, def->maxHours);
        return false;
    }

    data.Set("时间", LuaValue::Num(now + add + left));
    data.Set("冻结", LuaValue::Bool(false));
    // 池类道具：领取时把池补满（lua 添加时间 里重置 HP/MP）
    if (def->hpPool > 0) data.Set("HP", LuaValue::Num(def->hpPool));
    if (def->mpPool > 0) data.Set("MP", LuaValue::Num(def->mpPool));
    if (!QuestStore::WriteData(roleId, name, data))
    {
        if (err) *err = "写入任务数据失败";
        return false;
    }
    Log("[BUFF] %s 计时 +%d 小时 → 剩余 %lld 分钟\n", name.c_str(), hours,
        (now + add + left - now) / 60);
    return true;
}

bool GrantDefault(long long roleId, const std::string& name, std::string* err)
{
    const Def* def = Find(name);
    if (!def) return false;
    const std::string key = def->name;   // 别名（祝福劵）统一落到规范任务名，倍率读取才能命中
    if (def->hours > 0) return GrantHours(roleId, key, def->hours, err);
    if (!EnsureQuestRow(roleId, key, err)) return false;

    LuaValue data;
    QuestStore::ReadData(roleId, key, &data);
    if (data.type != LuaValue::Type::Table || !data.tab) data = LuaValue::Tab();

    if (def->minutes > 0)   // 不足一小时的（移魂换魄简 30 分钟）
    {
        const long long now = Now();
        const long long expire = NumOf(data, "时间");
        const long long left = expire > now ? expire - now : 0;
        data.Set("时间", LuaValue::Num(now + (long long)def->minutes * 60 + left));
        data.Set("冻结", LuaValue::Bool(false));
    }
    if (def->hpPool > 0) data.Set("HP", LuaValue::Num(def->hpPool));
    if (def->mpPool > 0) data.Set("MP", LuaValue::Num(def->mpPool));
    if (!QuestStore::WriteData(roleId, key, data))
    {
        if (err) *err = "写入任务数据失败";
        return false;
    }
    Log("[BUFF] %s 已挂上（%d 时 %d 分）\n", key.c_str(), def->hours, def->minutes);
    return true;
}

bool Clear(long long roleId, const std::string& name, std::string* err)
{
    const Def* def = Find(name);
    if (!def) { if (err) *err = "没有该 buff"; return false; }
    if (!QuestStore::DeleteQuest(roleId, def->name))
    {
        if (err) *err = "删除 buff 失败";
        return false;
    }
    return true;
}

int ExpMultiplier(long long roleId)
{
    if (roleId <= 0) return 1;
    int mul = 1;
    int n = 0;
    const Def* all = All(&n);
    for (int i = 0; i < n; ++i)
    {
        if (all[i].expMul <= 0) continue;
        if (RemainOf(roleId, all[i].name) > 0 && all[i].expMul > mul)
            mul = all[i].expMul;
    }
    return mul;
}

bool WildDisabled(long long roleId)
{
    if (roleId <= 0) return false;
    // lua 摄妖香:任务触发暗雷 → return false（本图不遇暗雷）
    return RemainOf(roleId, "摄妖香") > 0;
}

HealResult OnBattleEnd(long long roleId, long long needHp, long long needMp)
{
    HealResult r;
    if (roleId <= 0) return r;
    int n = 0;
    const Def* all = All(&n);
    // 多个池同时存在时，按「剩余缺口」依次补，不能每个池都把整个缺口补一遍
    long long remHp = needHp > 0 ? needHp : 0;
    long long remMp = needMp > 0 ? needMp : 0;
    for (int i = 0; i < n; ++i)
    {
        if (all[i].fullHeal)
        {
            // lua vip特权100:玩家战斗结束 → 血蓝直接满
            LuaValue d;
            if (QuestStore::ReadData(roleId, all[i].name, &d))
            {
                r.fullHeal = true;
                Log("[BUFF] %s 战斗结束：气血/魔法回满\n", all[i].name);
            }
            continue;
        }
        if (all[i].hpPool <= 0 && all[i].mpPool <= 0) continue;

        LuaValue d;
        if (!QuestStore::ReadData(roleId, all[i].name, &d)) continue;
        // 到期判断（lua 任务更新里 时间到就删）
        const long long expire = NumOf(d, "时间");
        if (expire > 0 && expire <= Now()) continue;

        long long hp = NumOf(d, "HP");
        long long mp = NumOf(d, "MP");
        if (hp <= 0 && mp <= 0) continue;

        // lua: xhp = 最大-当前; if self.HP < xhp then xhp = self.HP end; self.HP = self.HP - xhp
        long long usedHp = 0, usedMp = 0;
        if (remHp > 0 && hp > 0) usedHp = (remHp < hp) ? remHp : hp;
        if (remMp > 0 && mp > 0) usedMp = (remMp < mp) ? remMp : mp;
        remHp -= usedHp;
        remMp -= usedMp;

        if (usedHp > 0) d.Set("HP", LuaValue::Num(hp - usedHp));
        if (usedMp > 0) d.Set("MP", LuaValue::Num(mp - usedMp));
        if (usedHp > 0 || usedMp > 0)
        {
            QuestStore::WriteData(roleId, all[i].name, d);
            r.hp += usedHp;
            r.mp += usedMp;
            Log("[BUFF] %s 战斗结束回血蓝 +%lld/+%lld，池剩 HP=%lld MP=%lld\n", all[i].name,
                usedHp, usedMp, hp - usedHp, mp - usedMp);
        }
        // 池空了就删（lua: HP<=0 and MP<=0 → self:删除()）
        if (hp - usedHp <= 0 && mp - usedMp <= 0)
        {
            QuestStore::DeleteQuest(roleId, all[i].name);
            Log("[BUFF] %s 池已耗尽，按 lua 任务更新 删除\n", all[i].name);
        }
    }
    return r;
}

void PoolLeft(long long roleId, const std::string& name, long long* hp, long long* mp)
{
    if (hp) *hp = 0;
    if (mp) *mp = 0;
    LuaValue d;
    if (!QuestStore::ReadData(roleId, name, &d)) return;
    if (hp) *hp = NumOf(d, "HP");
    if (mp) *mp = NumOf(d, "MP");
}

bool Freeze(long long roleId, const std::string& name)
{
    LuaValue data;
    if (!QuestStore::ReadData(roleId, name, &data)) return false;
    const long long left = RemainOf(roleId, name);
    if (left <= 0) return false;
    data.Set("冻结", LuaValue::Bool(true));
    data.Set("剩余时间", LuaValue::Num(left));
    return QuestStore::WriteData(roleId, name, data);
}

bool Unfreeze(long long roleId, const std::string& name)
{
    LuaValue data;
    if (!QuestStore::ReadData(roleId, name, &data)) return false;
    if (!BoolOf(data, "冻结")) return false;
    const long long left = NumOf(data, "剩余时间");
    data.Set("冻结", LuaValue::Bool(false));
    data.Set("时间", LuaValue::Num(Now() + (left > 0 ? left : 0)));
    data.Set("剩余时间", LuaValue::Num(0));
    return QuestStore::WriteData(roleId, name, data);
}

int TickExpire(long long roleId)
{
    if (roleId <= 0) return 0;
    int removed = 0;
    int n = 0;
    const Def* all = All(&n);
    for (int i = 0; i < n; ++i)
    {
        LuaValue data;
        if (!QuestStore::ReadData(roleId, all[i].name, &data)) continue;   // 没这条任务
        if (BoolOf(data, "冻结")) continue;
        const long long expire = NumOf(data, "时间");
        // lua 任务更新：if self.时间 <= sec then self:删除()
        if (expire > 0 && expire <= Now())
        {
            if (QuestStore::DeleteQuest(roleId, all[i].name))
            {
                ++removed;
                Log("[BUFF] %s 到期，按 lua 任务:任务更新 自动删除\n", all[i].name);
            }
        }
    }
    return removed;
}

std::string DetailText(long long roleId, const std::string& name)
{
    const Def* def = Find(name);
    if (!def) return "无详情";
    const long long left = Remaining(roleId, name);
    const int mins = (int)(left / 60);

    // 双倍 / 五倍 保留 lua 原文案（有“冻结”分支）
    if (name == "双倍时间" || name == "五倍时间")
    {
        LuaValue data;
        QuestStore::ReadData(roleId, name, &data);
        char buf[256];
        if (BoolOf(data, "冻结"))
            snprintf(buf, sizeof buf, "你的冻结了#R%d#W分钟%s", mins, name.c_str());
        else
            snprintf(buf, sizeof buf, "你的%s还可持续#R%d#W分钟", name.c_str(), mins);
        return std::string(buf);
    }
    char buf[512];
    switch (def->detailStyle)
    {
    case 2:
    {
        long long hp = 0, mp = 0;
        PoolLeft(roleId, name, &hp, &mp);
        snprintf(buf, sizeof buf, "#Y剩余时间 #G%d分钟#r#Y剩余HP#G%lld#r#Y剩余MP#G%lld", mins,
                 hp < 0 ? 0 : hp, mp < 0 ? 0 : mp);
        return std::string(buf);
    }
    case 3:
        return def->fixedText ? def->fixedText : "无详情";
    case 1:
    default:
        snprintf(buf, sizeof buf, "#Y剩余时间 #G%d分钟", mins);
        return std::string(buf);
    }
}

}   // namespace TaskBuff
