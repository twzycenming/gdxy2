#include "core/MountStore.hpp"

#include "DatabaseInit.hpp"
#include "LuaValue.hpp"
#include "SQLiteDB.h"
#include "core/ItemStore.hpp"
#include "core/SummonStore.hpp"
#include "utils.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <set>

namespace
{

// lua 数据库/经验库.lua 坐骑经验库（下标 1 = 等级 0 的升级需求）
const long long kMountExp[] = {
    15, 60, 135, 240, 375, 540, 735, 960, 1215, 1500,
    1815, 2160, 2535, 2940, 3375, 3840, 4335, 4860, 5415, 6000,
    6615, 7260, 7935, 8640, 9375, 10140, 10935, 11760, 12615, 13500,
    14415, 15360, 16335, 17340, 18375, 19440, 20535, 21660, 22815, 24000,
    25215, 26460, 27735, 29040, 30375, 31740, 33135, 34560, 36015, 37500,
    39015, 40560, 42135, 43740, 45375, 47040, 48735, 50460, 52212, 54000,
    55815, 57660, 59535, 61440, 63375, 65340, 67335, 69360, 71415, 73500,
    75615, 77760, 79935, 82140, 84375, 86640, 88935, 91260, 93615, 96000,
    98415, 100860, 103335, 105840, 108375, 110940, 113535, 116160, 118815, 121500,
    124215, 126960, 129735, 132540, 135375, 138240, 141135, 144060, 147015, 150000,
    153750, 157500, 161250, 165000, 168750, 172500, 176250, 180000, 183750, 187500,
    191250, 195000, 198750, 202500, 206250, 210000, 213750, 217500, 221250, 225000
};

template <typename T, size_t N>
size_t CountOf(const T (&)[N]) { return N; }

LuaValue UnpackOf(const SQLiteDB::Row& r, const char* k)
{
    auto it = r.find(U(k));
    if (it == r.end()) return LuaValue::Nil();
    const SQLiteDB::Blob blob = SQLiteDB::ToBlob(it->second);
    if (blob.empty()) return LuaValue::Nil();
    return LuaValue::Unpack(blob);
}

long long DataInt(const LuaValue& d, const char* k, long long def = 0)
{
    if (!d.Has(k)) return def;
    const LuaValue& v = d[U(k)];
    if (v.type == LuaValue::Type::Number) return v.num;
    if (v.type == LuaValue::Type::String && !v.str.empty()) return std::atoll(v.str.c_str());
    if (v.type == LuaValue::Type::Bool) return v.b ? 1 : 0;
    return def;
}

bool DataBool(const LuaValue& d, const char* k, bool def = false)
{
    if (!d.Has(k)) return def;
    const LuaValue& v = d[U(k)];
    if (v.type == LuaValue::Type::Bool) return v.b;
    if (v.type == LuaValue::Type::Number) return v.num != 0;
    return def;
}

std::string DataStr(const LuaValue& d, const char* k, const std::string& def = {})
{
    if (!d.Has(k)) return def;
    const LuaValue& v = d[U(k)];
    if (v.type == LuaValue::Type::String) return v.str;
    return def;
}

void ReadControl(const LuaValue& d, std::vector<std::string>& out)
{
    if (!d.Has("管制")) return;
    const LuaValue& v = d[U("管制")];
    std::set<std::string> seen;
    auto add = [&](const LuaValue& x) {
        if (x.type != LuaValue::Type::String || x.str.empty()) return;
        if (seen.insert(x.str).second) out.push_back(x.str);
    };
    if (v.type == LuaValue::Type::Array && v.arr)
    {
        for (const auto& x : *v.arr) add(x);
    }
    else if (v.type == LuaValue::Type::Table && v.tab)
    {
        // lua 存档写的是 管制[nid] = nid；这里键和值都可能是 nid
        for (const auto& kv : *v.tab)
        {
            add(kv.second);
            if (kv.second.type != LuaValue::Type::String || kv.second.str.empty())
                add(LuaValue::Str(kv.first));
        }
    }
}

void ReadSkills(const LuaValue& d, std::vector<MountStore::Skill>& out)
{
    if (!d.Has("技能")) return;
    const LuaValue& v = d[U("技能")];
    if (v.type != LuaValue::Type::Array || !v.arr) return;
    for (const auto& e : *v.arr)
    {
        if (e.type != LuaValue::Type::Table) continue;
        MountStore::Skill s;
        s.name = DataStr(e, "名称");
        s.nid = DataStr(e, "nid");
        s.proficiency = (int)DataInt(e, "熟练度");
        if (!s.name.empty()) out.push_back(std::move(s));
    }
}

void RefreshDerived(MountStore::Mount& m)
{
    // lua 坐骑:刷新属性()
    m.ling = (int)std::floor(m.initLing + m.level / 20.0 * m.initLing);
    m.li = (int)std::floor(m.initLi + m.level / 20.0 * m.initLi);
    m.gugen = (int)std::floor(m.initGugen + m.level / 20.0 * m.initGugen);
    m.maxExp = MountStore::ExpNeed(m.level);
}

LuaValue BuildData(const MountStore::Mount& m)
{
    LuaValue d = LuaValue::Tab();
    d.Set(U("名称"), LuaValue::Str(m.name));
    d.Set(U("等级"), LuaValue::Num(m.level));
    d.Set(U("几座"), LuaValue::Num(m.seat));
    d.Set(U("种族"), LuaValue::Num(m.race));
    d.Set(U("体力"), LuaValue::Num(m.stamina));
    d.Set(U("最大体力"), LuaValue::Num(m.maxStamina));
    d.Set(U("经验"), LuaValue::Num(m.exp));
    d.Set(U("最大经验"), LuaValue::Num(m.maxExp));
    d.Set(U("灵性"), LuaValue::Num(m.ling));
    d.Set(U("力量"), LuaValue::Num(m.li));
    d.Set(U("根骨"), LuaValue::Num(m.gugen));
    d.Set(U("初灵"), LuaValue::Num(m.initLing));
    d.Set(U("初力"), LuaValue::Num(m.initLi));
    d.Set(U("初根"), LuaValue::Num(m.initGugen));
    d.Set(U("是否乘骑"), LuaValue::Bool(m.riding));

    // lua 取存档数据: 管制[nid] = nid
    LuaValue controls = LuaValue::Tab();
    for (const auto& nid : m.controlNids)
        controls.Set(nid, LuaValue::Str(nid));
    d.Set(U("管制"), std::move(controls));

    LuaValue skills = LuaValue::Arr();
    for (const auto& s : m.skills)
    {
        LuaValue e = LuaValue::Tab();
        e.Set(U("名称"), LuaValue::Str(s.name));
        e.Set(U("nid"), LuaValue::Str(s.nid));
        e.Set(U("熟练度"), LuaValue::Num(s.proficiency));
        skills.Add(std::move(e));
    }
    d.Set(U("技能"), std::move(skills));
    return d;
}

bool ParseRow(const SQLiteDB::Row& r, int roleRace, MountStore::Mount& m)
{
    m.nid = SQLiteDB::ToString(r.at(U("nid")));
    m.rid = SQLiteDB::ToInt64(r.at(U("rid")));
    m.name = SQLiteDB::ToString(r.at(U("名称")));
    m.level = (int)SQLiteDB::ToInt64(r.at(U("等级")));
    m.seat = (int)SQLiteDB::ToInt64(r.at(U("几座")));
    m.obtained = SQLiteDB::ToInt64(r.at(U("获得时间")));

    const LuaValue d = UnpackOf(r, "数据");
    if (m.name.empty()) m.name = DataStr(d, "名称");
    if (m.seat <= 0) m.seat = (int)DataInt(d, "几座");
    m.race = (int)DataInt(d, "种族", roleRace);
    if (m.race <= 0) m.race = roleRace;
    m.stamina = (int)DataInt(d, "体力", 1000);
    m.maxStamina = (int)DataInt(d, "最大体力", 1000);
    m.exp = DataInt(d, "经验");
    m.maxExp = DataInt(d, "最大经验");
    m.ling = (int)DataInt(d, "灵性");
    m.li = (int)DataInt(d, "力量");
    m.gugen = (int)DataInt(d, "根骨");
    m.initLing = (int)DataInt(d, "初灵");
    m.initLi = (int)DataInt(d, "初力");
    m.initGugen = (int)DataInt(d, "初根");
    m.riding = DataBool(d, "是否乘骑");
    ReadControl(d, m.controlNids);
    ReadSkills(d, m.skills);
    if (m.maxExp <= 0) m.maxExp = MountStore::ExpNeed(m.level);
    if (m.name.empty()) m.name = MountStore::MountName(m.race, m.seat);
    return !m.nid.empty();
}

bool SaveRow(const MountStore::Mount& m, std::string* err)
{
    LuaValue data = BuildData(m);
    mp::Packer packer;
    data.PackTo(packer);

    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        if (err) *err = "数据库打不开: " + db.LastError();
        return false;
    }
    SQLiteDB::Params p;
    p.push_back(m.name);
    p.push_back((long long)m.level);
    p.push_back((long long)m.seat);
    p.push_back(SQLiteDB::Blob(packer.buf.begin(), packer.buf.end()));
    p.push_back(m.nid);
    p.push_back((int64_t)m.rid);
    const std::string sql =
        "UPDATE \"坐骑\" SET 名称=?, 等级=?, 几座=?, 数据=? WHERE nid=? AND rid=?";
    if (!db.Execute(sql, p))
    {
        if (err) *err = "写坐骑表失败: " + db.LastError();
        db.Close();
        return false;
    }
    db.Close();
    return true;
}

