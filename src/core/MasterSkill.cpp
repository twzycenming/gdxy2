#include "core/MasterSkill.hpp"

#include <cstdio>
#include <random>
#include <string>

#include "core/ActivityLimit.hpp"
#include "core/DatabaseInit.hpp"
#include "core/NpcCare.hpp"      // SpendShiGong（先师贡后银子）
#include "core/RoleGrowth.hpp"   // RoleSaveData
#include "core/SkillStore.hpp"
#include "utils.hpp"

namespace MasterSkill
{

// 表由 tools 从 lua 直出：src/core/MasterSkillTable.inc
#include "core/MasterSkillTable.inc"

namespace
{
// lua 添加技能 的熟练度：师傅教一次 = 1（玩家:添加技能(r,1)）
const long long kLearnProf = 1;
// 掌门请教绝技：+240（lua 第 67 行固定传 240，320 只出现在提示文案里）
const long long kPracticeProf = 240;
} // namespace

int Count() { return kMasterSkillRowCount; }

const MasterSkillRec* At(int i)
{
    if (i < 0 || i >= kMasterSkillRowCount) return nullptr;
    return &kMasterSkillRows[i];
}

const MasterSkillRec* Find(const std::string& script)
{
    for (int i = 0; i < kMasterSkillRowCount; ++i)
        if (script == kMasterSkillRows[i].script) return &kMasterSkillRows[i];
    return nullptr;
}

std::string NextSkill(long long roleId, const std::string& script)
{
    const MasterSkillRec* r = Find(script);
    if (!r || r->leader) return "";
    for (int i = 0; i < 5; ++i)
    {
        const char* name = r->skills[i];
        if (!name || !*name) continue;
        if (!SkillStore::Has(roleId, name)) return std::string(name);
    }
    return "";   // lua 技能选项 返回 nil = 全会
}

std::string LeaderMenu(const std::string& script)
{
    const MasterSkillRec* r = Find(script);
    if (!r || !r->leader) return "";
    std::string menu;
    for (int i = 0; i < 5; ++i)
    {
        char line[256];
        // lua: #列表+1 .. '|' .. '请掌门亲自指点' .. _smjn[i] .. '(需师门贡献' .. _qjxh[i] .. ')'
        std::snprintf(line, sizeof line, "%d|请掌门亲自指点%s(需师门贡献%d)",
                      i + 1, r->skills[i], r->costs[i]);
        menu += line;
        if (i < 4) menu += "\n";
    }
    return menu;
}

bool Learn(long long roleId, const std::string& script, std::string* outName, std::string* err)
{
    const std::string name = NextSkill(roleId, script);
    if (name.empty())
    {
        Log("[MASTER] 学技能：%s 已学会全部师门技能\n", script.c_str());
        return false;
    }

    std::string e;
    bool added = false;
    if (!SkillStore::Add(roleId, name, kLearnProf, &e, &added))
    {
        if (err) *err = e;
        Log("[MASTER] 添加技能失败 %s：%s\n", name.c_str(), e.c_str());
        return false;
    }
    if (outName) *outName = name;
    Log("[MASTER] %s 学会 %s（熟练度 %lld，新增=%d）\n",
        script.c_str(), name.c_str(), kLearnProf, (int)added);
    return true;
}

bool Practice(RoleInfo& role, long long roleId, const std::string& script, int idx,
              std::string* outMsg, std::string* outPopup, std::string* err)
{
    const MasterSkillRec* r = Find(script);
    if (!r || !r->leader || idx < 1 || idx > 5)
    {
        if (err) *err = "不是掌门或选项越界";
        return false;
    }
    const int i = idx - 1;
    const long long price = r->costs[i];

    // lua 62-68：先扣师贡，成功后才加熟练度；lua 的 if 没有 else —— 扣不动就什么都不提示
    std::string popup;
    if (!NpcCare::SpendShiGong(role, price, &popup))
    {
        if (err) *err = "师门贡献不足（需要 " + std::to_string(price) + "，lua 此处无提示）";
        if (outMsg) outMsg->clear();
        if (outPopup) outPopup->clear();
        return false;
    }

    const int turn = (int)role.DBNum("转生");
    // lua 63-67：基础奖励 = 240，10% 概率把 基础奖励 改成 320——
    // 但第 67 行真正落库时写的是 `玩家:添加技能熟练度(_smjn[i], 240)`，
    // 即 lua 实际永远只加 240（320 只体现在「人品爆发」的提示文案里）。
    // 1:1 对齐 ⇒ 固定 +240，10% 只多弹一条提示。
    const long long add = kPracticeProf;
    {
        static std::random_device rd;
        static std::mt19937 gen(rd());
        if ((gen() % 100) < 10)   // lua math.random(100) <= 10
            popup += "\n#Y恭喜你人品爆发,获得80点额外熟练度";
    }
    const long long prof = SkillStore::AddProficiency(roleId, r->skills[i], add,
                                                     SkillStore::ProfCap(turn));
    Log("[MASTER] %s 请教绝技 %s 师贡%lld 熟练度+%lld → 当前%lld\n",
        script.c_str(), r->skills[i], price, add, prof);

    // lua 接口:添加技能熟练度 —— 只有「遍历技能」里找到同名那一行，才会弹
    //   '#Y 你的技能'..名称..'熟练度提升了'..数量..'点！'（没这个技能就静默）
    if (prof >= 0)
        popup += "\n#Y 你的技能" + std::string(r->skills[i]) + "熟练度提升了" +
                 std::to_string(add) + "点！";
    if (outMsg) outMsg->clear();   // lua 这条链路只弹提示窗口，不写聊天
    if (outPopup) *outPopup = popup;
    return true;
}

bool LeaderWork(RoleInfo& role, long long roleId, std::string* outPopup, std::string* err)
{
    // lua 掌门 46-59：
    //   if 取活动限制次数('掌门打工') < 3 then
    //       if 玩家.体力 >= 30 then 体力 -= 30; 添加师贡(1000000); 增加活动限制次数('掌门打工')
    //       else 提示窗口('#Y你的体力不足30') end
    //   else 提示窗口('#Y今天你已经太累了,明天再来吧') end
    if (!role.HasData()) { if (err) *err = "角色数据为空"; return false; }

    std::string popup;
    if (ActivityUsed(role, "掌门打工") >= 3)
    {
        popup = "#Y今天你已经太累了,明天再来吧";
        if (outPopup) *outPopup = popup;
        Log("[MASTER] 掌门打工：今日次数已满\n");
        return false;
    }

    long long stamina = role.DataNumDefault("体力", 90);
    if (stamina < 30)
    {
        popup = "#Y你的体力不足30";
        if (outPopup) *outPopup = popup;
        Log("[MASTER] 掌门打工：体力不足（%lld）\n", stamina);
        return false;
    }

    role.data.Set("体力", LuaValue::Num(stamina - 30));
    role.data.Set("师贡", LuaValue::Num(role.DataNumDefault("师贡", 0) + 1000000));
    const int used = ActivityBump(role, "掌门打工");
    RoleSaveData(role, nullptr);

    // lua 接口:添加师贡 —— '#Y你获得了#R'..n..'#Y师贡'
    popup = "#Y你获得了#R1000000#Y师贡";
    if (outPopup) *outPopup = popup;
    Log("[MASTER] 掌门打工 体力 %lld→%lld 师贡+1000000（今日第 %d 次）\n",
        stamina, stamina - 30, used);
    return true;
}

} // namespace MasterSkill
