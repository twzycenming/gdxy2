#include "core/NpcProfile.h"

#include "core/NpcDialogData.h"

namespace NpcProfile
{

// ==================== 头像 ====================
// lua 里没有「名字 → 头像」这张表，头像就是 NPC 的 外形：
//   1) 服务端数据 npc.lua 每条只有 外形/方向/名称/x/y/脚本（没有 头像 字段）
//   2) 地图/NPC.lua:对话 返回 ct，角色/地图.lua:319 → return npc.台词, npc.头像, npc.结束
//      npc.头像 走 __index 查 _数据，查不到就是 nil
//   3) 客户端 对话.lua:178  头像:置头像(_外形 ~= 0 and _外形 or 外形)
//      nil 会让 and/or 短路到 外形 → photo/npc/<外形>.tga
// 所以这里返回 0 表示「用外形」，NpcInfo::Init 会 avatarId = id。
// 只有当 lua 数据里确实给某只 NPC 单独写了 头像 时，才需要往下面这张表里加一行。
int AvatarOf(const std::string& npcName)
{
    (void)npcName;
    return 0;
}

bool HasScript(const std::string& npcName)
{
    return NpcDialogData::FindByName(npcName, "") != nullptr;
}

std::string ScriptOf(const std::string& npcName)
{
    return "npc/" + npcName + ".lua";
}

}   // namespace NpcProfile