int FindMount(const std::vector<MountStore::Mount>& list, const std::string& nid)
{
    for (size_t i = 0; i < list.size(); ++i)
        if (list[i].nid == nid) return (int)i;
    return -1;
}

// ---- 9 个坐骑技能的公共公式表（scripts/skill/坐骑/*.lua 的 坐骑参数）----
const double kP[24][2] = {
    {0, 0},
    {4.115226337, 1.141552511},
    {14.40329218, 3.99543379},
    {4.8, 1.333333333},
    {14.4, 4},
    {14.4, 4},
    {3.6, 1},
    {7.2, 2},
    {4.8, 1.333333333},
    {7.2, 2},
    {4.8, 1.333333333},
    {7.2, 2},
    {4.8, 1.333333333},
    {7.2, 2},
    {7.2, 2},
    {4.8, 1.333333333},
    {7.2, 2},
    {14.4, 4},
    {4.8, 1.333333333},
    {7.2, 2},
    {4.8, 1.333333333},
    {3.6, 1},
    {14.4, 4},
    {7.2, 2}
};

double Ceil2(double v) { return std::ceil(v * 100.0) / 100.0; }

double Effect(const MountStore::Mount& m, const MountStore::Skill& s,
              double gugenC, double lingC, double liC, int param)
{
    // lua: (根骨*c1 + 灵性*c2 + 力量*c3) * 成长(1) / 参数[1] + 熟练/10000/参数[2]
    return (m.gugen * gugenC + m.ling * lingC + m.li * liC) / kP[param][0] +
           s.proficiency / 10000.0 / kP[param][1];
}

