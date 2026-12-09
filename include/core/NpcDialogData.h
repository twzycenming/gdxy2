#pragma once
// ============================================================================
//  NpcDialogData.h -- lua NPC 脚本的台词表（静态移植）
//
//  原典：lua-Server\地图\NPC.lua
//      _get(self.脚本, 'NPC对话')  -> type == function 才执行
//      地图NPC:对话(P)   : ct.台词 = NPC对话(玩家, 接口)
//      地图NPC:菜单(P,i) : ct.台词 = NPC菜单(玩家, 接口, i)
//  脚本缺失时回落 __脚本['npc/默认.lua']：台词「你找我有什么事？」
//
//  这里把 689 份脚本里能静态取到的 return 串抽成表（tools/gen_npc_dialog.py 生成），
//  运行期按「脚本路径 + 选项 flag」查；动态拼的（按任务进度/等级分支）查不到，
//  就回落到默认台词，与 lua 里脚本没写 NPC菜单 时的表现一致。
//
//  台词协议（lua-Client\界面\窗口\npc\对话.lua 的 _解析）：
//      "正文\nmenu\n1|选项一  选项二\n2|选项三"
//      正文里的 "\n" 由客户端换成 "#r" 换行。
// ============================================================================

#include <string>
#include <vector>

struct NpcDialogRecord
{
    const char* script;    // 例如 "npc/东海渔村/宠物领养员.lua"
    const char* opt;       // "" = 初始对话；否则是菜单 flag（如 "1"）
    const char* text;      // 台词原文（含 \nmenu\n 协议）
};

// lua NPC对话 里 `if r.进度 == N then return 台词 end` 的分支。
// 和 NpcDialogRecord 分开存，运行期由 main 传入当前任务进度挑选。
struct NpcDialogVariantRecord
{
    const char* script;
    const char* quest;     // 例如 "新手剧情"
    int         progress;  // 任务进度（lua 的 进度 == N）
    const char* text;
};

namespace NpcDialogData
{
    const NpcDialogRecord* All();
    int  Count();

    // 按脚本路径精确查；opt 传 "" 取初始对话。找不到返回 nullptr
    const NpcDialogRecord* FindByScript(const std::string& script, const std::string& opt);

    // 按 NPC 名字查（脚本命名规则 npc/<地图>/<名称>.lua，lua 沙盒里就是按 data/npc.lua 的
    // 脚本字段登记的）。同名的多份脚本取第一份，与 lua「同名脚本覆盖」的观感一致。
    const NpcDialogRecord* FindByName(const std::string& npcName, const std::string& opt);

    // 按「脚本 + 任务名 + 当前进度」查 lua 里按进度分支的台词；找不到返回 nullptr
    const NpcDialogVariantRecord* FindVariant(const std::string& script,
                                              const std::string& quest,
                                              int progress);

    // lua npc/默认.lua 的台词
    const char* DefaultTalk();
}
