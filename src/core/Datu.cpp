#include "core/Datu.hpp"
#include "core/QuestStore.hpp"
#include "core/MapNameTable.hpp"
#include "core/MapUtil.hpp"
#include "map/gdmap.hpp"

#include <cstdlib>
#include <ctime>
#include <string>

namespace
{
    // lua 任务: 里 `local _地图 = {1208,1213,1193,1110}` (打图任务.lua:62)
    const int kMapPool[] = { 1208, 1213, 1193, 1110 };
    const int kMapPoolCount = 4;

    // lua `取随机名称()` 取自服务端随机名库，本工程没有那份表，
    // 用一个同语义的固定池（名字风格与 lua 一致：NPC 对话里自称"我"的逃犯）
    const char* kNamePool[] = { "江洋大盗", "独眼龙", "草上飞", "黑风煞", "刀疤强" };
    const int kNamePoolCount = 5;

    long long Now()
    {
        return (long long)time(nullptr);
    }
}

namespace Datu
{
    const char* kQuestName = "日常_打图任务";
    const char* kItemName  = "藏宝图";
    const int   kItemId    = 5084;
    const int   kShape     = 2044;
    const int   kMateShape = 2045;
    const int   kTtlSeconds = 1800;

    bool Active(long long roleId)
    {
        return QuestStore::HasQuest(roleId, kQuestName);
    }

    bool Load(long long roleId, Spawn* out)
    {
        if (!out) return false;
        QuestStore::MonsterInfo mi;
        if (!QuestStore::GetMonsterInfo(roleId, kQuestName, &mi) || !mi.valid)
            return false;
        out->mapId    = mi.mapId;
        out->gx       = mi.gx;
        out->gy       = mi.gy;
        out->name     = mi.name;
        out->loc      = mi.loc;
        out->expireAt = mi.expireAt;
        out->valid    = true;
        return true;
    }

    bool Prepare(long long roleId, Spawn* out, std::string* err)
    {
        if (Active(roleId))
        {
            if (err) *err = "已经在捉拿逃犯了";
            return false;
        }
        // lua: 取随机地图(_地图) → 地图:取随机坐标()
        // 地图:取随机坐标() 先按顶部行找可走格，对外返回 (x, 高度 - y) 底边坐标。
        int idx = rand() % kMapPoolCount;
        const int mapId = kMapPool[idx];
        const std::string mapName = MapNameTable::NameOf(mapId);

        int gx = 0, gy = 0;   // gx = 列，gy = lua 底边行
        GDMap tmp;
        tmp.init(MapPathById(mapId), nullptr);
        if (tmp.width > 0 && tmp.height > 0)
        {
            const int cols = tmp.width / 20, rows = tmp.height / 20;
            for (int t = 0; t < 400 && gx == 0; ++t)
            {
                const int mgx = (cols > 16) ? 8 : 3;
                const int mgy = (rows > 16) ? 8 : 3;
                const int spanX = (cols > 2 * mgx) ? cols - 2 * mgx : 1;
                const int spanY = (rows > 2 * mgy) ? rows - 2 * mgy : 1;
                const int cx = mgx + rand() % spanX;
                const int cy = mgy + rand() % spanY;   // 顶部行
                if (tmp.astar_has_point(cy * 1000 + cx)) continue;
                if (tmp.IsCellObscured(cx, cy)) continue;
                gx = cx;
                gy = rows - cy;                        // 翻成 lua 底边坐标
            }
        }
        if (gx <= 0 || gy <= 0)
        {
            // 地图读失败/找不到可走点时的兜底：仍按 lua 底边口径给出正值
            gx = 20 + rand() % 120;
            gy = 20 + rand() % 120;
        }
        const std::string name = kNamePool[rand() % kNamePoolCount];
        char loc[128];
        snprintf(loc, sizeof(loc), "%s(%d,%d)", mapName.c_str(), gx, gy);

        QuestStore::MonsterInfo mi;
        mi.mapId    = mapId;
        mi.gx       = gx;
        mi.gy       = gy;
        mi.loc      = loc;
        mi.name     = name;
        mi.expireAt = Now() + kTtlSeconds;
        mi.valid    = true;

        if (!QuestStore::AddQuest(roleId, kQuestName, err, 1))
            return false;
        if (!QuestStore::SetMonsterInfo(roleId, kQuestName, mi))
        {
            QuestStore::DeleteQuest(roleId, kQuestName);
            if (err) *err = "任务怪信息写入失败";
            return false;
        }
        if (out)
        {
            out->mapId    = mapId;
            out->gx       = gx;
            out->gy       = gy;
            out->name     = name;
            out->loc      = loc;
            out->expireAt = mi.expireAt;
            out->valid    = true;
        }
        return true;
    }

    std::string DetailText(long long roleId)
    {
        Spawn sp;
        if (!Load(roleId, &sp))
            return std::string();
        const long long left = sp.expireAt - Now();
        if (left <= 0)
        {
            // lua: '由于行动迟缓，#Y%s#W已经逃之夭夭了。'
            char buf[160];
            snprintf(buf, sizeof(buf), "由于行动迟缓，#Y%s#W已经逃之夭夭了。", sp.name.c_str());
            return buf;
        }
        // lua 任务取详情: '#Y任务目的:#r#W前往#Y%s#W场景，捉拿#u#G#m({%s,%s,%s})%s#m#u#W#r(剩余#R%d#W分钟)'
        //   参数 lua 原样是 self.位置 / map.名称 / 坐标.x / 坐标.y / self.怪名 / 剩余分钟
        //   链接必须是 {地图名,格x,格y} 三段（任务追踪 只认这种协议）
        char buf[256];
        const std::string mapName = MapNameTable::NameOf(sp.mapId);
        snprintf(buf, sizeof(buf),
                 "#Y任务目的:#r#W前往#Y%s#W场景，捉拿#u#G#m({%s,%d,%d})%s#m#u#W#r(剩余#R%d#W分钟)",
                 sp.loc.c_str(), mapName.c_str(), sp.gx, sp.gy, sp.name.c_str(), (int)(left / 60));
        return buf;
    }

    FinishInfo Finish(long long roleId)
    {
        FinishInfo fi;
        Spawn sp;
        Load(roleId, &sp);

        // lua 掉落包：经验 50000，银子 math.random(800,1600)，50% 给藏宝图
        fi.exp    = 50000;
        fi.silver = 800 + rand() % 801;                 // 800..1600
        if ((rand() % 100) >= 50) { fi.itemName = kItemName; fi.itemCount = 1; }

        fi.finished = QuestStore::DeleteQuest(roleId, kQuestName);
        return fi;
    }

    bool Cancel(long long roleId)
    {
        return QuestStore::DeleteQuest(roleId, kQuestName);
    }
}
