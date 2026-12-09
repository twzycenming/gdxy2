#pragma once
// ============================================================================
//  NpcProfile.h -- 本工程地图 NPC 的"身份"补充表
//
//  原典里 NPC 的头像/脚本来自服务端 data\npc.lua 的字段：
//      { mid = 地图, x, y, 名称, 外形, 头像, 脚本 = 'npc/<地图>/<名称>.lua' }
//  这份资源包里没有 npc.lua（data 目录只有 config.ini / xy.png），
//  所以本工程的 NPC 名单是手写的（src\res\AnimFactory.cpp 的 NPC_CONFIGS），
//  头像 id 在这里按"名字 → 素材编号"补齐：photo/npc/<id>.tga。
//
//  台词不在这里：由 core/NpcDialogData 按脚本名（npc/<地图>/<名称>.lua）查
//  tools/gen_npc_dialog.py 抽出来的静态表。
// ============================================================================

#include <string>

namespace NpcProfile
{
    // 0 表示没有头像（模拟玩家这类不走 NPC 对话的对象）
    int AvatarOf(const std::string& npcName);

    // 该名字是否在 689 份 NPC 脚本里能找到（能不能弹对话）
    bool HasScript(const std::string& npcName);

    // lua 地图 NPC 的"脚本"字段：npc/<名称>.lua（找不到地图目录时按名字兜底）
    std::string ScriptOf(const std::string& npcName);
}