std::string F2(double v)
{
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.2f", v);
    return buf;
}

std::string SkillDesc(const MountStore::Mount& m, const MountStore::Skill& s){
    const std::string& n = s.name;
    if (n == "兴风作浪")
    {
        double mp = Ceil2(Effect(m, s, 0.3, 0.7, 0.0, 11));
        double qfs = Ceil2(Effect(m, s, 0.3, 0.7, 0.0, 12));
        double kfs = Ceil2(Effect(m, s, 0.3, 0.7, 0.0, 13));
        return "#G增加MP#R" + F2(mp) + "%#G,加强风、水、鬼火#R" + F2(qfs) +
               "%#G,增加抗风、水、鬼火#R" + F2(kfs) + "%#G,";
    }
    if (n == "后发制人")
    {
        double hp = Ceil2(Effect(m, s, 0.3, 0.0, 0.7, 17));
        double kb = Ceil2(Effect(m, s, 0.3, 0.0, 0.7, 18));
        return "#G增加HP#R" + F2(hp) + "%#G,增加狂暴、致命几率#R" + F2(kb) + "%";
    }
    if (n == "天神护体")
    {
        double sp = Ceil2(Effect(m, s, 1.0, 0.0, 0.0, 4));
        double kl = Ceil2(Effect(m, s, 1.0, 0.0, 0.0, 3));
        return "#G增加SP#R" + F2(sp) + "%#G,增加抗雷、鬼火#R" + F2(kl) + "%#G。";
    }
    if (n == "天雷怒火")
    {
        double mp = Ceil2(Effect(m, s, 0.0, 0.7, 0.3, 14));
        double qlh = Ceil2(Effect(m, s, 0.0, 0.7, 0.3, 15));
        double klh = Ceil2(Effect(m, s, 0.0, 0.7, 0.3, 16));
        return "#G增加MP#R" + F2(mp) + "%#G,加强雷、火、鬼火#R" + F2(qlh) +
               "%#G,增加抗雷、火、鬼火#R" + F2(klh) + "%#G,";
    }
    if (n == "心如止水")
    {
        double hp = Ceil2(Effect(m, s, 0.7, 0.3, 0.0, 2));
        double kbhs = Ceil2(Effect(m, s, 0.7, 0.3, 0.0, 1));
        return "#G增加HP#R" + F2(hp) + "%#G,增加抗冰混睡忘#R" + F2(kbhs) + "%#G。";
    }
    if (n == "破釜沉舟")
    {
        double ap = Ceil2(Effect(m, s, 0.0, 0.0, 1.0, 19));
        double kb = Ceil2(Effect(m, s, 0.0, 0.0, 1.0, 20));
        double hsfy = Ceil2(Effect(m, s, 0.0, 0.0, 1.0, 21));
        return "#G增加AP#R" + F2(ap) + "%#G,增加狂暴几率#R" + F2(kb) +
               "%#G,增加忽视防御几率#R" + F2(hsfy) + "%#G,忽视防御程度#R" + F2(hsfy) + "%";
    }
    if (n == "追魂夺命")
    {
        double sp = Ceil2(Effect(m, s, 0.0, 0.3, 0.7, 22));
        double mlz = Ceil2(Effect(m, s, 0.0, 0.3, 0.7, 23));
        return "#G增加SP#R" + F2(sp) + "%#G,增加命中率#R" + F2(mlz) +
               "%#G,增加致命几率#R" + F2(mlz) + "%#G,连击率#R" + F2(mlz) + "%";
    }
    if (n == "金身不坏")
    {
        double hp = Ceil2(Effect(m, s, 0.7, 0.0, 0.3, 5));
        double wlxs = Ceil2(Effect(m, s, 0.7, 0.0, 0.3, 6));
        double kzs = Ceil2(Effect(m, s, 0.7, 0.0, 0.3, 7));
        double kzd = Ceil2(Effect(m, s, 0.7, 0.0, 0.3, 8));
        double kssc = std::floor((m.gugen * 0.7 + m.li * 0.3) * 125.0 / 3.0 +
                                 s.proficiency * 1500.0 / 100000.0);
        return "#G增加HP#R" + F2(hp) + "%#G,增加物理吸收#R" + F2(wlxs) +
               "%#G,增加抗震慑#R" + F2(kzs) + "%#G,增加抗中毒#R" + F2(kzd) +
               "%#G,增加抗三尸虫#R" + std::to_string((long long)kssc) + "#G。";
    }
    if (n == "万劫不复")
    {
        double mp = Ceil2(Effect(m, s, 0.0, 1.0, 0.0, 9));
        double qxf = Ceil2(Effect(m, s, 0.0, 1.0, 0.0, 10));
        return "#G增加MP#R" + F2(mp) + "%#G,加强仙法#R" + F2(qxf) + "%#G。";
    }
    return "#Y该坐骑技能没有描述。";
}

} // namespace

