#pragma once
// NPC 生成 / 任务刷新（C2 拆分：原 main.cpp 第 1667~2542 行，逐字搬出）
//
// 这一族只做一件事：按「当前地图 + 角色任务状态」往 npcList 里增删 NPC。
//   · ScatterPlayers          把模拟玩家撒到本图各处
//   · SpawnTaskMonsters       任务怪（TaskMonster 规则）
//   · RefreshQuestNpc         日常_情花任务
//   · RefreshFiveRingNpc      五环任务
//   · RefreshChainNpc         任务链
//   · RefreshXunfangNpc       寻芳幻境
//   · RefreshDigongNpc        地宫挑战
//   · RefreshDatuNpc          打图任务（逃犯）
//   · RefreshIslandNpc        海岛寻人（珊瑚海岛的找人 NPC）
//   · RefreshFieldEventNpc    野外活动怪（灶神 / 扫晴娘）
//   · RefreshShimenNpc        师门弟子
//   · RefreshDishaNpc         地煞星
//
// 依赖的状态全部通过 NpcSpawnCtx 以引用传入，函数本身不持有全局状态。

#include <memory>
#include <string>
#include <vector>

#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>

#include "gdmap.hpp"
#include "NpcInfo.h"
#include "QuestWindow.h"

// 接任务 NPC（lua 任务脚本 map:添加NPC 生成的那只，如 情花）的待办请求。
// 回调里只登记，真正往 npcList 里塞放到主循环，所以要在 main 与 NpcSpawner 之间共享。
struct QuestNpcReq
{
    bool        pending = false;
    std::string quest;
    int         mapId = 0;
    int         shape = 0;
    std::string name;
};

struct NpcSpawnCtx
{
    SDL_Renderer*&          renderer;   // NPC 动画包的渲染器
    TTF_Font*&              font;       // 名字/血量文字
    std::unique_ptr<GDMap>& map;        // 当前地图（可能为空）
    long long&              roleId;     // 角色 id（<=0 表示没有角色数据）
    std::vector<NpcInfo>&   npcList;    // 目标列表
    NpcInfo*&               simPlayer;  // 跟随用的模拟玩家（erase/push_back 后失效，需重新定位）
    QuestWindow&            questWindow;    // 任务到期撤掉后要刷新任务窗
    QuestNpcReq&            questNpcReq;    // 接任务 NPC 的待办请求（用完即清）
    std::string&            currentMapFile; // 当前地图文件（换算图号用）
    int                     curMapId = 0;   // 当前逻辑地图号（区分 11074 与 1074 这类共用 .map 的图）
};

void ScatterPlayers(NpcSpawnCtx& c);
void SpawnTaskMonsters(NpcSpawnCtx& c, int mapId);
// 补刷：不删已有怪，只对「身上带着任务、但本图该脚本的怪已经没了」的规则各补 2 只
//   （一张图可能挂多条刷怪规则：长安 1001 = 修罗 / 抓鬼 / 鬼王）
void EnsureTaskMonsters(NpcSpawnCtx& c, int mapId);
void RefreshQuestNpc(NpcSpawnCtx& c);
// 日常_帮派任务 分类 8：千里眼收钱后按任务数据召出的「武官」(外形 2082)
void RefreshGangWuguan(NpcSpawnCtx& c);
void RefreshFiveRingNpc(NpcSpawnCtx& c);
void RefreshChainNpc(NpcSpawnCtx& c);
void RefreshXunfangNpc(NpcSpawnCtx& c);
void RefreshDigongNpc(NpcSpawnCtx& c);
void RefreshDatuNpc(NpcSpawnCtx& c);
void RefreshIslandNpc(NpcSpawnCtx& c);
void RefreshFieldEventNpc(NpcSpawnCtx& c);
void RefreshShimenNpc(NpcSpawnCtx& c);
void RefreshDishaNpc(NpcSpawnCtx& c);
void RefreshStoryNpc(NpcSpawnCtx& c);
// 清掉已消失（visible=false）的静态 NPC 记录：击杀活动怪/任务怪只置了 visible，
//   留在列表里的隐藏记录会被 Refresh* 的「已有数量」数进去，导致再也不补刷。
void PurgeKilledNpcs(NpcSpawnCtx& c);
