#include "core/Shimen.hpp"
#include "core/MapNameTable.hpp"

#include <cstdlib>
#include <cstdio>

namespace
{
    // lua 师门弟子.lua:18-22 三张表逐项对齐（下标 0..35 对应 lua 的 1..36）
    const int kModel[] = { 1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,
                           60,61,62,63,64,65,40,41,42,43,44,45,50,51,52,53,54,55 };
    const int kRace[]  = { 1,1,1,1,1,1,2,2,2,2,2,2,3,3,3,3,3,3,
                           4,4,4,4,4,4,1,1,2,2,3,3,1,1,2,2,3,3 };
    const int kSex[]   = { 1,1,1,2,2,2,1,1,1,2,2,2,1,1,1,2,2,2,
                           1,1,1,2,2,2,1,2,1,2,1,2,1,2,1,2,1,2 };
    // lua _门派[1..36]
    const int kSect[]  = { 0,1,2,3,1,2,4,5,6,7,5,6,8,9,10,11,9,10,
                           12,13,14,15,13,14,0,3,4,7,8,11,2,1,5,6,9,10 };

    // lua _技能 表（16 门派 × 5，顺序照 lua）
    const char* kSects[16] = { "化生寺","方寸山","将军府","女儿村","狮驼岭","魔王寨","地府","盘丝洞",
                               "五庄观","天宫","龙宫","普陀山","三尸派","阴都","白骨洞","兰若寺" };
    const char* kSkills[16][5] = {
        { "反间之计","情真意切","谗言相加","借刀杀人","失心狂乱" },
        { "催眠咒","瞌睡咒","离魂咒","迷魂醉","百日眠" },
        { "作茧自缚","金蛇缠丝","天罗地网","作壁上观","四面楚歌" },
        { "蛇蝎美人","追魂迷香","断肠烈散","鹤顶红粉","万毒攻心" },
        { "魔之飞步","急速之魔","魔神飞舞","天外飞魔","乾坤借速" },
        { "妖之魔力","力神复苏","狮王之怒","兽王神力","魔神附身" },
        { "夺命勾魂","追神摄魄","魔音摄心","销魂蚀骨","阎罗追命" },
        { "红袖添香","莲步轻舞","楚楚可怜","魔神护体","含情脉脉" },
        { "飞砂走石","乘风破浪","太乙生风","风雷涌动","袖里乾坤" },
        { "雷霆霹雳","日照光华","雷神怒击","电闪雷鸣","天诛地灭" },
        { "龙卷雨击","龙腾水溅","龙啸九天","蛟龙出海","九龙冰封" },
        { "地狱烈火","天雷怒火","三味真火","烈火骄阳","九阴纯火" },
        { "吸血水蛭","六翅毒蝉","啮骨抽髓","血煞之蛊","吸星大法" },
        { "麻沸散","鬼失惊","乱魂钉","失心疯","孟婆汤" },
        { "幽冥鬼火","火影迷踪","冥烟销骨","落日熔金","血海深仇" },
        { "幽怜魅影","醉生梦死","一曲销魂","秦丝冰雾","倩女幽魂" },
    };
}

namespace Shimen
{
    const char* kTag  = "event:师门弟子";
    const char* kName = "师门弟子";
    const int kPrices[5] = { 150000, 200000, 340000, 600000, 900000 };

    const Variant* Variants(int* count)
    {
        static Variant list[36];
        static bool init = false;
        if (!init)
        {
            for (int i = 0; i < 36; ++i)
            {
                list[i].shape = kModel[i];
                list[i].race  = kRace[i];
                list[i].sex   = kSex[i];
                list[i].sect  = kSect[i];
            }
            init = true;
        }
        if (count) *count = 36;
        return list;
    }

    const char* SectName(int sect)  { return (sect >= 0 && sect < 16) ? kSects[sect] : ""; }
    const char* SkillAt(int sect, int i)
    {
        if (sect < 0 || sect >= 16 || i < 0 || i >= 5) return "";
        return kSkills[sect][i];
    }

    // lua `_地图 = {1173,1110,1193,1174,1194,1213,1091,1092}`
    static const int kMaps[8] = { 1173, 1110, 1193, 1174, 1194, 1213, 1091, 1092 };
    int MapCount()      { return 8; }
    int MapAt(int i)    { return kMaps[i % 8]; }
    int SpawnPerMap()   { return 10; }

    Variant Random(bool* ok)
    {
        int n = 0;
        const Variant* vs = Variants(&n);
        Variant v = vs[rand() % n];
        if (ok) *ok = true;
        return v;
    }

    std::string DialogBody(const Variant& v, int playerRace)
    {
        if (playerRace != v.race) return "在下才疏学浅,指导不了你呢";
        std::string s = "哦！是自己人啊\n那么可以用师门贡献代替银子！要练习哪个法术呢\nmenu\n";
        for (int i = 0; i < 5; ++i)
        {
            char buf[128];
            snprintf(buf, sizeof(buf), "%d|%s(需师门贡献%d)%s",
                     i + 1, SkillAt(v.sect, i), kPrices[i], i == 4 ? "" : "\n");
            s += buf;
        }
        return s;
    }

    std::vector<int> Mobs(const Variant& v)
    {
        std::vector<int> out;
        out.push_back(v.shape);
        int n = 0;
        const Variant* vs = Variants(&n);
        std::vector<int> pool;
        for (int i = 0; i < n; ++i)
            if (vs[i].sex == v.sex && vs[i].race == v.race) pool.push_back(vs[i].shape);
        for (int k = 0; k < 2; ++k)
            out.push_back(pool.empty() ? v.shape : pool[rand() % pool.size()]);
        return out;
    }

    FinishInfo Finish(long long level)
    {
        FinishInfo fi;
        fi.exp = (long long)(30000.0 * ((double)level * 0.15));
        // lua _掉落：几率按 1000 计
        if ((rand() % 1000) < 10)       { fi.itemName = "悔梦石"; fi.itemCount = 1; }
        else if ((rand() % 1000) < 10)  { fi.itemName = "亲密丹"; fi.itemCount = 1; }
        return fi;
    }
}
