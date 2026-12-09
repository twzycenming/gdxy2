#include "core/ChallengeNpc.hpp"

#include <cstring>

#include "core/ActivityLimit.hpp"
#include "core/DatabaseInit.hpp"

namespace
{

// 11 份脚本的 key / 门槛 / 倍率，全部照 lua 原文（含复制粘贴出来的共用 key）
const ChallengeNpc::Def kDefs[] = {
    // lua npc\大唐境内\火德星君.lua:45   >=1 → 每天 1 次；和 水德/李靖/白虎 共用「水德星君」
    { "scripts/war/战斗_火德星君.lua",  "水德星君", 1, false, false, 2.25 },
    // lua npc\大唐边境\五指山\水德星君.lua:45  >=1
    { "scripts/war/战斗_水德星君.lua",  "水德星君", 1, false, false, 2.25 },
    // lua npc\长安\白虎七宿.lua:45  >=1，也是「水德星君」
    { "scripts/war/战斗_白虎七宿.lua",  "水德星君", 1, false, false, 2.25 },
    // lua npc\洛阳城\天王李靖.lua:62  >=5 → 每天 5 次；兽只 ×1.5（脚本只传了 经验）
    { "scripts/war/战斗_天王李靖.lua",  "水德星君", 5, false, false, 1.5  },
    // 孔庙四将 + 长孙无忌：`>1` → 每天 2 次（lua 的门禁写小了 1）
    { "scripts/war/战斗_程咬金.lua",    "程咬金",   2, false, false, 2.25 },
    { "scripts/war/战斗_房玄龄.lua",    "房玄龄",   2, false, false, 2.25 },
    { "scripts/war/战斗_胡敬德.lua",    "胡敬德",   2, false, false, 2.25 },
    { "scripts/war/战斗_秦琼.lua",      "秦琼",     2, false, false, 2.25 },
    { "scripts/war/战斗_长孙无忌.lua",  "长孙无忌", 2, false, false, 2.25 },
    // lua npc\长安\长安城东\奎木狼.lua:45  >=1
    { "scripts/war/战斗_奎木狼.lua",    "奎木狼",   1, false, false, 2.25 },
    // lua npc\长安\长安城东\李白.lua:52 经验不受限；第 56 行才判 `>10`，只卡掉落物
    { "scripts/war/李白.lua",           "李白",     0, true,  true,  2.25 },
};

long long LevelOf(const RoleInfo& role)
{
    long long lv = role.DataNumDefault("等级", 0);
    if (lv <= 0) lv = role.DBNum("等级");
    return lv > 0 ? lv : 1;
}

}   // namespace

namespace ChallengeNpc
{

const Def* All(int* outN)
{
    if (outN) *outN = (int)(sizeof(kDefs) / sizeof(kDefs[0]));
    return kDefs;
}

const Def* FindByWar(const std::string& war)
{
    for (const auto& d : kDefs)
        if (war == d.war) return &d;
    return nullptr;
}

Result Eval(RoleInfo& role, const std::string& war)
{
    Result r;
    const Def* d = FindByWar(war);
    if (!d) return r;
    r.matched = true;
    r.limitKey = d->limitKey ? d->limitKey : "";
    r.summonRate = d->summonRate;
    r.used = ActivityUsed(role, r.limitKey);        // 内部会处理跨日清零
    r.exp = 7500 * LevelOf(role);                    // 50000*(等级*0.15)

    if (d->expFirst)
    {
        // 李白：经验照发；只有掉落物受 `>10`
        r.allowed = true;
        r.bump = (r.used <= 10);
        r.rollDrop = r.bump;
        return r;
    }
    if (d->blockAt > 0 && r.used >= d->blockAt)
    {
        r.allowed = false;
        r.bump = false;
        return r;
    }
    r.allowed = true;
    r.bump = true;
    return r;
}

}   // namespace ChallengeNpc
