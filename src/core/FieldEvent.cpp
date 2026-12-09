#include "core/FieldEvent.hpp"

namespace
{
    struct Def
    {
        const char* tag;
        const char* name;
        int         maps[6];
        int         mapCount;
        int         shapes[6];
        int         shapeCount;
        int         perMap;
    };
    // lua 年年有余_灶神.lua:24  `local map = self:取地图(1001)`，4 组 × 10 只
    // lua 金玉满堂_扫晴娘.lua:17 `local _地图 = {1194, 1174, 1092, 1070}`，每图 100 只
    //   —— 每图 100 只 × 4 图 = 400 只 NPC，本工程单图 NPC 上限与性能都撑不住，
    //      降到每图 20 只（共 80），外形与名称仍照 lua，已在汇报里报备。
    // lua 夺镖任务.lua:24 `self.刷出地图 = {1193,1110,1194,1173,1091,1092}`，随机 2 张 × 15 只
    //   本工程改成池内每张图都刷（每次最多补 2 只），数量降到每图 8 只，避免随机状态持久化。
    const Def kDefs[10] = {
        { "event:灶神",   "年年有余_灶神",   { 1001, 0, 0, 0, 0, 0 },            1, { 2168, 2168, 0 },          1, 40 },
        { "event:扫晴娘", "金玉满堂_扫晴娘", { 1194, 1174, 1092, 1070, 0, 0 },    4, { 2107, 2113, 0 },          2, 20 },
        { "event:夺镖",   "夺镖任务",        { 1193, 1110, 1194, 1173, 1091, 1092 }, 6, { 3117, 3015, 2083 },    3, 8 },
        { "event:妖王",   "三界妖王",        { 1001, 0, 0, 0, 0, 0 },            1, { 2018, 0, 0 },             1, 1 },
        // lua 城东保卫战.lua:24 长安东(1193)，3 种主怪 × 50 只（降到 12 只）
        { "event:城东卫", "城东保卫战",      { 1193, 0, 0, 0, 0, 0 },            1, { 2064, 2076, 2072 },       3, 12 },
        // lua 城东BOSS.lua:22 长安东(1193)，东海东王 3074 × 20 只（降到 6 只）
        { "event:城东Boss", "城东BOSS",      { 1193, 0, 0, 0, 0, 0 },            1, { 3074, 0, 0 },             1, 6 },
        // lua 天元盛典_万仙方阵.lua:17 `_地图 = {1193,1110,1194,1091,1174}`，每图 30~50 只（降到 10 只）
        //   外形与名字按地图下标分组，见下方 kWanxianShapes / kWanxianNames
        { "event:万仙",   "天元盛典_万仙方阵", { 1193, 1110, 1194, 1091, 1174, 0 }, 5, { 2129, 2098, 2168 },    3, 10 },
        // lua 梨园庙会.lua:17 `_地图 = {101386}`（孔庙），6 种 NPC × 80 只（降到 10 只）
        //   客户端资源里孔庙是 data\newscene\1386.map（去 10 前缀）
        { "event:梨园",   "梨园庙会",        { 1386, 0, 0, 0, 0, 0 },            1, { 3093, 3092, 3091, 2149, 2150, 3033 }, 6, 10 },
        // lua 花灯报吉_灯灵.lua:18 `_地图 = {1110,1173,1174,1092,1217,101299}`，每图 25~35 只（降到 10）
        //   末位图 lua 写 101299（万寿山），客户端资源里是 data\newscene\1299.map（去 10 前缀）
        { "event:灯灵",   "花灯报吉_灯灵",   { 1110, 1173, 1174, 1092, 1217, 1299 }, 6, { 2113, 2096, 0 },  2, 10 },
        // lua 花灯报吉_天官.lua:18 `_地图 = {1208,1193}`，每图 1 只，外形固定 2126
        { "event:天官",   "花灯报吉_天官",   { 1208, 1193, 0, 0, 0, 0 },         2, { 2126, 0, 0 },           1, 1 },
    };

    // lua 梨园庙会.lua:21 `名称表` —— 与模型表一一对应
    const char* kLiyuanNames[6] = { "胡巧儿", "黄火牛", "顶天柱", "乐师", "舞者", "公孙大娘" };