namespace MountStore
{

// ---- 坐骑技能 计算(坐骑, 召唤) 的实际加成（逐行照 9 个 scripts\skill\坐骑\*.lua）----
bool SkillEffectOf(const Mount& m, const Skill& s, SkillEffect* out)
{
    if (!out) return false;
    *out = SkillEffect();
    const std::string& n = s.name;

    if (n == "后发制人")
    {
        const double hp = Ceil2(Effect(m, s, 0.3, 0.0, 0.7, 17));
        const double kb = Ceil2(Effect(m, s, 0.3, 0.0, 0.7, 18));   // 狂暴 + 致命
        out->hpPct = hp;
        out->kuangBao = kb;
        out->zhiMing = kb;
        return true;
    }
    if (n == "金身不坏")
    {
        out->hpPct = Ceil2(Effect(m, s, 0.7, 0.0, 0.3, 5));
        out->kangWuli = Ceil2(Effect(m, s, 0.7, 0.0, 0.3, 6));
        out->kangZhenShe = Ceil2(Effect(m, s, 0.7, 0.0, 0.3, 7));
        out->kangZhongDu = Ceil2(Effect(m, s, 0.7, 0.0, 0.3, 8));
        // lua: (根骨*0.7 + 灵性*0 + 力量*0.3) * 125 / 3 + 熟练 * 1500 / 100000，最后 math.floor
        out->kangSanShi = std::floor((m.gugen * 0.7 + m.li * 0.3) * 125.0 / 3.0 +
                                     s.proficiency * 1500.0 / 100000.0);
        return true;
    }
    if (n == "天雷怒火")
    {
        out->mpPct = Ceil2(Effect(m, s, 0.0, 0.7, 0.3, 14));
        const double qlh = Ceil2(Effect(m, s, 0.0, 0.7, 0.3, 15));  // 加强雷/火/鬼火
        const double klh = Ceil2(Effect(m, s, 0.0, 0.7, 0.3, 16));  // 抗雷/火/鬼火
        out->ampLei = out->ampHuo = out->ampGuiHuo = qlh;
        out->kangLei = out->kangHuo = out->kangGuiHuo = klh;
        return true;
    }
    if (n == "万劫不复")
    {
        out->mpPct = Ceil2(Effect(m, s, 0.0, 1.0, 0.0, 9));
        const double qxf = Ceil2(Effect(m, s, 0.0, 1.0, 0.0, 10)); // 加强水/风/雷/火
        out->ampShui = out->ampFeng = out->ampLei = out->ampHuo = qxf;
        return true;
    }
    if (n == "心如止水")
    {
        out->hpPct = Ceil2(Effect(m, s, 0.7, 0.3, 0.0, 2));
        const double kbhs = Ceil2(Effect(m, s, 0.7, 0.3, 0.0, 1));  // 抗封印/混乱/昏睡/遗忘
        out->kangFengYin = out->kangHunLuan = out->kangHunShui = out->kangYiWang = kbhs;
        return true;
    }
    if (n == "兴风作浪")
    {
        out->mpPct = Ceil2(Effect(m, s, 0.3, 0.7, 0.0, 11));
        const double qfs = Ceil2(Effect(m, s, 0.3, 0.7, 0.0, 12));  // 加强风/水/鬼火
        const double kfs = Ceil2(Effect(m, s, 0.3, 0.7, 0.0, 13));  // 抗风/水/鬼火
        out->ampFeng = out->ampShui = out->ampGuiHuo = qfs;
        out->kangFeng = out->kangShui = out->kangGuiHuo = kfs;
        return true;
    }
    if (n == "破釜沉舟")
    {
        out->atkPct = Ceil2(Effect(m, s, 0.0, 0.0, 1.0, 19));
        out->kuangBao = Ceil2(Effect(m, s, 0.0, 0.0, 1.0, 20));
        const double hsfy = Ceil2(Effect(m, s, 0.0, 0.0, 1.0, 21));
        out->ignoreDefRate = out->ignoreDefDegree = hsfy;
        return true;
    }
    if (n == "追魂夺命")
    {
        out->spdPct = Ceil2(Effect(m, s, 0.0, 0.3, 0.7, 22));
        const double mlz = Ceil2(Effect(m, s, 0.0, 0.3, 0.7, 23));
        out->hit = out->zhiMing = out->combo = mlz;
        return true;
    }
    if (n == "天神护体")
    {
        out->spdPct = Ceil2(Effect(m, s, 1.0, 0.0, 0.0, 4));
        const double kl = Ceil2(Effect(m, s, 1.0, 0.0, 0.0, 3));   // 抗雷水风火鬼火
        out->kangLei = out->kangShui = out->kangFeng = out->kangHuo = out->kangGuiHuo = kl;
        return true;
    }
    return false;
}

const char* MountName(int race, int seat)
{
    static const char* names[4][6] = {
        { "白马", "骆驼", "白狼", "鸵鸟", "大象", "喷火牛" },
        { "黑熊", "豹", "老虎", "鸟嘴兽", "古代瑞兽", "独角蜥蜴" },
        { "仙鹿", "白虎", "银狐", "三尾兽", "神龟", "麒麟" },
        { "婴鲤", "猫鬼", "幽灵马", "梦魇", "奈何舟", "冥轿" }
    };
    if (race < 1 || race > 4 || seat < 1 || seat > 6) return "";
    return names[race - 1][seat - 1];
}

bool RollInitial(int race, int seat, int* ling, int* li, int* gugen,
                 std::string* err)
{
    if (race < 1 || race > 4 || seat < 1 || seat > 6)
    {
        if (err) *err = "坐骑种族或座位无效";
        return false;
    }
    static const int coeff[7][3] = {
        {0, 0, 0},
        {1, 3, 1},
        {1, 2, 2},
        {3, 1, 1},
        {2, 1, 2},
        {1, 1, 3},
        {0, 0, 0} // 六座按种族单独处理
    };
    int c1 = 0, c2 = 0, c3 = 0;
    if (seat != 6)
    {
        c1 = coeff[seat][0];
        c2 = coeff[seat][1];
        c3 = coeff[seat][2];
    }
    else
    {
        static const int c6[4][3] = {
            {1, 0, 4}, {0, 4, 1}, {4, 0, 1}, {0, 2, 3}
        };
        c1 = c6[race - 1][0];
        c2 = c6[race - 1][1];
        c3 = c6[race - 1][2];
    }
    const int rollMin = (seat == 6) ? 1 : 3;
    const int rollMax = 6;
    auto roll = [&]() { return rollMin + (std::rand() % (rollMax - rollMin + 1)); };
    int l = c1 * roll();
    int p = c2 * roll();
    int g = c3 * roll();
    if (seat == 6 && race == 4)
    {
        p += 3;
        g += 4;
    }
    if (ling) *ling = l;
    if (li) *li = p;
    if (gugen) *gugen = g;
    return true;
}

bool InitialCap(int race, int seat, int* ling, int* li, int* gugen)
{
    if (race < 1 || race > 4 || seat < 1 || seat > 6) return false;
    static const int coeff[7][3] = {
        {0, 0, 0},
        {1, 3, 1},
        {1, 2, 2},
        {3, 1, 1},
        {2, 1, 2},
        {1, 1, 3},
        {0, 0, 0}
    };
    int c1 = 0, c2 = 0, c3 = 0;
    if (seat != 6)
    {
        c1 = coeff[seat][0];
        c2 = coeff[seat][1];
        c3 = coeff[seat][2];
    }
    else
    {
        static const int c6[4][3] = {
            {1, 0, 4}, {0, 4, 1}, {4, 0, 1}, {0, 2, 3}
        };
        c1 = c6[race - 1][0];
        c2 = c6[race - 1][1];
        c3 = c6[race - 1][2];
    }
    if (ling) *ling = c1 * 6;
    if (li) *li = c2 * 6;
    if (gugen) *gugen = c3 * 6;
    if (seat == 6 && race == 4)
    {
        if (li) *li += 3;
        if (gugen) *gugen += 4;
    }
    return true;
}

long long ExpNeed(int level)
{
    size_t n = CountOf(kMountExp);
    if (level < 0) level = 0;
    if ((size_t)level >= n) return kMountExp[n - 1];
    return kMountExp[level];
}

int MaxCount() { return 6; }

bool LoadAll(long long roleId, int roleRace, std::vector<Mount>& out)
{
    out.clear();
    if (roleId <= 0) return false;

    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str(), true)) return false;

    SQLiteDB::Params q;
    q.push_back((int64_t)roleId);
    SQLiteDB::Rows rows;
    const std::string sql =
        "SELECT nid, rid, 名称, 等级, 几座, 获得时间, 数据 "
        "FROM \"坐骑\" WHERE rid = ? ORDER BY 获得时间, rowid";
    if (!db.Query(sql, q, rows))
    {
        db.Close();
        return false;
    }
    out.reserve(rows.size());
    for (const auto& r : rows)
    {
        Mount m;
        if (ParseRow(r, roleRace, m)) out.push_back(std::move(m));
    }
    db.Close();
    return true;
}

