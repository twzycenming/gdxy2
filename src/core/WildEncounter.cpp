#include <vector>
#include "core/GameData.hpp"   // 运行时数据表（.inc 已改为从 data/tables/*.dat 装配）

#include "core/WildEncounter.hpp"

#include "core/MapLevelData.inc"      // 自动生成：地图等级 + 不可捕捉外形
#include "data/MonsterData.h"         // 野怪模板（来自 war\野怪.lua）
#include "core/DatabaseInit.hpp"      // LoadRole
#include "core/MoneySignal.hpp"       // 银子写库后通知界面重读
#include "core/MountStore.hpp"        // 坐骑经验/熟练（lua 野怪.lua:388-392）
#include "core/MapNameTable.hpp"       // 帮派采集要判断当前地图名（lua 野怪.lua:394）
#include "core/PetEgg.hpp"            // 元气蛋 添加血气（lua 野怪.lua:383）
#include "core/QuestStore.hpp"        // 日常_帮派任务 分类/位置
#include "core/ItemStore.hpp"        // 采集掉落入库
#include "core/RoleGrowth.hpp"        // RoleAddExp / RoleSaveData
#include "core/SummonStore.hpp"       // 参战召唤兽经验（lua 接口:添加任务经验）
#include "core/SQLiteDB.h"
#include "utils.hpp"

#include <cmath>

namespace
{

// 该外形是不是 lua 里的「不可捕捉」（war\野怪.lua 的 不可捕捉 = true）
bool IsNoCapture(int shape)
{
    for (int i = 0; i < kNoCaptureShapeCount; ++i)
        if (kNoCaptureShapes[i] == shape) return true;
    return false;
}

// 银子落库（同 lua 玩家:添加银子：角色表「银子」列 += N）
bool AddSilver(long long roleId, int silver)
{
    if (roleId <= 0 || silver <= 0) return false;
    SQLiteDB db;
    if (!db.Open(ResDbPath().c_str()))
    {
        Log("[WILD] 打开 game.db 失败：%s\n", db.LastError().c_str());
        return false;
    }
    const bool ok = db.Execute("UPDATE \"角色\" SET \"银子\" = \"银子\" + ? WHERE \"id\" = ?",
                               { (int64_t)silver, (int64_t)roleId });
    if (!ok) Log("[WILD] 写银子失败：%s\n", db.LastError().c_str());
    else     MoneySignal::Touch();
    db.Close();
    return ok;
}

}   // namespace

