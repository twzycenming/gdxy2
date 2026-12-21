#include "core/Reincarn.hpp"

#include <string>
#include <vector>

#include "core/DatabaseInit.hpp"
#include "core/ItemStore.hpp"
#include "core/RoleGrowth.hpp"
#include "core/SkillStore.hpp"
#include "core/TitleStore.hpp"
#include "utils.hpp"

namespace Reincarn
{

namespace
{
const ShapeDef kShapes[] = {
    { 1, 1, 1, "逍遥生", { "程府", "化生寺", "方寸山" } },
    { 2, 1, 1, "剑侠客", { "程府", "化生寺", "方寸山" } },
    { 3, 1, 1, "猛壮士", { "程府", "化生寺", "方寸山" } },
    { 4, 1, 2, "俏千金", { "方寸山", "女儿村", "程府" } },
    { 5, 1, 2, "飞燕女", { "方寸山", "女儿村", "程府" } },
    { 6, 1, 2, "英女侠", { "方寸山", "女儿村", "程府" } },
    { 7, 2, 1, "巨魔王", { "狮驼岭", "地府", "魔王寨" } },
    { 8, 2, 1, "夺命妖", { "狮驼岭", "地府", "魔王寨" } },
    { 9, 2, 1, "虎头怪", { "狮驼岭", "地府", "魔王寨" } },
    { 10, 2, 2, "狐美人", { "盘丝洞", "地府", "魔王寨" } },
    { 11, 2, 2, "骨精灵", { "盘丝洞", "地府", "魔王寨" } },
    { 12, 2, 2, "小蛮妖", { "盘丝洞", "地府", "魔王寨" } },
    { 13, 3, 1, "神天兵", { "天宫", "五庄观", "龙宫" } },
    { 14, 3, 1, "龙战将", { "天宫", "五庄观", "龙宫" } },
    { 15, 3, 1, "智圣仙", { "天宫", "五庄观", "龙宫" } },
    { 16, 3, 2, "舞天姬", { "天宫", "普陀山", "龙宫" } },
    { 17, 3, 2, "精灵仙", { "天宫", "普陀山", "龙宫" } },
    { 18, 3, 2, "玄剑娥", { "天宫", "普陀山", "龙宫" } },
    { 60, 4, 1, "猎魂引", { "白骨洞", "阴都", "三尸派" } },
    { 61, 4, 1, "无涯子", { "白骨洞", "阴都", "三尸派" } },
    { 62, 4, 1, "祭剑魂", { "白骨洞", "阴都", "三尸派" } },
    { 63, 4, 2, "夜溪灵", { "白骨洞", "阴都", "兰若寺" } },
    { 64, 4, 2, "幽梦影", { "白骨洞", "阴都", "兰若寺" } },
    { 65, 4, 2, "墨衣行", { "白骨洞", "阴都", "兰若寺" } },
    { 40, 1, 1, "飞剑侠", { "程府", "化生寺", "方寸山" } },
    { 41, 1, 2, "燕山雪", { "方寸山", "女儿村", "程府" } },
    { 42, 2, 1, "逆天魔", { "狮驼岭", "地府", "魔王寨" } },
    { 43, 2, 2, "媚灵狐", { "盘丝洞", "地府", "魔王寨" } },
    { 44, 3, 1, "武尊神", { "天宫", "五庄观", "龙宫" } },
    { 45, 3, 2, "玄天姬", { "天宫", "普陀山", "龙宫" } },
    { 50, 1, 1, "纯阳子", { "程府", "化生寺", "方寸山" } },
    { 51, 1, 2, "红拂女", { "方寸山", "女儿村", "程府" } },
    { 52, 2, 1, "混天魔", { "狮驼岭", "地府", "魔王寨" } },
    { 53, 2, 2, "九尾狐", { "盘丝洞", "地府", "魔王寨" } },
    { 54, 3, 1, "紫薇神", { "天宫", "五庄观", "龙宫" } },
    { 55, 3, 2, "霓裳仙", { "天宫", "普陀山", "龙宫" } },
};

const int kMaleHuman[] = { 1, 2, 3, 40, 50 };
const int kFemaleHuman[] = { 4, 5, 6, 41, 51 };
const int kMaleDemon[] = { 7, 8, 9, 42, 52 };
const int kFemaleDemon[] = { 10, 11, 12, 43, 53 };
const int kMaleImmortal[] = { 13, 14, 15, 44, 54 };
const int kFemaleImmortal[] = { 16, 17, 18, 45, 55 };
const int kMaleGhost[] = { 60, 61, 62 };
const int kFemaleGhost[] = { 63, 64, 65 };

const char* kFifthSkill[5][4] = {
    { "", "", "", "" },
    { "四面楚歌", "万毒攻心", "失心狂乱", "百日眠" },
    { "阎罗追命", "魔神附身", "含情脉脉", "乾坤借速" },
    { "袖里乾坤", "九阴纯火", "天诛地灭", "九龙冰封" },
    { "倩女幽魂", "血海深仇", "吸星大法", "孟婆汤" },
};

const char* kTitleNeed[5] = { "", "三界贤君", "齐天妖王", "九天圣佛", "阴都大帝" };

long long NumOf(const RoleInfo& r, const char* key)
{
    return r.DataNumDefault(key, r.DBNum(key));
}

bool HasSkillProfFull(long long roleId, const char* name, long long cap)
{
    std::vector<SkillStore::Skill> skills;
    if (!SkillStore::LoadAll(roleId, skills)) return false;
    for (const auto& s : skills)
        if (s.name == name && s.prof >= cap) return true;
    return false;
}

bool HasTitle(const RoleInfo& r, const char* title)
{
    if (!title || !*title) return true;
    for (const auto& t : TitleList(r))
        if (t == title) return true;
    return false;
}

bool WearingEquip(long long roleId)
{
    std::vector<DbItem> eq;
    if (!ItemStore::LoadEquips(roleId, eq)) return false;
    for (const auto& it : eq)
    {
        const int part = it.pos & ~ItemStore::kEquipFlag;
        // 与道具窗装备格一致：只有 2帽子/4项链/5武器/6衣服/10鞋子 是可见可右键脱下的；
        // 其余部位(1披风/3面具/7,8戒指/9挂件/11腰带/12护身符)在道具窗是隐藏的 1x1 格，
        // 玩家无法看到也无法点击卸下（例如 GM 神装套里的披风），不能拿它们来拦截转种族/转生。
        if (part == 2 || part == 4 || part == 5 || part == 6 || part == 10)
            return true;
    }
    return false;
}

// lua 数据库\角色.lua:59 门派技能
const char* kSchoolSkills[16][5] = {
    { "催眠咒", "瞌睡咒", "离魂咒", "迷魂醉", "百日眠" },
    { "反间之计", "情真意切", "谗言相加", "借刀杀人", "失心狂乱" },
    { "作茧自缚", "金蛇缠丝", "天罗地网", "作壁上观", "四面楚歌" },
    { "蛇蝎美人", "追魂迷香", "断肠烈散", "鹤顶红粉", "万毒攻心" },
    { "雷霆霹雳", "日照光华", "雷神怒击", "电闪雷鸣", "天诛地灭" },
    { "龙卷雨击", "龙腾水溅", "龙啸九天", "蛟龙出海", "九龙冰封" },
    { "飞砂走石", "乘风破浪", "太乙生风", "风雷涌动", "袖里乾坤" },
    { "地狱烈火", "天雷怒火", "三味真火", "烈火骄阳", "九阴纯火" },
    { "妖之魔力", "力神复苏", "狮王之怒", "兽王神力", "魔神附身" },
    { "夺命勾魂", "追神摄魄", "魔音摄心", "销魂蚀骨", "阎罗追命" },
    { "红袖添香", "莲步轻舞", "楚楚可怜", "魔神护体", "含情脉脉" },
    { "魔之飞步", "急速之魔", "魔神飞舞", "天外飞魔", "乾坤借速" },
    { "幽冥鬼火", "火影迷踪", "冥烟销骨", "落日熔金", "血海深仇" },
    { "麻沸散", "鬼失惊", "乱魂钉", "失心疯", "孟婆汤" },
    { "吸血水蛭", "六翅毒蝉", "啮骨抽髓", "血煞之蛊", "吸星大法" },
    { "幽怜魅影", "醉生梦死", "一曲销魂", "秦丝冰雾", "倩女幽魂" },
};

const char* kSchoolNames[16] = {
    "方寸山", "化生寺", "程府", "女儿村", "天宫", "龙宫", "五庄观", "普陀山",
    "魔王寨", "地府", "盘丝洞", "狮驼岭", "白骨洞", "阴都", "三尸派", "兰若寺",
};

int SchoolIndex(const std::string& name)
{
    for (int i = 0; i < 16; ++i)
        if (name == kSchoolNames[i]) return i;
    return -1;
}

long long ExpNeed1(int turn, long long level)
{
    const long long v = RoleExpNeed(turn, level);
    return v > 0 ? v : 0;
}
} // namespace

const ShapeDef* Shape(int shape)
{
    for (const auto& s : kShapes)
        if (s.shape == shape) return &s;
    return nullptr;
}

const char* RaceName(int race)
{
    switch (race)
    {
    case 1: return "人";
    case 2: return "魔";
    case 3: return "仙";
    case 4: return "鬼";
    default: return "";
    }
}

std::vector<int> AvatarsFor(int race, int sex, int turn)
{
    const int* arr = nullptr;
    int n = 0;
    if (race == 1 && sex == 1) { arr = kMaleHuman; n = 5; }
    else if (race == 1) { arr = kFemaleHuman; n = 5; }
    else if (race == 2 && sex == 1) { arr = kMaleDemon; n = 5; }
    else if (race == 2) { arr = kFemaleDemon; n = 5; }
    else if (race == 3 && sex == 1) { arr = kMaleImmortal; n = 5; }
    else if (race == 3) { arr = kFemaleImmortal; n = 5; }
    else if (race == 4 && sex == 1) { arr = kMaleGhost; n = 3; }
    else if (race == 4) { arr = kFemaleGhost; n = 3; }

    // lua 转生窗口:置角色数量(z)：z>=2 显示 5 个，否则 4 个（鬼族只有 3 个）
    int show = (turn >= 2) ? 5 : 4;
    if (n > show) n = show;
    std::vector<int> out;
    for (int i = 0; arr && i < n; ++i) out.push_back(arr[i]);
    return out;
}

std::string Check(const RoleInfo& role, int gender)
{
    (void)gender;   // 本工程无婚姻系统，性别校验跳过（与 lua 里 配偶=nil 等价）

    const int turn = (int)NumOf(role, "转生");
    if (turn >= 3) return "最高3转！";

    static const long long kNeed[3] = { 102, 122, 142 };   // _转生等级需求
    const long long lv = NumOf(role, "等级");
    if (lv < kNeed[turn]) return "等级未达到转生要求！";

    const long long rid = role.DBNum("id");
    if (WearingEquip(rid)) return "请先卸下人物装备！";

    // 任务禁止转生：本工程 QuestCatalog 无 禁止转生 字段，跳过
    // 组队：单机无队伍，跳过

    int race = (int)NumOf(role, "种族");
    if (race < 1 || race > 4) race = 1;
    if (!HasTitle(role, kTitleNeed[race])) return "请先获得10级别剧情称谓";
    if (turn >= 2 && !HasTitle(role, "火眼金睛")) return "请先获得14级别剧情称谓";

    const long long cap = SkillStore::ProfCap(turn);
    bool skillOk = false;
    for (int i = 0; i < 4 && !skillOk; ++i)
        skillOk = HasSkillProfFull(rid, kFifthSkill[race][i], cap);
    if (!skillOk) return "至少有一种技能学习到第五阶并且满熟练度";

    if (NumOf(role, "经验") < 0) return "必须把经验补为正数或通过降级弥补经验值";
    return "";
}

bool Process(RoleInfo& role, int shape, std::string* err)
{
    if (!role.HasData()) { if (err) *err = "角色数据为空"; return false; }

    const std::string why = Check(role);
    if (!why.empty()) { if (err) *err = why; return false; }

    const ShapeDef* nd = Shape(shape);
    if (!nd) { if (err) *err = "外形无效"; return false; }

    const long long rid = role.DBNum("id");
    const int oldTurn = (int)NumOf(role, "转生");
    const int oldRace = (int)NumOf(role, "种族");
    const int oldSex  = (int)NumOf(role, "性别");
    const int oldShape = (int)NumOf(role, "原形");

    static const long long kNewLv[3] = { 15, 15, 60 };    // 转生dj

    // lua: table.insert(self.转生记录, self.种族 * 1000 + self.性别)
    if (!role.data.Has("转生记录") || role.data["转生记录"].type != LuaValue::Type::Array)
        role.data.Set("转生记录", LuaValue::Arr());
    role.data["转生记录"].Add(LuaValue::Num(oldRace * 1000 + oldSex));

    const int newTurn = oldTurn + 1;
    const long long newLv = kNewLv[oldTurn];

    role.data.Set("转生", LuaValue::Num(newTurn));
    role.data.Set("等级", LuaValue::Num(newLv));
    role.data.Set("经验", LuaValue::Num(0));
    role.data.Set("外形", LuaValue::Num(shape));
    role.data.Set("头像", LuaValue::Num(shape));
    role.data.Set("原形", LuaValue::Num(shape));
    role.data.Set("种族", LuaValue::Num(nd->race));
    role.data.Set("性别", LuaValue::Num(nd->sex));

    // lua 门派技能转换：旧门派[g][i] → 新门派[g][i]（同门派组、同阶位）
    const ShapeDef* od = Shape(oldShape);
    if (od)
    {
        std::vector<SkillStore::Skill> all;
        if (!SkillStore::LoadAll(rid, all))
        {
            if (err) *err = "读技能表失败";
            return false;
        }
        for (int g = 0; g < 3; ++g)
        {
            const int oi = SchoolIndex(od->schools[g]);
            const int ni = SchoolIndex(nd->schools[g]);
            if (oi < 0 || ni < 0) continue;
            for (int i = 0; i < 5; ++i)
            {
                const std::string oldName = kSchoolSkills[oi][i];
                const std::string newName = kSchoolSkills[ni][i];
                bool has = false;
                for (const auto& s : all)
                    if (s.name == oldName) { has = true; break; }
                if (has) SkillStore::Rename(rid, oldName, newName, nullptr);
            }
        }
    }

    // lua 角色_人物洗点：四维 = 等级，潜力 = 等级*4 + 转生*60
    role.data.Set("根骨", LuaValue::Num(newLv));
    role.data.Set("灵性", LuaValue::Num(newLv));
    role.data.Set("力量", LuaValue::Num(newLv));
    role.data.Set("敏捷", LuaValue::Num(newLv));
    role.data.Set("潜力", LuaValue::Num(newLv * 4 + newTurn * 60));
    role.data.Set("最大经验", LuaValue::Num(ExpNeed1(newTurn, (int)newLv)));

    RoleRecalcStats(role, true, true);

    std::string saveErr;
    if (!RoleSaveData(role, &saveErr))
    {
        if (err) *err = "存档失败：" + saveErr;
        return false;
    }
    SaveRoleField(rid, "外形", (int64_t)shape);
    SaveRoleField(rid, "原形", (int64_t)shape);
    SaveRoleField(rid, "头像", (int64_t)shape);
    SaveRoleField(rid, "等级", (int64_t)newLv);
    SaveRoleField(rid, "转生", (int64_t)newTurn);
    SaveRoleField(rid, "性别", (int64_t)nd->sex);
    SaveRoleField(rid, "种族", (int64_t)nd->race);

    // 下一转的引导要重新触发（lua：1 转 122 级会再生成一个 转生任务1）
    if (role.data.Has("转生剧情") && role.data["转生剧情"].type == LuaValue::Type::Table)
        role.data["转生剧情"].Set("已引导", LuaValue::Bool(false));
    RoleSaveData(role, nullptr);

    Log("[REINC] 转生成功 rid=%lld 转生 %d→%d 外形=%d(%s) 等级=%lld 种族=%d 性别=%d\n",
        rid, oldTurn, newTurn, shape, nd->name, newLv, nd->race, nd->sex);
    return true;
}

std::string CheckRaceChange(const RoleInfo& role, int newSex)
{
    if (!role.HasData()) return "角色数据为空";
    const long long rid = role.DBNum("id");
    // lua 接口:换角色检测 —— 佩戴装备 / 组队 / 结婚改性别
    if (WearingEquip(rid)) return "请先卸下人物装备！";
    // 本工程单机无组队/婚姻系统，与 lua 中配偶为空时的行为一致
    (void)newSex;
    return std::string();
}

bool ChangeRace(RoleInfo& role, int race, int sex, int shape, std::string* err)
{
    if (err) err->clear();
    if (!role.HasData()) { if (err) *err = "角色数据为空"; return false; }
    const ShapeDef* nd = Shape(shape);
    if (!nd) { if (err) *err = "外形无效"; return false; }
    // 未指定种族/性别时以所选外形为准；指定了则校验一致
    if (race > 0 && nd->race != race)
    {
        if (err) *err = "所选外形与种族不符";
        return false;
    }
    if (sex > 0 && nd->sex != sex)
    {
        if (err) *err = "所选外形与性别不符";
        return false;
    }
    // lua 黄大仙.lua 菜单1：换角色检测() → 换角色处理(种族, 性别, 外形)
    const std::string why = CheckRaceChange(role, nd->sex);
    if (!why.empty()) { if (err) *err = why; return false; }

    const long long rid = role.DBNum("id");
    // 银子 以角色表列为准（数据 blob 里虽然有同名初始字段固定为 0，不能拿来判断）
    long long silver = role.DBNum("银子");
    {
        SQLiteDB db;
        if (db.Open(ResDbPath().c_str(), true))
        {
            SQLiteDB::Params p;
            p.push_back(rid);
            SQLiteDB::Rows rows;
            if (db.Query("SELECT 银子 FROM \"角色\" WHERE id = ?", p, rows) && !rows.empty())
            {
                auto it = rows[0].find(U("银子"));
                if (it != rows[0].end()) silver = SQLiteDB::ToInt(it->second);
            }
            db.Close();
        }
    }
    if (silver < 500000)
    {
        if (err) *err = "你身上的银两不足50W两！";
        return false;
    }
    const int oldShape = (int)NumOf(role, "原形");
    const long long lv = NumOf(role, "等级");
    const long long turn = NumOf(role, "转生");

    role.data.Set("银子", LuaValue::Num(silver - 500000));
    role.data.Set("外形", LuaValue::Num(shape));
    role.data.Set("头像", LuaValue::Num(shape));
    role.data.Set("原形", LuaValue::Num(shape));
    role.data.Set("种族", LuaValue::Num(nd->race));
    role.data.Set("性别", LuaValue::Num(nd->sex));

    // lua 门派技能转换：旧门派[g][i] → 新门派[g][i]（同门派组、同阶位）
    const ShapeDef* od = Shape(oldShape);
    if (od)
    {
        std::vector<SkillStore::Skill> all;
        if (!SkillStore::LoadAll(rid, all))
        {
            if (err) *err = "读技能表失败";
            return false;
        }
        for (int g = 0; g < 3; ++g)
        {
            const int oi = SchoolIndex(od->schools[g]);
            const int ni = SchoolIndex(nd->schools[g]);
            if (oi < 0 || ni < 0) continue;
            for (int i = 0; i < 5; ++i)
            {
                const std::string oldName = kSchoolSkills[oi][i];
                const std::string newName = kSchoolSkills[ni][i];
                bool has = false;
                for (const auto& s : all)
                    if (s.name == oldName) { has = true; break; }
                if (has) SkillStore::Rename(rid, oldName, newName, nullptr);
            }
        }
    }

    // lua 角色_人物洗点：四维 = 等级，潜力 = 等级*4 + 转生*60
    role.data.Set("根骨", LuaValue::Num(lv));
    role.data.Set("灵性", LuaValue::Num(lv));
    role.data.Set("力量", LuaValue::Num(lv));
    role.data.Set("敏捷", LuaValue::Num(lv));
    role.data.Set("潜力", LuaValue::Num(lv * 4 + turn * 60));
    RoleRecalcStats(role, true, true);

    std::string saveErr;
    if (!RoleSaveData(role, &saveErr))
    {
        if (err) *err = "存档失败：" + saveErr;
        return false;
    }
    SaveRoleField(rid, "银子", (int64_t)(silver - 500000));
    role.row[U("银子")] = (int64_t)(silver - 500000);
    SaveRoleField(rid, "外形", (int64_t)shape);
    SaveRoleField(rid, "原形", (int64_t)shape);
    SaveRoleField(rid, "头像", (int64_t)shape);
    SaveRoleField(rid, "种族", (int64_t)nd->race);
    SaveRoleField(rid, "性别", (int64_t)nd->sex);
    Log("[REINC] 转种族 rid=%lld → 外形=%d(%s) 种族=%d 性别=%d 消耗银子=500000 剩余=%lld\n",
        rid, shape, nd->name, nd->race, nd->sex, silver - 500000);
    return true;
}

int StoryProgress(const RoleInfo& role)
{
    if (role.data.type != LuaValue::Type::Table || !role.data.Has("转生剧情")) return 0;
    const LuaValue& st = role.data.AsTable().find("转生剧情")->second;
    if (st.type != LuaValue::Type::Table || !st.Has("进度")) return 0;
    const LuaValue& v = st.AsTable().find("进度")->second;
    return v.type == LuaValue::Type::Number ? (int)v.num : 0;
}

void SetStoryProgress(RoleInfo& role, int progress, bool save)
{
    if (role.data.type != LuaValue::Type::Table) role.data = LuaValue::Tab();
    if (!role.data.Has("转生剧情") || role.data["转生剧情"].type != LuaValue::Type::Table)
        role.data.Set("转生剧情", LuaValue::Tab());
    role.data["转生剧情"].Set("进度", LuaValue::Num(progress));
    if (save) RoleSaveData(role, nullptr);
    Log("[REINC] 转生剧情进度 → %d\n", progress);
}

bool StoryStarted(const RoleInfo& role)
{
    if (role.data.type != LuaValue::Type::Table || !role.data.Has("转生剧情")) return false;
    const LuaValue& st = role.data.AsTable().find("转生剧情")->second;
    if (st.type != LuaValue::Type::Table || !st.Has("已引导")) return false;
    const LuaValue& v = st.AsTable().find("已引导")->second;
    return v.type == LuaValue::Type::Bool ? v.b : (v.type == LuaValue::Type::Number && v.num != 0);
}

void MarkStoryStarted(RoleInfo& role)
{
    if (role.data.type != LuaValue::Type::Table) role.data = LuaValue::Tab();
    if (!role.data.Has("转生剧情") || role.data["转生剧情"].type != LuaValue::Type::Table)
        role.data.Set("转生剧情", LuaValue::Tab());
    role.data["转生剧情"].Set("已引导", LuaValue::Bool(true));
    RoleSaveData(role, nullptr);
}

bool BagCountAtLeast(long long roleId, const std::string& name, int count)
{
    std::vector<DbItem> bag;
    if (!ItemStore::LoadBag(roleId, bag)) return false;
    int n = 0;
    for (const auto& it : bag)
        if (it.name == name) n += it.count;
    return n >= count;
}

bool HasStoryItems(long long roleId)
{
    static const char* kNeed[3] = { "冥钞", "千年血参", "二十一味清目丸" };
    for (const char* n : kNeed)
        if (!BagCountAtLeast(roleId, n, 1)) return false;
    return true;
}

bool TakeStoryItems(long long roleId, std::string* err)
{    static const char* kNeed[3] = { "冥钞", "千年血参", "二十一味清目丸" };
    std::vector<DbItem> bag;
    if (!ItemStore::LoadBag(roleId, bag))
    {
        if (err) *err = "读物品失败";
        return false;
    }
    for (const char* need : kNeed)
    {
        bool done = false;
        for (const auto& it : bag)
        {
            if (it.name != need) continue;
            if (it.count <= 1) { ItemStore::Delete(it.nid); done = true; break; }
            ItemStore::UpdateCount(it.nid, it.count - 1);
            done = true;
            break;
        }
        if (!done)
        {
            if (err) *err = std::string("缺少") + need;
            return false;
        }
    }
    Log("[REINC] 转生三件物品各扣 1（rid=%lld）\n", roleId);
    return true;
}

const char* StoryText(int which)
{
    static const char kLine1[] =
        "孩子，你来了。世间生灵皆有#G清浊#W，自三 族降生后，原本纯净的#G清元#W和#G浊元#W会逐渐产生杂质，"
        "这种杂质便是业，也就是缠绕你心头的那一丝阴霾。若缠绕的业太多，生灵便会死亡，失去修为和记忆转世重生。"
        "但若你历劫成功，便可使#G清元#W与#G浊元#W的丹体不破，保留前生修为和记忆。待你经历诸般劫难后，再来找我吧。";
    static const char kLine2[] =
        "人生一世，草木一春。孩子，你可以选择重新来过。要投胎转世么?\n"
        "#R注意:转生完毕请立即重新进入游戏。\n"
        "menu\n"
        "1|好的，我做好准备了\n"
        "99|不，我还有心愿未了";
    static const char kLine3[] =
        "好孩子，忘川水苦涩难咽，你去找来#G冥钞#W，#G千年血参#W，#G二十一味清目丸#W，婆婆给你做碗好喝的汤。";

    switch (which)
    {
    case 1: return kLine1;
    case 2: return kLine2;
    case 3: return kLine3;
    default: return "";
    }
}

// ============================================================================
//  转生任务3（lua task\转生任务3.lua）—— 2 转 142 级那条线
//    状态：数据 转生剧情3 = { 进度, 对话进度, 已引导 }
// ============================================================================
static const char* kStory3Tab = "转生剧情3";

static const LuaValue* Story3Table(const RoleInfo& role)
{
    if (role.data.type != LuaValue::Type::Table || !role.data.Has(kStory3Tab)) return nullptr;
    const LuaValue& st = role.data.AsTable().find(kStory3Tab)->second;
    return (st.type == LuaValue::Type::Table) ? &st : nullptr;
}

static int Story3Field(const RoleInfo& role, const char* key)
{
    const LuaValue* st = Story3Table(role);
    if (!st || !st->Has(key)) return 0;
    const LuaValue& v = st->AsTable().find(key)->second;
    return v.type == LuaValue::Type::Number ? (int)v.num : 0;
}

static void Story3SetField(RoleInfo& role, const char* key, int val, bool save)
{
    if (role.data.type != LuaValue::Type::Table) role.data = LuaValue::Tab();
    if (!role.data.Has(kStory3Tab) || role.data[kStory3Tab].type != LuaValue::Type::Table)
        role.data.Set(kStory3Tab, LuaValue::Tab());
    role.data[kStory3Tab].Set(key, LuaValue::Num(val));
    if (save) RoleSaveData(role, nullptr);
}

int Story3Progress(const RoleInfo& role) { return Story3Field(role, "进度"); }

void SetStory3Progress(RoleInfo& role, int progress, bool save)
{
    Story3SetField(role, "进度", progress, false);
    if (save) RoleSaveData(role, nullptr);
    Log("[REINC3] 转生任务3进度 → %d\n", progress);
}

int Story3Talk(const RoleInfo& role) { return Story3Field(role, "对话进度"); }

void SetStory3Talk(RoleInfo& role, int talk, bool save)
{
    Story3SetField(role, "对话进度", talk, save);
}

bool Story3Started(const RoleInfo& role)
{
    const LuaValue* st = Story3Table(role);
    if (!st || !st->Has("已引导")) return false;
    const LuaValue& v = st->AsTable().find("已引导")->second;
    return v.type == LuaValue::Type::Bool ? v.b : (v.type == LuaValue::Type::Number && v.num != 0);
}

void MarkStory3Started(RoleInfo& role)
{
    if (role.data.type != LuaValue::Type::Table) role.data = LuaValue::Tab();
    if (!role.data.Has(kStory3Tab) || role.data[kStory3Tab].type != LuaValue::Type::Table)
        role.data.Set(kStory3Tab, LuaValue::Tab());
    role.data[kStory3Tab].Set("已引导", LuaValue::Bool(true));
    RoleSaveData(role, nullptr);
}

bool HasQuest3Items(long long roleId)
{
    static const char* kNeed[2] = { "生死符", "月光宝盒" };
    for (const char* n : kNeed)
        if (!BagCountAtLeast(roleId, n, 1)) return false;
    return true;
}

bool TakeQuest3Items(long long roleId, std::string* err)
{
    static const char* kNeed[2] = { "生死符", "月光宝盒" };
    std::vector<DbItem> bag;
    if (!ItemStore::LoadBag(roleId, bag))
    {
        if (err) *err = "读物品失败";
        return false;
    }
    for (const char* need : kNeed)
    {
        bool done = false;
        for (const auto& it : bag)
        {
            if (it.name != need || it.count <= 0) continue;
            if (it.count <= 1) ItemStore::Delete(it.nid);
            else                ItemStore::UpdateCount(it.nid, it.count - 1);
            done = true;
            break;
        }
        if (!done)
        {
            if (err) *err = std::string("缺少") + need;
            return false;
        }
    }
    Log("[REINC3] 生死符/月光宝盒各扣 1（rid=%lld）\n", roleId);
    return true;
}

const char* Story3Text(int which)
{
    static const char k1[] =
        "人生一世，草木一春。孩子，你可以选择重新来过。要投胎转世么?\n"
        "#R注意:转生完毕请立即重新进入游戏。\n"
        "menu\n"
        "1|好的，我做好准备了\n"
        "99|不，我还有心愿未了";
    static const char k2[] =
        "好孩子，找来月光宝盒和地藏王菩萨的生死符，婆婆就给你做碗汤喝，你就可以重新再来啦。";
    static const char k3[] =
        "你可是来取生死符的么?不过你来晚了，生死符昨夜被白骨山的罗刹女盗去了。"
        "能否打败他取回生死符就看你的造化了。";
    static const char k4[] = "臭贼！快将地藏王菩萨的生死符交出来心#47！";
    static const char k5[] = "有本事就从姑奶奶这里拿走#28！";
    static const char k6[] = "上仙果然法力高强#83，这生死符我就交给你了#17";
    static const char kMenu[] =
        "\nmenu\n1|仙子姐姐，借你的月光宝盒一用（500W两）\n99|我就是来看看你";
    switch (which)
    {
    case 1: return k1;
    case 2: return k2;
    case 3: return k3;
    case 4: return k4;
    case 5: return k5;
    case 6: return k6;
    case 7: return kMenu;
    default: return "";
    }
}

} // namespace Reincarn