bool LoadOne(long long roleId, int roleRace, const std::string& nid, Mount* out)
{
    if (!out || roleId <= 0 || nid.empty()) return false;
    std::vector<Mount> all;
    if (!LoadAll(roleId, roleRace, all)) return false;
    int i = FindMount(all, nid);
    if (i < 0) return false;
    *out = all[(size_t)i];
    return true;
}

int Add(long long roleId, int race, int seat, std::string* err, Mount* out)
{
    if (roleId <= 0 || race < 1 || race > 4 || seat < 1 || seat > 6)
    {
        if (err) *err = "坐骑种族或座位无效";
        return 0;
    }

    std::vector<Mount> all;
    LoadAll(roleId, race, all);
    for (const auto& m : all)
        if (m.seat == seat)
        {
            if (err) *err = "已拥有同类坐骑,无法继续获得";
            return 0;
        }

    Mount m;
    m.rid = roleId;
    m.race = race;
    m.seat = seat;
    m.name = MountName(race, seat);
    m.level = 0;
    m.stamina = 1000;
    m.maxStamina = 1000;
    m.exp = 0;
    if (!RollInitial(race, seat, &m.initLing, &m.initLi, &m.initGugen, err))
        return 0;
    m.ling = m.initLing;
    m.li = m.initLi;
    m.gugen = m.initGugen;
    m.maxExp = ExpNeed(0);
    m.riding = false;
    m.obtained = (long long)std::time(nullptr);
    m.nid = ItemStore::NewNid();
    if (m.nid.empty())
    {
        if (err) *err = "生成坐骑 nid 失败";
        return 0;
    }

    LuaValue data = BuildData(m);
    mp::Packer packer;
    data.PackTo(packer);

    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        if (err) *err = "数据库打不开: " + db.LastError();
        return 0;
    }
    SQLiteDB::Params p;
    p.push_back(m.nid);
    p.push_back((int64_t)roleId);
    p.push_back(m.name);
    p.push_back((long long)m.level);
    p.push_back((long long)m.seat);
    p.push_back(m.obtained);
    p.push_back(SQLiteDB::Blob(packer.buf.begin(), packer.buf.end()));
    const std::string sql =
        "INSERT INTO \"坐骑\"(nid, rid, 名称, 等级, 几座, 获得时间, 数据) "
        "VALUES(?,?,?,?,?,?,?)";
    if (!db.Execute(sql, p))
    {
        if (err) *err = "写坐骑表失败: " + db.LastError();
        db.Close();
        return 0;
    }
    db.Close();

    if (out) *out = m;
    Log("[MOUNT] 坐骑_添加 rid=%lld nid=%s 名称=%s 几座=%d 初灵=%d 初力=%d 初根=%d\n",
        roleId, m.nid.c_str(), m.name.c_str(), m.seat, m.initLing, m.initLi, m.initGugen);
    return 1;
}

