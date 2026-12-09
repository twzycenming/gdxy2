// ============================================================================
//  ChildStore.cpp -- 孩子数据层（lua 角色.lua:654-894 / 我的函数.lua:150-190）
// ============================================================================

#include "core/ChildStore.hpp"

#include "DatabaseInit.hpp"
#include "SQLiteDB.h"
#include "core/RoleGrowth.hpp"
#include "core/utils.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace
{

long long NumOf(const LuaValue& t, const char* k)
{
    if (!t.tab) return 0;
    auto it = t.tab->find(k);
    if (it == t.tab->end()) return 0;
    const LuaValue& v = it->second;
    if (v.type != LuaValue::Type::Number) return 0;
    return v.isfloat ? (long long)v.fval : v.num;
}

std::string StrOf(const LuaValue& t, const char* k)
{
    if (!t.tab) return "";
    auto it = t.tab->find(k);
    if (it == t.tab->end()) return "";
    return it->second.str;
}

bool BoolOf(const LuaValue& t, const char* k)
{
    if (!t.tab) return false;
    auto it = t.tab->find(k);
    if (it == t.tab->end()) return false;
    return it->second.type == LuaValue::Type::Bool ? it->second.b : (it->second.num != 0);
}

void SetNum(LuaValue& t, const char* k, long long v)
{
    // 与 lua 存档一致：整数走 Integer（0xcf 等），浮点才走 0xcb
    t.Set(k, LuaValue::Num(v));
}

} // namespace

