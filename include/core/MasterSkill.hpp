#pragma once
// ============================================================================
//  MasterSkill.hpp -- 师门「学技能 / 请教绝技」的静态表 + 运行期逻辑
//
//  原典：
//    lua\scripts-Server配置\npc\师傅\<门派师傅>.lua
//      NPC菜单(玩家, i):
//        i=='1' → local r = self:技能选项(玩家)
//                 if r then return "你进入门派也有一些日子了,学习一下新技能吧！\nmenu\n5|" .. r
//                 else    return "你已经学会了所有门派技能" end
//        i=='5' → local r = self:技能选项(玩家)
//                 if r then 玩家:添加技能(r, 1); 玩家:常规提示("#Y你学会了#G"..r) end
//      技能选项(玩家) = _smjn 里第一个「玩家还没学」的技能
//
//    lua\scripts-Server配置\npc\掌门\<门派掌门>.lua
//      NPC菜单(玩家, i):
//        i=='向掌门请教绝技' → 技能选项(玩家) 返回 5 行
//             "1|请掌门亲自指点<技能>(需师门贡献<价>)"
//        i=='1'..'5' → if 玩家:扣除师贡(_qjxh[i]) then
//                         熟练度 +240（10% 概率 +320 并 提示窗口「恭喜你人品爆发…」）
//                       end
//
//  技能列表与价格由 tools 生成到 src\core\MasterSkillTable.inc（勿手改）。
//  扣师贡口径照 lua 对象\角色\交易.lua:371 角色_扣除师贡：先扣师贡，不够的部分从银子补。
// ============================================================================

#include <string>

struct RoleInfo;

namespace MasterSkill
{
    // 一条师傅/掌门记录（字段顺序与 MasterSkillTable.inc 一致）
    struct MasterSkillRec
    {
        const char* script;      // npc/师傅/xxx.lua | npc/掌门/xxx.lua
        int         leader;      // 0 = 师傅（学技能） 1 = 掌门（请教绝技）
        const char* skills[5];   // _smjn
        int         costs[5];    // _qjxh（仅掌门，师傅为 0）
    };

    int  Count();
    const MasterSkillRec* At(int i);
    const MasterSkillRec* Find(const std::string& script);   // 不是师傅/掌门返回 nullptr

    // 师傅：_smjn 里第一个还没学的技能名；全学会返回 ""
    std::string NextSkill(long long roleId, const std::string& script);

    // 掌门：请教绝技的 5 行菜单文本（含 "1|" 前缀；调用方补正文）
    std::string LeaderMenu(const std::string& script);

    // 师傅点 5|：玩家:添加技能(r, 1)。outName = 学会的技能名；返回 false = 已全会/失败
    bool Learn(long long roleId, const std::string& script, std::string* outName,
               std::string* err = nullptr);

    // 掌门点 1..5：扣师贡 + 加熟练度。
    //   outMsg   = 给聊天/提示的文案（"#Y你学会了…" 那类，可为空）
    //   outPopup = 需要弹 提示窗口 的文案（10% 人品爆发那条，可为空）
    //   返回 false：师贡不足（msg 里是 "#Y你的师门贡献不够…"）
    bool Practice(RoleInfo& role, long long roleId, const std::string& script, int idx,
                  std::string* outMsg, std::string* outPopup, std::string* err = nullptr);

    // 掌门「为掌门打工」：每日 3 次；体力 >= 30 → 扣 30、+1000000 师贡、次数 +1
    //   outPopup = 提示窗口文案（体力不足 / 今日已满 / 获得师贡）
    bool LeaderWork(RoleInfo& role, long long roleId, std::string* outPopup,
                    std::string* err = nullptr);
} // namespace MasterSkill
