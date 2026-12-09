#include "core/TaskReward.hpp"

#include "core/DatabaseInit.hpp"
#include "core/MoneySignal.hpp"
#include "core/SQLiteDB.h"
#include "core/QuestStore.hpp"
#include "core/TaskBuff.hpp"
#include "core/TaskDaily.hpp"
#include "core/TaskMonster.hpp"
#include "utils.hpp"
#include "war/Inventory.h"

#include <cstdlib>

namespace
{

// "scripts/task/打海盗.lua" → "打海盗"（lua 任务名就是脚本名去掉目录与后缀）
std::string QuestNameOf(const std::string& scriptPath)
{
    std::string s = scriptPath;
    size_t slash = s.find_last_of("/\\");
    if (slash != std::string::npos) s = s.substr(slash + 1);
    if (s.size() > 4 && s.compare(s.size() - 4, 4, ".lua") == 0)
        s = s.substr(0, s.size() - 4);
    return s;
}

// lua 玩家:添加银子(N) → 角色表「银子」列（背包窗口读的就是这一列）
bool AddSilverImpl(long long roleId, int silver)
{
    if (roleId <= 0 || silver <= 0) return false;
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        Log("[TASKREWARD] 打开 game.db 失败：%s\n", db.LastError().c_str());
        return false;
    }
    if (!db.Execute("UPDATE \"角色\" SET \"银子\" = \"银子\" + ? WHERE \"id\" = ?",
                    { (int64_t)silver, (int64_t)roleId }))
    {
        Log("[TASKREWARD] 写银子失败：%s\n", db.LastError().c_str());
        return false;
    }
    MoneySignal::Touch();   // 界面视图下一帧重读银子
    return true;
}

}   // namespace

namespace TaskReward
{

bool AddSilver(long long roleId, int silver) { return AddSilverImpl(roleId, silver); }

bool Settle(long long roleId, const std::string& scriptPath, int playerLevel, Result* out,
            const RoleInfo* role, bool isCaptain)
{
    Result local;
    Result* r = out ? out : &local;
    *r = Result();

    if (scriptPath.empty()) return false;

    // ---- 掉落：lua for i,v in ipairs(_掉落): if math.random(100) <= v.几率 then 添加物品; break ----
    int dn = 0;
    const TaskDropItem* drops = TaskMonster::DropsForScript(scriptPath.c_str(), &dn);
    for (int i = 0; i < dn; ++i)
    {
        if ((rand() % 100) < drops[i].rate)     // lua 用 <=，这里等价取整即可
        {
            std::string err = Inventory::Get().AddNamed(drops[i].name, drops[i].qty);
            if (err.empty())
            {
                char buf[128];
                snprintf(buf, sizeof buf, "%s×%d", drops[i].name, drops[i].qty);
                r->items.push_back(buf);
                Log("[TASKREWARD] 掉落 %s×%d（几率%d%%）\n", drops[i].name, drops[i].qty, drops[i].rate);
            }
            else
            {
                Log("[TASKREWARD] 掉落入库失败 %s：%s\n", drops[i].name, err.c_str());
            }
            break;                               // 命中就 break（lua 同款）
        }
    }

    // ---- 银子 / 经验 ----
    int silver = 0, expFlat = 0, expPerLv = 0;
    const int mul = TaskBuff::ExpMultiplier(roleId);

    // ① 六个「日常打怪」活动：lua 掉落包是 (基数 + 等级*每级) * (1 + 本轮次数*系数)，
    //    还有等级区间限制与队长专属符，走 TaskDaily 的公式
    if (const TaskDaily::Def* dd = TaskDaily::FindByScript(scriptPath))
    {
        if (role)
        {
            const TaskDaily::Reward dw = TaskDaily::Calc(*role, *dd, isCaptain);
            if (dw.noRoleExp)
            {
                // lua 在区间外是 `添加参战召唤兽经验(经验) 后 return`：
                //   经验要留着给召唤兽（1.0 倍），人物经验/银子/活力一律不发
                r->note = dw.note;
                r->noRoleExp = true;
                r->expGain = (int)dw.exp;
                r->silver = 0;
                r->huoli = 0;
                Log("[TASKREWARD] %s 等级区间外：%s（只给召唤兽 %d 经验）\n",
                    dd->quest, dw.note.c_str(), r->expGain);
            }
            else
            {
                if (dw.silver > 0 && AddSilver(roleId, dw.silver)) r->silver = dw.silver;
                r->expGain = (int)dw.exp;
                r->huoli = dw.huoli;
                if (!dw.item.empty())
                {
                    if (Inventory::Get().AddNamed(dw.item, 1).empty())
                    {
                        r->items.push_back(dw.item + "×1");
                        Log("[TASKREWARD] 队长符 %s×1\n", dw.item.c_str());
                    }
                }
                Log("[TASKREWARD] %s 第%d轮：经验%d 银子%d 活力%d\n",
                    dd->quest, dw.count, r->expGain, r->silver, dw.huoli);
            }
        }
    }
    // ② 其余脚本（打海盗 等）：静态银两/经验口径
    else if (TaskMonster::CoinForScript(scriptPath.c_str(), &silver, &expFlat, &expPerLv))
    {
        if (silver > 0 && AddSilver(roleId, silver))
            r->silver = silver;

        // 经验：lua 玩家.等级*N（等级 0 兜 1）
        int lv = playerLevel > 0 ? playerLevel : 1;
        r->expGain = (expPerLv > 0) ? expPerLv * lv : expFlat;
    }

    // BUFF 经验倍率：lua buff\双倍时间.lua / 五倍时间.lua 挂在角色身上，
    // 结算时把最终经验 ×2 / ×5（两者同时有效取最大）
    if (mul > 1 && r->expGain > 0)
    {
        const int before = r->expGain;
        r->expGain *= mul;
        Log("[TASKREWARD] BUFF 经验 ×%d：%d → %d\n", mul, before, r->expGain);
    }

    // ---- 任务完成：lua self.来源:完成(玩家) → 任务:删除() ----
    std::string questName = QuestNameOf(scriptPath);
    if (roleId > 0 && !questName.empty() && QuestStore::HasQuest(roleId, questName))
    {
        if (QuestStore::DeleteQuest(roleId, questName))
        {
            r->questName = questName;
            r->questDone = true;
            Log("[TASKREWARD] 任务完成并移除：%s\n", questName.c_str());
        }
    }

    Log("[TASKREWARD] 结算 %s → 银子%d 经验%d 物品%d 任务%s\n",
        scriptPath.c_str(), r->silver, r->expGain, (int)r->items.size(),
        r->questDone ? r->questName.c_str() : "（无）");
    return true;
}

} // namespace TaskReward