namespace ChildStore
{

Child CreateInitial(const std::string& roleName)
{
    Child c;
    c.name = roleName + "的宝宝";
    c.sex  = (std::rand() % 100 < 50) ? "男" : "女";   // lua: 随机 <=50 → 女
    c.age = 0;
    c.qizhi = c.wuxing = c.zhili = c.naili = c.neili = 0;
    c.intimacy = c.xiaoxin = c.wenbao = 0;
    c.pilaio = 0;
    c.status = "正常";
    c.talent[0] = "淘气";
    c.talent[1] = "天真";
    c.talent[2] = "好奇";
    c.fighting = false;
    c.trainCount = 0;
    c.rating = 0;
    return c;
}

void LoadAll(const RoleInfo& role, std::vector<Child>& out)
{
    out.clear();
    if (!role.HasData()) return;
    auto it = role.data.tab->find("孩子");
    if (it == role.data.tab->end()) return;
    const LuaValue& arr = it->second;
    if (arr.type != LuaValue::Type::Array || !arr.arr) return;

    for (const LuaValue& v : *arr.arr)
    {
        if (v.type != LuaValue::Type::Table) continue;
        Child c;
        c.name    = StrOf(v, "名称");
        c.sex     = StrOf(v, "性别");
        if (c.sex.empty()) c.sex = "男";
        c.age       = NumOf(v, "年龄");
        c.qizhi     = NumOf(v, "气质");
        c.wuxing    = NumOf(v, "悟性");
        c.zhili     = NumOf(v, "智力");
        c.naili     = NumOf(v, "耐力");
        c.neili     = NumOf(v, "内力");
        c.intimacy  = NumOf(v, "亲密");
        c.xiaoxin   = NumOf(v, "孝心");
        c.wenbao    = NumOf(v, "温饱");
        c.pilaio    = NumOf(v, "疲劳");
        c.status    = StrOf(v, "状态");
        if (c.status.empty()) c.status = "正常";
        c.fighting    = BoolOf(v, "参战");
        c.trainCount  = NumOf(v, "培养次数");
        c.rating      = NumOf(v, "评价");
        c.talent[0].clear(); c.talent[1].clear(); c.talent[2].clear();
        if (v.tab)
        {
            auto ti = v.tab->find("天资");
            if (ti != v.tab->end() && ti->second.arr)
            {
                for (size_t k = 0; k < ti->second.arr->size() && k < 3; ++k)
                    c.talent[k] = (*ti->second.arr)[k].str;
            }
        }
        if (c.name.empty()) c.name = "宝宝";
        RefreshRating(c);
        out.push_back(std::move(c));
    }
}

bool SaveAll(RoleInfo& role, const std::vector<Child>& in, std::string* err)
{
    if (!role.HasData())
    {
        if (err) *err = "角色数据为空";
        return false;
    }

    LuaValue arr = LuaValue::Arr();
    for (const Child& c : in)
    {
        LuaValue t = LuaValue::Tab();
        t.Set("名称", LuaValue::Str(c.name));
        t.Set("性别", LuaValue::Str(c.sex));
        t.Set("年龄", LuaValue::Num(c.age));
        t.Set("气质", LuaValue::Num(c.qizhi));
        t.Set("悟性", LuaValue::Num(c.wuxing));
        t.Set("智力", LuaValue::Num(c.zhili));
        t.Set("耐力", LuaValue::Num(c.naili));
        t.Set("内力", LuaValue::Num(c.neili));
        t.Set("亲密", LuaValue::Num(c.intimacy));
        t.Set("孝心", LuaValue::Num(c.xiaoxin));
        t.Set("温饱", LuaValue::Num(c.wenbao));
        t.Set("疲劳", LuaValue::Num(c.pilaio));
        t.Set("状态", LuaValue::Str(c.status));
        t.Set("天资", LuaValue::StrArr({ c.talent[0], c.talent[1], c.talent[2] }));
        t.Set("参战", LuaValue::Bool(c.fighting));
        t.Set("培养次数", LuaValue::Num(c.trainCount));
        t.Set("评价", LuaValue::Num(c.rating));
        t.Set("装备", LuaValue::Tab());
        arr.Add(std::move(t));
    }
    role.data.Set("孩子", std::move(arr));
    return RoleSaveData(role, err);
}

void RefreshRating(Child& c)
{
    // lua 角色_刷新孩子评价：属性 = {气质,内力,智力,耐力,悟性} 降序
    long long v[5] = { c.qizhi, c.neili, c.zhili, c.naili, c.wuxing };
    std::sort(v, v + 5, [](long long a, long long b) { return a > b; });
    const double w[5] = { 600, 180, 150, 120, 90 };
    double r = 0.0;
    for (int i = 0; i < 5; ++i)
        r += w[i] * std::pow((double)v[i], 0.2);
    r += c.intimacy * 20 + c.xiaoxin * 20;
    c.rating = (long long)std::floor(r);
}

void ToggleFight(std::vector<Child>& list, int index)
{
    if (index < 1 || index > (int)list.size()) return;
    Child& c = list[index - 1];
    if (c.fighting)
    {
        c.fighting = false;
    }
    else
    {
        for (size_t i = 0; i < list.size(); ++i) list[i].fighting = false;
        c.fighting = true;
    }
}

std::string EquipSexLimit(const std::string& name)
{
    static const char* 女[] = {
        "粗布裙","麻裙","轻纱小裙","丝绸长裙","织女彩裙","银簪","玉钗","珍珠头钗","凤钗","织女花环",
        "绣花鞋","云靴","织女彩鞋","木剑","竹剑","青铜剑","越女剑","龙泉剑"
    };
    static const char* 男[] = {
        "粗布衣","麻衣","丝绸外衣","书生服","八卦道袍","布帽","方巾","纶巾","书生巾","天师法冠",
        "马靴","书生履","天师履","翎毛扇","白羽扇","鹅毛扇","鹤毛扇","塵尾扇"
    };
    static const char* 通用[] = {
        "草鞋","布鞋","木筝","宝螺筝","楠木花奔筝","红木山水画筝","骨雕飞天筝","庄子","孟子","论语","道德经","周易"
    };
    for (const char* s : 女) if (name == s) return "女";
    for (const char* s : 男) if (name == s) return "男";
    for (const char* s : 通用) if (name == s) return "通用";
    return "";
}

int EquipPart(const std::string& name)
{
    static const char* 武器[] = {
        "木剑","竹剑","青铜剑","越女剑","龙泉剑","翎毛扇","白羽扇","鹅毛扇","鹤毛扇","塵尾扇",
        "木筝","宝螺筝","楠木花奔筝","红木山水画筝","骨雕飞天筝","庄子","孟子","论语","道德经","周易"
    };
    for (const char* s : 武器) if (name == s) return 1;

    static const char* 帽子[] = {
        "布帽","方巾","纶巾","书生巾","天师法冠","银簪","玉钗","珍珠头钗","凤钗","织女花环"
    };
    for (const char* s : 帽子) if (name == s) return 2;

    static const char* 衣服[] = {
        "粗布衣","麻衣","丝绸外衣","书生服","八卦道袍","粗布裙","麻裙","轻纱小裙","丝绸长裙","织女彩裙"
    };
    for (const char* s : 衣服) if (name == s) return 3;

    static const char* 鞋子[] = {
        "马靴","书生履","天师履","草鞋","布鞋","绣花鞋","云靴","织女彩鞋"
    };
    for (const char* s : 鞋子) if (name == s) return 4;
    return 0;
}

bool IsChildEquip(const std::string& name)
{
    return EquipPart(name) != 0;
}

bool GrowthAttrs(const std::string& name, ChildGrowthAttr* out)
{
    static const ChildGrowthAttr kItems[] = {
        // scripts/item/孩子/*.lua 的 属性 字段
        { "百年茯苓",   0, 0, 0, 3, 2 },
        { "百年何首乌", 1, 0, 1, 3, 0 },
        { "百年雪莲",   2, 0, 0, 0, 3 },
        { "鬼谷子",     0, 1, 3, 1, 0 },
        { "戒指",       3, 0, 1, 1, 0 },
        { "六韬三略",   0, 2, 3, 0, 0 },
        { "内功心法",   1, 0, 0, 1, 3 },
        { "千字文",     1, 3, 1, 0, 0 },
        { "三字经",     0, 3, 2, 0, 0 },
        { "玉佩",       3, 1, 0, 0, 1 },
    };
    for (const ChildGrowthAttr& a : kItems)
    {
        if (name == a.name)
        {
            if (out) *out = a;
            return true;
        }
    }
    return false;
}

bool IsGrowthItem(const std::string& name)
{
    ChildGrowthAttr a;
    return GrowthAttrs(name, &a);
}

bool IsTalentItem(const std::string& name, bool* advanced)
{
    if (name == "猕猴桃" || name == "金丹")
    {
        if (advanced) *advanced = (name == "金丹");
        return true;
    }
    return false;
}

std::string RollRandomTalent()
{
    static const char* kList[] = {
        "先发制人","清风徐来","激流暗涌","江枫渔火","紫电一闪","震慑强化","水系吸收","火系吸收","雷系吸收","风系吸收",
        "破甲","混乱术","封印术","猛毒术","昏睡术","清心咒","破冰术","解毒术","定心咒","铁布衫",
        "先发制人","清风徐来","激流暗涌","江枫渔火","紫电一闪","震慑强化","水系吸收","火系吸收","雷系吸收","风系吸收",
        "破甲","混乱术","封印术","猛毒术","昏睡术","清心咒","破冰术","解毒术","定心咒","铁布衫",
        "龙腾","风卷残云","排江倒海","芳华绝代","雷霆万钧","摄气诀","玄冰甲","烈火甲","天雷甲","狂风甲",
        "嗜血狂攻","孙子兵法","千里冰封","肝肠寸断","摇篮曲","莲台心法","飞龙在天","丹青妙手","龙神心法","金刚护体"
    };
    const int n = (int)(sizeof(kList) / sizeof(kList[0]));
    return kList[std::rand() % n];
}

std::string RollAdvancedTalent()
{
    static const char* kList[] = {
        "龙腾","风卷残云","排江倒海","芳华绝代","雷霆万钧","摄气诀","玄冰甲","烈火甲","天雷甲","狂风甲",
        "嗜血狂攻","孙子兵法","千里冰封","肝肠寸断","摇篮曲","莲台心法","飞龙在天","丹青妙手","龙神心法","金刚护体"
    };
    const int n = (int)(sizeof(kList) / sizeof(kList[0]));
    return kList[std::rand() % n];
}

double SkillChance(long long rating, long long intimacy, long long xiaoxin, const std::string& skill)
{
    // lua 取孩子技能几率
    double k = (double)rating * (0.4 + 8e-4 * (double)(intimacy + xiaoxin)) * 0.01;
    if (skill == "金刚护体" || skill == "嗜血狂攻") return k;
    if (skill == "猛毒术" || skill == "飞龙在天") return 0.3 * k;
    if (skill == "龙腾" || skill == "清风徐来" || skill == "激流暗涌" ||
        skill == "江枫渔火" || skill == "紫电一闪") return 0.375 * k;
    if (skill == "玄冰甲" || skill == "烈火甲" || skill == "天雷甲" || skill == "狂风甲") return 600.0 * k;
    if (skill == "孙子兵法" || skill == "千里冰封" || skill == "肝肠寸断" ||
        skill == "先发制人" || skill == "摄气诀") return 0.25 * k;
    if (skill == "水系吸收" || skill == "火系吸收" || skill == "雷系吸收" || skill == "风系吸收") return 450.0 * k;
    if (skill == "定心咒" || skill == "风卷残云" || skill == "排江倒海" ||
        skill == "芳华绝代" || skill == "雷霆万钧") return 0.5 * k;
    if (skill == "混乱术" || skill == "封印术" || skill == "昏睡术" ||
        skill == "震慑强化" || skill == "清心咒") return 0.175 * k;
    if (skill == "摇篮曲") return 0.4 * k;
    if (skill == "破冰术" || skill == "解毒术") return 0.2 * k;
    if (skill == "龙神心法" || skill == "破甲" || skill == "铁布衫" || skill == "丹青妙手") return 0.75 * k;
    if (skill == "莲台心法") return 0.25 * k;
    return 0.0;
}

std::string TalentDescription(const Child& c, int slot)
{
    if (slot < 1 || slot > 3) return "";
    const std::string& t = c.talent[slot - 1];
    if (t.empty()) return "";

    static const struct { const char* name; const char* desc; } kDesc[] = {
        { "淘气",   "#Y淘气\n#W增加AP" },
        { "天真",   "#Y天真\n#W增加HP" },
        { "好奇",   "#Y好奇\n#W增加MP" },
        { "先发制人", "#Y先发制人\n#W每回合在所有战斗单位先出手前有#G%s％#W几率对你释放单体的加速法术，该法术效果为增加200SP，持续时间为1回合" },
        { "龙腾",   "#Y龙腾\n#W每回合在所有战斗单位先出手前有#G%s％#W几率对你释放单体的加速法术，该法术效果为增加200SP，持续时间为1回合" },
        { "清风徐来", "#Y清风徐来\n#W使用多体风系法术时有#G%s％#W几率增加一个攻击单位" },
        { "风卷残云", "#Y风卷残云\n#W使用多体风系法术时有#G%s％#W几率增加一个攻击单位" },
        { "激流暗涌", "#Y激流暗涌\n#W使用多体水系法术时有#G%s％#W几率增加一个攻击单位" },
        { "排江倒海", "#Y排江倒海\n#W使用多体水系法术时有#G%s％#W几率增加一个攻击单位" },
        { "江枫渔火", "#Y江枫渔火\n#W使用多体火系法术时有#G%s％#W几率增加一个攻击单位" },
        { "芳华绝代", "#Y芳华绝代\n#W使用多体火系法术时有#G%s％#W几率增加一个攻击单位" },
        { "紫电一闪", "#Y紫电一闪\n#W使用多体雷系法术时有#G%s％#W几率增加一个攻击单位" },
        { "雷霆万钧", "#Y雷霆万钧\n#W使用多体雷系法术时有#G%s％#W几率增加一个攻击单位" },
        { "震慑强化", "#Y震慑强化\n#W使用震慑法术时有#G%s％#W几率增加一个攻击单位" },
        { "摄气诀",   "#Y摄气诀\n#W使用震慑法术时有#G%s％#W几率增加一个攻击单位" },
        { "水系吸收", "#Y水系吸收\n#W受到水系法术攻击时有40％几率减少#G%s#W伤害" },
        { "玄冰甲",   "#Y玄冰甲\n#W受到水系法术攻击时有40％几率减少#G%s#W伤害" },
        { "火系吸收", "#Y火系吸收\n#W受到火系法术攻击时有40％几率减少#G%s#W伤害" },
        { "烈火甲",   "#Y烈火甲\n#W受到火系法术攻击时有40％几率减少#G%s#W伤害" },
        { "雷系吸收", "#Y雷系吸收\n#W受到雷系法术攻击时有40％几率减少#G%s#W伤害" },
        { "天雷甲",   "#Y天雷甲\n#W受到雷系法术攻击时有40％几率减少#G%s#W伤害" },
        { "风系吸收", "#Y风系吸收\n#W受到风系法术攻击时有40％几率减少#G%s#W伤害" },
        { "狂风甲",   "#Y狂风甲\n#W受到风系法术攻击时有40％几率减少#G%s#W伤害" },
        { "破甲",     "#Y破甲\n#W物理攻击时有#G%s％#W几率达到100％命中效果" },
        { "嗜血狂攻", "#Y嗜血狂攻\n#W物理攻击时有#G%s％#W几率达到100％命中效果" },
        { "混乱术",   "#Y混乱术\n#W使用多体混乱法术时有#G%s％#W几率增加一个攻击单位" },
        { "孙子兵法", "#Y孙子兵法\n#W使用多体混乱法术时有#G%s％#W几率增加一个攻击单位" },
        { "封印术",   "#Y封印术\n#W使用多体封印法术时有#G%s％#W几率增加一个攻击单位" },
        { "千里冰封", "#Y千里冰封\n#W使用多体封印法术时有#G%s％#W几率增加一个攻击单位" },
        { "猛毒术",   "#Y猛毒术\n#W使用多体毒法术时有#G%s％#W几率增加一个攻击单位" },
        { "肝肠寸断", "#Y肝肠寸断\n#W使用多体毒法术时有#G%s％#W几率增加一个攻击单位" },
        { "昏睡术",   "#Y昏睡术\n#W使用多体昏睡法术时有#G%s％#W几率增加一个攻击单位" },
        { "摇篮曲",   "#Y摇篮曲\n#W使用多体昏睡法术时有#G%s％#W几率增加一个攻击单位" },
        { "清心咒",   "#Y清心咒\n#W被混乱时每回合有#G%s％#W几率自行摆脱" },
        { "莲台心法", "#Y莲台心法\n#W被混乱时每回合有#G%s％#W几率自行摆脱" },
        { "破冰术",   "#Y破冰术\n#W被封印时每回合有#G%s％#W几率自行摆脱" },
        { "飞龙在天", "#Y飞龙在天\n#W被封印时每回合有#G%s％#W几率自行摆脱" },
        { "解毒术",   "#Y解毒术\n#W每回合有#G%s％#W几率从中毒状态中解脱" },
        { "丹青妙手", "#Y丹青妙手\n#W每回合有#G%s％#W几率从中毒状态中解脱" },
        { "定心咒",   "#Y定心咒\n#W被震慑法术攻击时有#G%s％#W几率不减MP" },
        { "龙神心法", "#Y龙神心法\n#W被震慑法术攻击时有#G%s％#W几率不减MP" },
        { "铁布衫",   "#Y铁布衫\n#W有#G%s％#W几率抵消每回合第一次物理攻击" },
        { "金刚护体", "#Y金刚护体\n#W有#G%s％#W几率抵消每回合前两次物理攻击" },
        { "幽冥冷火", "#Y幽冥冷火\n#W使用多体鬼火法术时有#G%s％#W几率增加一个攻击单位" },
        { "鬼火追人", "#Y鬼火追人\n#W使用多体鬼火法术时有#G%s％#W几率增加一个攻击单位" },
        { "玉枕尸虫", "#Y玉枕尸虫\n#W使用多体三尸虫法术时有#G%s％#W几率增加一个攻击单位" },
        { "尾闾尸虫", "#Y尾闾尸虫\n#W使用多体三尸虫法术时有#G%s％#W几率增加一个攻击单位" },
        { "忘川水煮", "#Y忘川水煮\n#W使用多体遗忘法术时有#G%s％#W几率增加一个攻击单位" },
        { "三生无石", "#Y三生无石\n#W使用多体遗忘法术时有#G%s％#W几率增加一个攻击单位" },
        { "鬼火吸收", "#Y鬼火吸收\n#W受到鬼火法术攻击时有40％几率减少#G%s#W伤害" },
        { "冥火甲",   "#Y冥火甲\n#W受到鬼火法术攻击时有40％几率减少#G%s#W伤害" },
        { "蟠龙术",   "#Y蟠龙术\n#W使用多体霹雳法术时有#G%s％#W几率增加一个目标" },
        { "双龙戏珠", "#Y双龙戏珠\n#W使用多体霹雳法术时有#G%s％#W几率增加一个目标" },
        { "润物诀",   "#Y润物诀\n#W使用多体甘霖法术时有#G%s％#W几率增加一个目标" },
        { "碧木双生", "#Y碧木双生\n#W使用多体甘霖法术时有#G%s％#W几率增加一个目标" },
    };

    for (const auto& d : kDesc)
    {
        if (t != d.name) continue;
        std::string desc = d.desc;
        if (t != "天真" && t != "淘气" && t != "好奇")
        {
            double chance = SkillChance(c.rating, c.intimacy, c.xiaoxin, t);
            // lua：吸收类取整，其余 %.2f
            bool isAbsorb = (t == "水系吸收" || t == "玄冰甲" || t == "火系吸收" || t == "烈火甲" ||
                             t == "雷系吸收" || t == "天雷甲" || t == "风系吸收" || t == "狂风甲" ||
                             t == "鬼火吸收" || t == "冥火甲");
            char buf[32];
            if (isAbsorb) snprintf(buf, sizeof(buf), "%d", (int)std::floor(chance));
            else          snprintf(buf, sizeof(buf), "%.2f", chance);
            size_t pos = 0;
            while ((pos = desc.find("%s", pos)) != std::string::npos)
                desc.replace(pos, 2, buf);
        }
        return "#Y" + c.name + "#r" + desc;
    }
    return "#Y" + c.name + "#r#Y" + t;
}

} // namespace ChildStore