bool SetRiding(long long roleId, const std::string& nid, bool riding,
               std::string* err, Mount* out)
{
    std::vector<Mount> all;
    if (!LoadAll(roleId, 0, all))
    {
        if (err) *err = "读取坐骑失败";
        return false;
    }
    int idx = FindMount(all, nid);
    if (idx < 0)
    {
        if (err) *err = "坐骑不存在";
        return false;
    }

    // lua 坐骑_乘骑：先清掉主人的当前坐骑，再设置目标
    for (size_t i = 0; i < all.size(); ++i)
    {
        if ((int)i == idx) continue;
        if (!all[i].riding) continue;
        all[i].riding = false;
        if (!SaveRow(all[i], err)) return false;
    }
    all[(size_t)idx].riding = riding;
    if (!SaveRow(all[(size_t)idx], err)) return false;
    if (out) *out = all[(size_t)idx];
    return true;
}

int ControlSummon(long long roleId, const std::string& mountNid,
                  const std::string& summonNid, std::string* err)
{
    std::vector<Mount> mounts;
    if (!LoadAll(roleId, 0, mounts))
    {
        if (err) *err = "读取坐骑失败";
        return -1;
    }
    int mi = FindMount(mounts, mountNid);
    if (mi < 0)
    {
        if (err) *err = "坐骑不存在";
        return -1;
    }
    std::vector<SummonStore::Summon> summons;
    if (!SummonStore::LoadAll(roleId, summons))
    {
        if (err) *err = "读取召唤兽失败";
        return -1;
    }
    bool owned = false;
    for (const auto& s : summons)
        if (s.nid == summonNid) { owned = true; break; }
    if (!owned)
    {
        if (err) *err = "召唤兽不存在";
        return -1;
    }

    Mount& m = mounts[(size_t)mi];
    auto it = std::find(m.controlNids.begin(), m.controlNids.end(), summonNid);
    if (it != m.controlNids.end())
    {
        m.controlNids.erase(it);
        if (!SaveRow(m, err)) return -1;
        return 0;
    }
    if (m.controlNids.size() >= 2)
    {
        if (err) *err = "#Y最多管制两只召唤兽！";
        return -1;
    }
    // 同一只召唤兽只归一个坐骑管制；先清掉其他坐骑里的旧记录
    for (size_t i = 0; i < mounts.size(); ++i)
    {
        if ((int)i == mi) continue;
        auto& c = mounts[i].controlNids;
        auto old = std::find(c.begin(), c.end(), summonNid);
        if (old != c.end())
        {
            c.erase(old);
            if (!SaveRow(mounts[i], err)) return -1;
        }
    }
    m.controlNids.push_back(summonNid);
    if (!SaveRow(m, err)) return -1;
    return 1;
}

