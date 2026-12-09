#pragma once
// ============================================================================
//  Disha.hpp -- 地煞星（lua scripts\event\地煞星.lua）
//
//  10 档星宿 1..10（地劣星…地藏星），每档自己一组地图、每图刷 5 只；
//  NPC 外形从 lua `_模型 = {1..18, 60..65}` 随机，带「档位」。
//  战斗按档位取怪物名列表（第1档 3 只 → 第8~10档 10 只）。
//  奖励：银子 `1000*档`，经验 `10000*(档*0.15)`，另有 16 项几率掉落。
// ============================================================================

#include <string>
#include <vector>

namespace Disha
{
    extern const char* kTagPrefix;    // "event:地煞" + 档位数字，如 "event:地煞7"

    int Steps();                      // 14（1~10 地煞星，11~14 高级地煞星）
    const char* NameOf(int step);     // 地劣星…地速星…
    int MapCount(int step);
    int MapAt(int step, int i);
    int PerMap();

    int  RandomShape(int step);       // 普通档从 _模型 随机，高级档按 外形范围 随机
    int  MobCount(int step);
    std::vector<int> Mobs(int step, int mainShape);   // 主怪 + 杂星，外形随机

    struct FinishInfo
    {
        long long   exp = 0;
        long long   silver = 0;
        std::string itemName;
        int         itemCount = 0;
    };
    FinishInfo Finish(int step, long long level);

    // "event:地煞7" → 7；不是地煞标记返回 0
    int StepFromTag(const std::string& tag);
    std::string TagOf(int step);
}