// ============================================================================
//  孩子装备（物品表）
// ============================================================================

namespace ChildEquipStore
{

bool Load(long long rid, int childIndex, std::vector<DbItem>* out)
{
    if (!out) return false;
    out->clear();
    out->resize(5);   // 下标 1..4
    if (rid <= 0 || childIndex <= 0) return false;

    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str(), true)) return false;
    SQLiteDB::Params p;
    p.push_back(rid);
    SQLiteDB::Rows rows;
    if (!db.Query("SELECT nid, 名称, 数量, 位置, 数据 FROM \"物品\" WHERE rid = ? ORDER BY 位置", p, rows))
    {
        db.Close();
        return false;
    }
    for (const auto& r : rows)
    {
        auto itPos = r.find(U("位置"));
        int pos = (itPos == r.end()) ? 0 : SQLiteDB::ToInt(itPos->second);
        if ((pos & kChildEquipFlag) == 0) continue;
        int idx = pos - kChildEquipFlag;            // ((孩子-1)*4 + 部位)，部位 1..4
        int part = idx % 4;
        if (part == 0) part = 4;
        int child = (idx - part) / 4 + 1;
        if (child != childIndex || part < 1 || part > 4) continue;

        DbItem item;
        auto itNid = r.find(U("nid"));  if (itNid != r.end()) item.nid = SQLiteDB::ToString(itNid->second);
        auto itName = r.find(U("名称")); if (itName != r.end()) item.name = SQLiteDB::ToString(itName->second);
        auto itCnt = r.find(U("数量"));  if (itCnt != r.end()) item.count = SQLiteDB::ToInt(itCnt->second);
        item.pos = pos;
        auto itData = r.find(U("数据"));
        if (itData != r.end())
        {
            const SQLiteDB::Blob blob = SQLiteDB::ToBlob(itData->second);
            if (!blob.empty()) item.data = LuaValue::Unpack(blob);
        }
        if (!item.name.empty()) (*out)[part] = std::move(item);
    }
    db.Close();
    return true;
}

bool MoveToChildEquip(const std::string& nid, int childIndex, int part)
{
    if (nid.empty() || childIndex < 1 || childIndex > 8 || part < 1 || part > 4) return false;
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str())) return false;
    SQLiteDB::Params p;
    p.push_back((long long)((((childIndex - 1) * 4 + part) % 32) | kChildEquipFlag));
    p.push_back(nid);
    bool ok = db.Execute("UPDATE \"物品\" SET 位置 = ? WHERE nid = ?", p);
    db.Close();
    return ok;
}

bool MoveToBag(const std::string& nid, int bagSlot)
{
    if (nid.empty() || bagSlot <= 0) return false;
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str())) return false;
    SQLiteDB::Params p;
    p.push_back((long long)bagSlot);
    p.push_back(nid);
    bool ok = db.Execute("UPDATE \"物品\" SET 位置 = ? WHERE nid = ?", p);
    db.Close();
    return ok;
}

} // namespace ChildEquipStore