bool ClearControl(long long roleId, const std::string& mountNid, std::string* err)
{
    std::vector<Mount> mounts;
    if (!LoadAll(roleId, 0, mounts))
    {
        if (err) *err = "读取坐骑失败";
        return false;
    }
    int mi = FindMount(mounts, mountNid);
    if (mi < 0)
    {
        if (err) *err = "坐骑不存在";
        return false;
    }
    mounts[(size_t)mi].controlNids.clear();
    return SaveRow(mounts[(size_t)mi], err);
}

bool AddExp(long long roleId, const std::string& nid, long long add,
            std::string* err, Mount* out)
{
    Mount m;
    if (!LoadOne(roleId, 0, nid, &m))
    {
        if (err) *err = "坐骑不存在";
        return false;
    }
    if (m.level >= 100) return false;
    m.exp += add;
    while (m.level < 100 && m.maxExp > 0 && m.exp >= m.maxExp)
    {
        // lua 升级处理：等级 +1，灵性/力量/根骨 各 +1
        m.level += 1;
        m.ling += 1;
        m.li += 1;
        m.gugen += 1;
        m.maxExp = ExpNeed(m.level);
    }
    if (!SaveRow(m, err)) return false;
    if (out) *out = m;
    return true;
}

bool AddProficiency(long long roleId, const std::string& nid, int add,
                    std::string* err, Mount* out)
{
    Mount m;
    if (!LoadOne(roleId, 0, nid, &m))
    {
        if (err) *err = "坐骑不存在";
        return false;
    }
    for (auto& s : m.skills)
    {
        s.proficiency += add;
        if (s.proficiency > 100000) s.proficiency = 100000;
    }
    if (!SaveRow(m, err)) return false;
    if (out) *out = m;
    return true;
}

