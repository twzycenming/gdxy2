#include "core/IslandFind.hpp"

#include "core/QuestStore.hpp"
#include "core/MapNameTable.hpp"
#include "core/MapUtil.hpp"
#include "core/RandomName.hpp"
#include "map/gdmap.hpp"

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <string>

namespace
{
    // lua _怪信息：名称后缀 + 外形
    struct IslandKind { const char* suffix; int shape; };
    const IslandKind kKinds[] = {
        { "大夫", 3002 },
        { "郎中", 3001 },
        { "书生", 3022 },
        { "大婶", 3020 },
        { "老板", 3004 },
    };
    const int kKindCount = 5;

    long long Now()
    {
        return (long long)time(nullptr);
    }

    // 生成怪物信息并写入任务存档（lua 任务:生成怪物）
    bool GenerateAndStore(long long roleId, IslandFind::Spawn* out, std::string* err)
    {
        const int idx = rand() % kKindCount;
        const IslandKind& kind = kKinds[idx];

        int gx = 0, gy = 0;   // gx = 列，gy = lua 底边行
        GDMap tmp;
        tmp.init(MapPathById(IslandFind::kMapId), nullptr);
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
                const int cy = mgy + rand() % spanY;
                if (tmp.astar_has_point(cy * 1000 + cx)) continue;
                if (tmp.IsCellObscured(cx, cy)) continue;
                gx = cx;
                gy = rows - cy;
            }
        }
        if (gx <= 0 || gy <= 0)
        {
            gx = 20 + rand() % 120;
            gy = 20 + rand() % 120;
        }

        // lua: self.怪名 = _随机名称(1) .. _怪信息[xz].name
        const std::string name = RandomName::Gen(1) + kind.suffix;
        const std::string mapName = MapNameTable::NameOf(IslandFind::kMapId);
        char loc[160];
        snprintf(loc, sizeof(loc), "%s(%d,%d)",
                 mapName.empty() ? "珊瑚海岛" : mapName.c_str(), gx, gy);

        QuestStore::MonsterInfo mi;
        mi.mapId    = IslandFind::kMapId;
        mi.gx       = gx;
        mi.gy       = gy;
        mi.shape    = kind.shape;
        mi.loc      = loc;
        mi.name     = name;
        mi.expireAt = Now() + IslandFind::kTtlSeconds;
        mi.valid    = true;
        if (!QuestStore::SetMonsterInfo(roleId, IslandFind::kQuestName, mi))
        {
            if (err) *err = "任务怪信息写入失败";
            return false;
        }
        if (out)
        {
            out->mapId    = mi.mapId;
            out->gx       = mi.gx;
            out->gy       = mi.gy;
            out->shape    = mi.shape;
            out->name     = mi.name;
            out->loc      = mi.loc;
            out->expireAt = mi.expireAt;
            out->valid    = true;
        }
        return true;
    }
}

namespace IslandFind
{
    const char* kQuestName = "海岛寻人";
    const char* kScript    = "scripts/task/海岛寻人.lua";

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
        if (mi.mapId != kMapId || mi.gx <= 0 || mi.gy <= 0)
            return false;
        out->mapId    = mi.mapId;
        out->gx       = mi.gx;
        out->gy       = mi.gy;
        out->shape    = mi.shape > 0 ? mi.shape : 3002;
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
            if (err) *err = "你已经有任务了";
            return false;
        }
        if (!QuestStore::AddQuest(roleId, kQuestName, err, 1))
            return false;
        if (!GenerateAndStore(roleId, out, err))
        {
            QuestStore::DeleteQuest(roleId, kQuestName);
            return false;
        }
        return true;
    }

    bool EnsureSpawn(long long roleId, Spawn* out)
    {
        if (Load(roleId, out)) return true;
        if (!Active(roleId)) return false;
        return GenerateAndStore(roleId, out, nullptr);
    }

    std::string DetailText(long long roleId)
    {
        Spawn sp;
        if (Load(roleId, &sp))
        {
            const long long left = sp.expireAt - Now();
            if (left <= 0)
            {
                char buf[200];
                snprintf(buf, sizeof(buf), "由于行动迟缓，#Y%s#W已经逃之夭夭了。\n", sp.name.c_str());
                return buf;
            }
            char buf[300];
            snprintf(buf, sizeof(buf),
                     "#Y任务目的:#r#W去#Y%s#W找#G#u%s#W#u(剩余%d分钟)",
                     sp.loc.c_str(), sp.name.c_str(), (int)(left / 60));
            return buf;
        }
        QuestStore::MonsterInfo mi;
        std::string nm;
        if (QuestStore::GetMonsterInfo(roleId, kQuestName, &mi)) nm = mi.name;
        char buf[200];
        snprintf(buf, sizeof(buf), "由于行动迟缓，#Y%s#W已经逃之夭夭了。\n", nm.c_str());
        return buf;
    }

    FinishInfo Finish(long long roleId, long long level, long long reincarnation)
    {
        FinishInfo fi;
        const bool low = (level <= 30) && (reincarnation <= 0);
        fi.finished = QuestStore::DeleteQuest(roleId, kQuestName);
        if (fi.finished && low)
        {
            const long long lv = level > 0 ? level : 1;
            fi.silver = 100;
            fi.exp = lv * 689;
        }
        return fi;
    }

    bool Cancel(long long roleId)
    {
        return QuestStore::DeleteQuest(roleId, kQuestName);
    }
}