#include "core/Disha.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace
{
    // lua 地煞星.lua:17 `_模型 = {1..18, 60..65}`
    const int kModels[24] = { 1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,
                              60,61,62,63,64,65 };

    // lua 地煞星.lua:19 `_地图` —— 每档名字 + 一组地图（每图 5 只）
    struct StepDef
    {
        const char* name;
        int maps[5];
        int mapCount;
        int mobCount;
        int shapeLo;      // 0 = 用 kModels 池；否则在 [lo,hi] 里随机（高级地煞星）
        int shapeHi;
    };
    const StepDef kSteps[14] = {
        { "地劣星", { 1173, 1203, 1091, 1008, 1090 },  5, 3, 0, 0 },
        { "地恶星", { 1092, 1118, 1119, 1120, 1121 },  5, 5, 0, 0 },
        { "地囚星", { 1140, 1130, 1127, 1129, 1128 },  5, 5, 0, 0 },
        { "地魔星", { 1174, 1177, 1178, 1186, 1187 },  5, 5, 0, 0 },
        { "地周星", { 1131, 1179, 1180, 1188, 1189 },  5, 5, 0, 0 },
        { "地猖星", { 1199, 1181, 1182, 1190, 1191 },  5, 7, 0, 0 },
        { "地轴星", { 1201, 1217, 1183, 1192, 0 },     4, 8, 0, 0 },
        // lua 原值：地威星 101295（四圣庄）/ 地状星 101299（万寿山）/ 地藏星 101300（白骨山），
        //   客户端资源在 data\newscene 下是去 10 前缀的 1295 / 1299 / 1300
        { "地威星", { 1295, 0, 0, 0, 0 },              1, 10, 0, 0 },
        { "地状星", { 1299, 0, 0, 0, 0 },              1, 10, 0, 0 },
        { "地藏星", { 1300, 0, 0, 0, 0 },              1, 10, 0, 0 },
        // ---- 高级地煞星（lua event\高级地煞星.lua:17 `_地图`，第 11~14 星）----
        { "地速星", { 1208, 1213, 1214, 1215, 1216 },  5, 10, 40, 45 },
        { "地走星", { 1193, 0, 0, 0, 0 },              1, 10, 40, 45 },
        { "地暗星", { 1236, 0, 0, 0, 0 },              1, 10, 50, 55 },
        { "地魁星", { 1001, 0, 0, 0, 0 },              1, 10, 50, 55 },
    };

    // lua 地煞星.lua:91 怪物列表：第1只是主怪（用 NPC 名字），其余按下面序列取
    const char* kMates[9] = { "地狗星","地耗星","地刑星","地数星","地俊星",
                              "地僻星","地镇星","地捷星","地幽星" };

    // lua 地煞星.lua:166 `_掉落` 16 项 + 高级地煞星.lua:489 `_掉落` 19 项
    struct DropDef { int chance; const char* name; };
    const DropDef kDrops[16] = {
        { 300, "神兵礼盒" }, { 800, "内丹精华" }, { 810, "血玲珑" }, { 820, "九彩云龙珠" },
        { 400, "龙之骨" },   { 500, "随机天书" }, { 600, "见闻录" }, { 780, "千年寒铁" },
        { 770, "天外飞石" }, { 830, "神兽丹" },   { 550, "高级装备" }, { 450, "炼妖宝盒" },
        { 760, "盘古精铁" }, { 540, "指南录" },   { 560, "高级金柳露" }, { 100, "神兽碎片" },
    };
    const DropDef kHighDrops[19] = {
        { 880, "神兵礼盒" }, { 900, "仙器礼盒" }, { 750, "神兽碎片" }, { 810, "六魂之玉" },
        { 811, "高级悔梦石" }, { 812, "神兵石" }, { 813, "悔梦石" }, { 814, "见闻录" },
        { 815, "天外飞石" }, { 816, "超级人参果王" }, { 817, "超级元气丹" }, { 818, "超级神兽丹" },
        { 819, "超级炼妖自选礼包" }, { 850, "超级金柳露" }, { 851, "高级金柳露" }, { 852, "盘古精铁" },
        { 856, "补天神石" }, { 854, "超级变色丹" }, { 855, "超级炼妖自选礼包" },
    };
}

namespace Disha
{
    const char* kTagPrefix = "event:地煞";

    int Steps()                 { return 14; }
    const char* NameOf(int step) { return (step >= 1 && step <= 14) ? kSteps[step - 1].name : ""; }
    int MapCount(int step)      { return (step >= 1 && step <= 14) ? kSteps[step - 1].mapCount : 0; }
    int MapAt(int step, int i)  { return (step >= 1 && step <= 14) ? kSteps[step - 1].maps[i] : 0; }
    int PerMap()                { return 5; }          // lua `数量 = 5`

    int RandomShape(int step)
    {
        if (step < 1 || step > 14) return kModels[rand() % 24];
        const StepDef& d = kSteps[step - 1];
        if (d.shapeLo > 0) return d.shapeLo + rand() % (d.shapeHi - d.shapeLo + 1);
        return kModels[rand() % 24];
    }
    int MobCount(int step)      { return (step >= 1 && step <= 14) ? kSteps[step - 1].mobCount : 3; }

    std::vector<int> Mobs(int step, int mainShape)
    {
        std::vector<int> v;
        v.push_back(mainShape);
        const int n = MobCount(step);
        for (int i = 1; i < n; ++i)
        {
            v.push_back(RandomShape(step));
        }
        return v;
    }

    FinishInfo Finish(int step, long long level)
    {
        FinishInfo fi;
        if (step >= 11)
        {
            // lua 高级地煞星.lua:511 `local 银子 = 55555`；经验 `50000 * (玩家.等级 * 0.15)`
            fi.silver = 55555;
            fi.exp = (long long)(50000.0 * ((double)level * 0.15));
            for (int i = 0; i < 19; ++i)
            {
                if ((rand() % 1000) <= kHighDrops[i].chance)
                {
                    fi.itemName = kHighDrops[i].name;
                    fi.itemCount = 1;
                    break;
                }
            }
            return fi;
        }
        // lua 地煞星.lua:190 `local 银子 = 1000 * s.等级`
        fi.silver = 1000LL * step;
        // lua `local 经验 = 10000 * (s.等级 * 0.15)`
        fi.exp = (long long)(10000.0 * ((double)step * 0.15));
        for (int i = 0; i < 16; ++i)
        {
            if ((rand() % 1000) <= kDrops[i].chance)
            {
                fi.itemName = kDrops[i].name;
                fi.itemCount = 1;
                break;
            }
        }
        return fi;
    }

    std::string TagOf(int step)
    {
        return std::string(kTagPrefix) + std::to_string(step);
    }

    int StepFromTag(const std::string& tag)
    {
        const size_t pre = strlen(kTagPrefix);
        if (tag.size() <= pre || tag.compare(0, pre, kTagPrefix) != 0) return 0;
        const int s = atoi(tag.c_str() + pre);
        return (s >= 1 && s <= 10) ? s : 0;
    }
}