    // lua 天元盛典_万仙方阵.lua:19 `_主怪信息` —— 5 张图各 3 种主怪（名字 + 外形）
    const int         kWanxianMaps[5]   = { 1193, 1110, 1194, 1091, 1174 };
    const int         kWanxianShapes[5][3] = {
        { 2129, 2098, 2168 },   // 九天玄女 / 大罗金仙 / 三清道人
        { 2128, 2083, 2061 },   // 广寒宫侍女 / 兜率宫弟子 / 金甲天兵
        { 2127, 2201, 2076 },   // 风雨雷电 / 王母侍女 / 四海龙王
        { 2096, 2075, 2127 },   // 百花仙子 / 十殿阎罗 / 天罡星
        { 2114, 2115, 2168 },   // 六丁六甲 / 九曜十都 / 二十八星宿
    };
    const char* kWanxianNames[5][3] = {
        { "九天玄女", "大罗金仙", "三清道人" },
        { "广寒宫侍女", "兜率宫弟子", "金甲天兵" },
        { "风雨雷电", "王母侍女", "四海龙王" },
        { "百花仙子", "十殿阎罗", "天罡星" },
        { "六丁六甲", "九曜十都", "二十八星宿" },
    };

    // lua 各活动脚本的 对话（天元盛典_万仙方阵.lua:82-86 等）里都有一行 `menu`，
    // 客户端 _解析 靠它把正文和「1|xxx 2|xxx」选项切开；缺了这行，选项会被整段当正文，
    // 对话框一个按钮都不会生成（表现为点活动怪只弹一句话、点哪都没反应、进不了战斗）。
    const char* kDialog =
        "没想到我躲在这里，也会被你们发现，休想抓我回去。#4\n"
        "menu\n"
        "1|妖孽，受死吧\n"
        "2|我认错人了";
}

namespace FieldEvent
{
    const int kMateShape = 2045;
    const int kKindCount  = 10;

    const char* QuestTag(Kind k)      { return kDefs[(int)k].tag; }
    const char* DisplayName(Kind k)   { return kDefs[(int)k].name; }
    const char* DialogText(Kind /*k*/) { return kDialog; }

    int MapCount(Kind k)              { return kDefs[(int)k].mapCount; }
    int MapAt(Kind k, int i)          { return kDefs[(int)k].maps[i]; }
    int SpawnPerMap(Kind k)           { return kDefs[(int)k].perMap; }
    int ShapeCount(Kind k)            { return kDefs[(int)k].shapeCount; }
    int ShapeAt(Kind k, int i)        { return kDefs[(int)k].shapes[i]; }

    int ShapeForMap(Kind k, int mapId, int idx)
    {
        if (k != Wanxian) return ShapeAt(k, idx);
        for (int r = 0; r < 5; ++r)
            if (kWanxianMaps[r] == mapId) return kWanxianShapes[r][idx % 3];
        return ShapeAt(k, idx);
    }

    const char* NpcNameFor(Kind k, int mapId, int idx)
    {
        // 花灯报吉：NPC 名字不是活动名（lua `名称 = '灯灵'` / `'赐福天官'`）
        if (k == Dengling) return "灯灵";
        if (k == Tianguan) return "赐福天官";
        // 梨园庙会：名字与外形一一对应（胡巧儿3093 / 黄火牛3092 / 顶天柱3091 / 乐师2149 / 舞者2150 / 公孙大娘3033）
        if (k == Liyuan) return kLiyuanNames[idx % 6];
        if (k != Wanxian) return DisplayName(k);
        for (int r = 0; r < 5; ++r)
            if (kWanxianMaps[r] == mapId) return kWanxianNames[r][idx % 3];
        return DisplayName(k);
    }