bool LearnSkill(long long roleId, const std::string& nid, const std::string& name,
                std::string* err, Mount* out)
{
    if (name.empty())
    {
        if (err) *err = "技能名称不能为空";
        return false;
    }
    Mount m;
    if (!LoadOne(roleId, 0, nid, &m))
    {
        if (err) *err = "坐骑不存在";
        return false;
    }
    if (m.skills.size() >= 2)
    {
        if (err) *err = "只能学习两种技能！";
        return false;
    }
    for (const auto& s : m.skills)
        if (s.name == name)
        {
            if (err) *err = "不能学习已有技能";
            return false;
        }
    Skill s;
    s.nid = NewSkillNid();
    s.name = name;
    s.proficiency = 0;
    m.skills.push_back(std::move(s));
    if (!SaveRow(m, err)) return false;
    if (out) *out = m;
    return true;
}

bool ReplaceSkill(long long roleId, const std::string& nid,
                  const std::string& oldName, const std::string& newName,
                  std::string* err, Mount* out)
{
    Mount m;
    if (!LoadOne(roleId, 0, nid, &m))
    {
        if (err) *err = "坐骑不存在";
        return false;
    }
    for (auto& s : m.skills)
    {
        if (s.name == oldName)
        {
            s.name = newName;
            if (!SaveRow(m, err)) return false;
            if (out) *out = m;
            return true;
        }
    }
    if (err) *err = "未找到可替换技能";
    return false;
}

bool ClearSkills(long long roleId, const std::string& nid, std::string* err)
{
    Mount m;
    if (!LoadOne(roleId, 0, nid, &m))
    {
        if (err) *err = "坐骑不存在";
        return false;
    }
    m.skills.clear();
    return SaveRow(m, err);
}

bool EnhanceInitial(long long roleId, const std::string& nid,
                    std::string* err, Mount* out)
{
    Mount m;
    if (!LoadOne(roleId, 0, nid, &m))
    {
        if (err) *err = "坐骑不存在";
        return false;
    }
    int capLing = 0, capLi = 0, capGugen = 0;
    InitialCap(m.race, m.seat, &capLing, &capLi, &capGugen);
    const int extra = 3;
    if (m.initLing >= capLing + extra && m.initLi >= capLi + extra &&
        m.initGugen >= capGugen + extra)
    {
        if (err) *err = "#Y你的坐骑初值已满！";
        return false;
    }
    if (m.initLing < capLing + extra) m.initLing += 1;
    if (m.initLi < capLi + extra) m.initLi += 1;
    if (m.initGugen < capGugen + extra) m.initGugen += 1;
    RefreshDerived(m);
    if (!SaveRow(m, err)) return false;
    if (out) *out = m;
    return true;
}

std::string SkillDescription(const Mount& mount, const Skill& skill)
{
    return SkillDesc(mount, skill);
}

std::string NewSkillNid()
{
    return ItemStore::NewNid();
}

} // namespace MountStore