namespace WildEncounter
{

int MapLevel(int mapId)
{
    for (int i = 0; i < kMapLevelRowCount; ++i)
        if (kMapLevels[i].mapId == mapId) return kMapLevels[i].minLv;
    // 同 MonsterGroup：地图库里 101295/101299/101300 是长 id，跑图传进来的是归一化短 id
    if (mapId > 0 && mapId < 100000)
    {
        const int alt = mapId + 100000;
        for (int i = 0; i < kMapLevelRowCount; ++i)
            if (kMapLevels[i].mapId == alt) return kMapLevels[i].minLv;
    }
    return -1;
}

bool CanEncounter(int mapId)
{
    if (MapLevel(mapId) < 0) return false;          // 地图库里没有这张图
    const MonsterTpl* arr[64];
    return MonsterGroup(mapId, arr, 64) > 0;        // war\野怪.lua 里没有 _野怪[id] 的图不遇怪
}

int TeamSize(Rng& rng)
{
    int n = rng.Range(2, 3);                        // lua: n = math.random(2, 3)（非组队）
    if (n > 10) n = 10;
    return n;
}

WildPick PickOne(int mapId, Rng& rng)
{
    WildPick p;
    const MonsterTpl* arr[64];
    const int n = MonsterGroup(mapId, arr, 64);
    if (n <= 0) return p;

    const MonsterTpl* base = arr[rng.Range(0, n - 1)];   // lua _取怪物属性：math.random(#_野怪[id])
    p.tpl   = base;
    p.level = base->level;
    p.name  = base->name;

    const int 类型参数 = rng.Roll100();                   // lua math.random(100) → [1,100]
    if (类型参数 < 10)
    {
        p.name  = std::string(base->name) + "头领";
        p.leader = true;
        p.level += 10;
    }
    else if (类型参数 < 20)
    {
        if (!IsNoCapture(base->shape))
        {
            p.name = std::string(base->name) + "宝宝";
            p.baby = true;
            p.level = 0;                                 // lua t.等级 = 0
        }
    }
    if (!IsNoCapture(base->shape) && !p.leader)
        p.capturable = true;                             // lua 可以捕捉 = true
    return p;
}

int SilverReward(int mapId)
{
    int lv = MapLevel(mapId);
    if (lv < 0) lv = 0;
    return (int)std::floor(lv * 13.0);                   // lua math.floor(dj * 13)
}

int ExpReward(int mapId)
{
    int lv = MapLevel(mapId);
    if (lv < 0) lv = 0;
    return (int)std::floor(lv * 29.0);                   // lua math.floor(dj * 29)
}

bool SettleWin(long long roleId, int mapId, int* silver, int* exp, int* leveled,
               std::string* hatchNote, std::vector<std::string>* outLines)
{
    const int s = SilverReward(mapId);
    const int e = ExpReward(mapId);
    if (silver) *silver = s;
    if (exp) *exp = e;
    if (leveled) *leveled = 0;

    if (roleId <= 0) return false;

    if (s > 0 && AddSilver(roleId, s))
    {
        // lua 接口:添加银子 → rpc:提示窗口('#Y你获得了#R'..n..'#Y两银子')
        if (outLines)
        {
            char b[96];
            std::snprintf(b, sizeof b, "#Y你获得了#R%d#Y两银子", s);
            outLines->push_back(b);
        }
    }

    // 经验入存档：lua 接口:添加任务经验 → 接口:添加经验（累加 + 逐级升级）
    RoleInfo r;
    const bool roleOk = LoadRole(roleId, r);
    if (e > 0 && !roleOk)
    {
        Log("[WILD] 读角色 %lld 失败，经验没落库\n", roleId);
        return false;
    }
    // 等级以「数据」blob 为准（缺了才回落到列）
    auto LvOf = [](RoleInfo& ri) {
        long long v = ri.DataNum("等级");
        return v > 0 ? v : ri.DBNum("等级");
    };
    long long before = 0, after = 0;
    bool expOk = false;
    if (roleOk)
    {
        before = LvOf(r);
        if (e > 0)
        {
            expOk = RoleAddExp(r, e);          // lua 接口:添加经验：到上限 return false（不弹窗）
            RoleSaveData(r, nullptr);
        }
        after = LvOf(r);
        if (leveled) *leveled = (int)(after - before);
        if (e > 0 && expOk && outLines)
        {
            // lua 接口:添加经验 → rpc:提示窗口('#Y你获得了#R'..n..'#Y点经验')
            char b[96];
            std::snprintf(b, sizeof b, "#Y你获得了#R%d#Y点经验", e);
            outLines->push_back(b);
        }
    }

    // lua war\野怪.lua:382 添加任务经验(floor(dj*29)) →
    //   接口:添加任务经验 里还有 参战召唤兽 1.5 倍 + 内丹 1.5 倍（对象\召唤\接口.lua:172/221）
    if (e > 0 && roleOk)
    {
        std::string summonName;
        int summonLevels = 0;
        if (SummonStore::GrantBattleExp(roleId, e, 1.5,
                                        r.DataNum("等级"), (int)r.DataNum("转生"),
                                        &summonName, &summonLevels, outLines) &&
            !summonName.empty())
            Log("[WILD] 参战召唤兽 %s +%lld 经验（升%d级）\n",
                summonName.c_str(), (long long)std::floor((double)e * 1.5), summonLevels);
    }

    // lua war\野怪.lua:383 添加血气：背包里有元气蛋 → 血气 +1，满 100 自动孵化
    if (roleOk)
    {
        const PetEgg::Tick egg = PetEgg::AddBlood(r, roleId);
        if (hatchNote && !egg.note.empty()) *hatchNote = egg.note;
        else if (hatchNote) hatchNote->clear();
    }

    // lua war\野怪.lua:387-392 坐骑相关：乘骑中的坐骑 +2 经验、+2 技能熟练
    {
        std::vector<MountStore::Mount> mounts;
        if (MountStore::LoadAll(roleId, (int)r.DataNum("种族"), mounts))
            for (const auto& m : mounts)
                if (m.riding)
                {
                    MountStore::AddExp(roleId, m.nid, 2, nullptr);
                    MountStore::AddProficiency(roleId, m.nid, 2, nullptr);
                    Log("[WILD] 坐骑 %s +2 经验 / +2 熟练\n", m.name.c_str());
                    break;
                }
    }

    // lua war\野怪.lua:393-402 帮派采集：日常_帮派任务 分类==9 且所在地图对得上
    //   青灵草/傲来国、血色茶花/地狱迷宫一~四层、千年寒冰/北俱芦洲 → 25% 掉 1 个
    if (roleOk)
    {
        LuaValue q;
        if (QuestStore::ReadData(roleId, "日常_帮派任务", &q) &&
            q.type == LuaValue::Type::Table &&
            q.Has(U("分类")) && q[U("分类")].num == 9 && q.Has(U("位置")))
        {
            const std::string want = q[U("位置")].type == LuaValue::Type::String
                                   ? q[U("位置")].str : std::string();
            const std::string mn = MapNameTable::NameOf(mapId);
            const bool here =
                (want == "青灵草"   && mn == "傲来国") ||
                (want == "血色茶花" && (mn == "地狱迷宫一层" || mn == "地狱迷宫二层" ||
                                       mn == "地狱迷宫三层" || mn == "地狱迷宫四层")) ||
                (want == "千年寒冰" && mn == "北俱芦洲");
            if (here && (rand() % 100 + 1) <= 25)
            {
                const std::string err = ItemStore::AddNamed(roleId, want, 1);
                if (err.empty())
                {
                    // lua 接口:添加物品（数量 1 → '#Y你获得了#G'..(原名 or 名称)）
                    if (outLines) outLines->push_back("#Y你获得了#G" + want);
                    Log("[WILD] 帮派采集掉落 %s×1\n", want.c_str());
                }
                else             Log("[WILD] 帮派采集掉落 %s 失败：%s\n", want.c_str(), err.c_str());
            }
        }
    }

    Log("[WILD] 经验入存档 角色%lld +%d 经验（Lv %lld → %lld，当前经验 %lld）\n",
        roleId, e, before, after, r.DataNum("经验"));
    return true;
}

} // namespace WildEncounter