    std::vector<int> Mobs(Kind k, int mainShape)
    {
        std::vector<int> v;
        if (k == Dubiao)
        {
            // lua 夺镖任务.lua:102 `_怪物` 7 只：总镖师 2077 + 副总镖师×2(外形3) + 镖师×4(2048)
            v.push_back(mainShape);   // 总镖师，外形取点击的那家镖局
            v.push_back(3);
            v.push_back(3);
            for (int i = 0; i < 4; ++i) v.push_back(2048);
            return v;
        }
        if (k == Sanjie)
        {
            // lua 三界妖王.lua:49 `_怪物` 8 只：
            //   三界妖王×3 (2018) / 千年黑熊精×2 (2006) / 蓝色妖王 2026 / 千年老妖 2073 / 地狱战神 2074
            const int kMobs[8] = { 2018, 2018, 2018, 2006, 2006, 2026, 2073, 2074 };
            for (int i = 0; i < 8; ++i) v.push_back(kMobs[i]);
            return v;
        }
        if (k == ChengdongZhan)
        {
            // lua 城东保卫战.lua:76 10 只：主怪 + 海龟先锋×2(2036) + 飞鱼先锋×2(2032)
            //                              + 巡海夜叉×3(2072) + 龟丞相×2(2064)
            v.push_back(mainShape);
            v.push_back(2036); v.push_back(2036);
            v.push_back(2032); v.push_back(2032);
            v.push_back(2072); v.push_back(2072); v.push_back(2072);
            v.push_back(2064); v.push_back(2064);
            return v;
        }
        if (k == ChengdongBoss)
        {
            // lua 城东BOSS.lua:77 10 只：主怪本体外形固定 14（不是 NPC 的 3074）
            //   + 凌波儿×3(2108) + 龙战将×3(14) + 泾河龙鬼×3(2076)
            v.push_back(14);
            v.push_back(2108); v.push_back(2108); v.push_back(14); v.push_back(2108);
            v.push_back(14);
            v.push_back(2076); v.push_back(14); v.push_back(2076); v.push_back(2076);
            return v;
        }
        if (k == Wanxian)
        {
            // lua 天元盛典_万仙方阵.lua:105 10 只**全部同外形**（就是点击的那只 NPC 的外形）
            for (int i = 0; i < 10; ++i) v.push_back(mainShape);
            return v;
        }
        if (k == Dengling)
        {
            // lua 花灯报吉_灯灵.lua:74 `_怪物` 8 只：灯灵(点的那只) + 花魂2012/琴妖2100/剑魄2109/
            //   罗刹2107/雪魂2099/玉魅2011/画魂2115
            const int kMobs[7] = { 2012, 2100, 2109, 2107, 2099, 2011, 2115 };
            v.push_back(mainShape);
            for (int i = 0; i < 7; ++i) v.push_back(kMobs[i]);
            return v;
        }
        if (k == Tianguan)
        {
            // lua 花灯报吉_天官.lua:69 `_怪物` 6 只：赐福天官(点的那只) + 人参娃娃48/采莲仙童47/
            //   桃花仙2096/梅花仙2100/貔貅2041（lua 外形写作 0048/0047，即 48/47）
            const int kMobs[5] = { 48, 47, 2096, 2100, 2041 };
            v.push_back(mainShape);
            for (int i = 0; i < 5; ++i) v.push_back(kMobs[i]);
            return v;
        }
        if (k == Liyuan)
        {
            // lua 梨园庙会.lua:76 `_怪物` 7 只（固定编队，不随点击的 NPC 变化）：
            //   瑶姬2179 / 玲珑使者2100 / 宝莲使者2096 / 仙女2150 ×2 / 侍女2128 / 侍女2129
            const int kMobs[7] = { 2179, 2100, 2096, 2150, 2150, 2128, 2129 };
            for (int i = 0; i < 7; ++i) v.push_back(kMobs[i]);
            return v;
        }
        // lua 战斗初始化是空实现（灶神/扫晴娘两个活动都是），按打图任务的编队形态补：
        //   主怪（NPC 外形） + 帮凶×2（2045）
        v.push_back(mainShape);
        v.push_back(kMateShape);
        v.push_back(kMateShape);
        return v;
    }

    FinishInfo Finish(long long /*roleId*/, Kind k, long long level)
    {
        FinishInfo fi;
        // lua 掉落包: local 经验 = 30000 * (玩家.等级 * 0.15)
        double e = 30000.0 * ((double)level * 0.15);
        // lua 城东保卫战.lua:123 `local 经验 = 20000 * (玩家.等级 * 0.15)`
        if (k == ChengdongZhan) e = 20000.0 * ((double)level * 0.15);
        // lua 天元盛典_万仙方阵.lua:146 `local 经验 = 50000 * (玩家.等级 * 0.15)`
        if (k == Wanxian) e = 50000.0 * ((double)level * 0.15);
        // lua 花灯报吉_天官.lua:113 `local 经验 = 50000 * (玩家.等级 * 0.15)`
        if (k == Tianguan) e = 50000.0 * ((double)level * 0.15);
        fi.exp = (long long)e;
        fi.silver = 0;                       // lua `local 银子 = 0`
        // lua 夺镖任务.lua:151 `local 银子 = 3333`
        if (k == Dubiao) fi.silver = 3333;
        // lua 三界妖王.lua:87 `local 银子 = 28000`
        if (k == Sanjie) fi.silver = 28000;
        // lua 城东保卫战.lua:122 `local 银子 = 22222`；城东BOSS.lua:132 `local 银子 = 33333`
        if (k == ChengdongZhan) fi.silver = 22222;
        if (k == ChengdongBoss) fi.silver = 33333;
        // lua 天元盛典_万仙方阵.lua:145 `local 银子 = 28000`
        if (k == Wanxian) fi.silver = 28000;
        // lua 梨园庙会.lua:117 `local 银子 = 33333`，经验 30000*(等级*0.15)（同默认口径）
        if (k == Liyuan) fi.silver = 33333;
        // lua 花灯报吉_灯灵.lua:117 `local 银子 = 22222`，经验 30000*(等级*0.15)
        if (k == Dengling) fi.silver = 22222;
        // lua 花灯报吉_天官.lua:112 `local 银子 = 33333`；经验 50000*(等级*0.15)
        if (k == Tianguan) { fi.silver = 33333; }
        fi.levelGated = false;               // lua 条件永假，照实际行为
        return fi;
    }
}
