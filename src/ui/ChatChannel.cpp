// ============================================================================
//  ChatChannel.cpp -- 聊天频道模块（详见 ChatChannel.h 的 lua 对照表）
//
//  这里的每个 case 都是一个"频道模块"：
//    Current → ChatBox 本地喊话
//    Team    → 队伍模块（单机没有队伍数据：按服务端口径提示"不在队伍"）
//    Guild   → 帮派模块（GangStore 判断是否入帮）
//    World   → 世界频道（单机全服 = 本机，本地广播）
//    GMMsg   → ＧＭ 频道（GmWindow 面板对应的频道，发言不设限）
//    Private → 私聊模块（需要私聊对象）
// ============================================================================

#include "ui/ChatChannel.h"
#include "ChatBox.h"
#include "utils.hpp"

#include <SDL2/SDL.h>
#include <cstdio>

namespace
{
struct ChannelDef
{
    const char* name;
    int         icon;
    const char* spr;
};

// lua 聊天栏.lua:401-408 的 list 表（顺序 = 频道控件列表顺序）
const ChannelDef kDef[ChatChannel::Count] =
{
    { "当前", 66, "gires2/0x25CAB261.tcp" },
    { "队伍", 65, "gires2/0xFED3E499.tcp" },
    { "帮派", 67, "gires2/0x212142ED.tcp" },
    { "世界", 69, "gires2/0x91920777.tcp" },
    { "ＧＭ", 70, "gires2/0x2AD8C8B9.tcp" },
    { "私聊", 72, "gires2/0x797F7CBA.tcp" },
};

// 服务端 角色\界面.lua 的 `os.time() - 上次发言 < N` 口径（毫秒等价）
const int kCooldownMs[ChatChannel::Count] =
{
    2000,   // 当前：< 2 秒
    1000,   // 队伍：< 1 秒
    1000,   // 帮派：< 1 秒
    5000,   // 世界：< 5 秒
    0,      // ＧＭ：服务端没限制
    1000    // 私聊：< 1 秒
};

Uint32      g_lastMs[ChatChannel::Count] = { 0, 0, 0, 0, 0, 0 };
std::string g_privateTarget;
std::function<void(const std::string&)> g_notice;

// lua rpc:提示窗口 → 这里统一走"系统频道"提示（聊天栏一定能看到）
void Notice(const std::string& s)
{
    if (g_notice) { g_notice(s); return; }
    ChatBox::Get().AddSystem(s);
}

// lua 服务端每条频道消息的格式：`#ICON [#[0|nid$名称#]]正文`
// 单机没有 nid，链接串用 player:名字（点名字可以设为私聊对象）
std::string LineOf(int id, const std::string& speaker, const std::string& text,
                   const std::string& prefix)
{
    char head[16];
    snprintf(head, sizeof(head), "#%d ", kDef[id].icon);
    std::string body = std::string(head) + "[#[" + speaker + "$player:" + speaker + "#]]";
    if (!prefix.empty()) body += prefix;
    return body + text;
}
}

const char* ChatChannel::Name(int id)
{
    return (id >= 0 && id < Count) ? kDef[id].name : kDef[0].name;
}

int ChatChannel::Icon(int id)
{
    return (id >= 0 && id < Count) ? kDef[id].icon : kDef[0].icon;
}

const char* ChatChannel::SpriteTcp(int id)
{
    return (id >= 0 && id < Count) ? kDef[id].spr : kDef[0].spr;
}

const std::string& ChatChannel::PrivateTarget()
{
    return g_privateTarget;
}

void ChatChannel::SetPrivateTarget(const std::string& name)
{
    g_privateTarget = name;
    Log("[CHANNEL] 私聊对象 → %s\n", name.c_str());
}

void ChatChannel::SetNoticeHandler(std::function<void(const std::string&)> h)
{
    g_notice = std::move(h);
}

bool ChatChannel::Send(const std::string& text, const Context& ctx)
{
    if (text.empty()) return false;

    int id = ChatBox::Get().Channel();
    if (id < 0 || id >= Count) id = Current;

    // ---- 发言频率（服务端 os.time() 口径）----
    Uint32 now = SDL_GetTicks();
    if (kCooldownMs[id] > 0 && g_lastMs[id] != 0 &&
        (now - g_lastMs[id]) < (Uint32)kCooldownMs[id])
    {
        Notice("#R发言过快");
        return false;
    }

    // ---- 各频道模块的前置条件（照服务端 角色\界面.lua 的 if 判断）----
    std::string prefix;
    switch (id)
    {
    case Team:
        if (!ctx.inTeam)
        {
            Notice("#Y少侠,您不在队伍里面!");
            Log("[CHANNEL] 队伍频道被拒：不在队伍中\n");
            return false;
        }
        break;

    case Guild:
        if (ctx.gangName.empty())
        {
            Notice("#R少侠,您还没有加入帮派!");
            Log("[CHANNEL] 帮派频道被拒：没有加入帮派\n");
            return false;
        }
        break;

    case Private:
        if (g_privateTarget.empty())
        {
            Notice("#Y请先在聊天栏点对方的名字（设为私聊），再选「私聊」发言");
            Log("[CHANNEL] 私聊被拒：没有私聊对象\n");
            return false;
        }
        prefix = "#W对 " + g_privateTarget + " 说：#n ";
        break;

    default:
        break;
    }

    // ---- 发出（对齐服务端 #ICON [#[...]]正文 的排版）----
    ChatBox::Get().Add(LineOf(id, ctx.speaker, text, prefix));
    g_lastMs[id] = now;

    Log("[CHANNEL] 发言 → %s（频道ID %d，帮派=%s，队伍=%d）\n",
        kDef[id].name, id + 1, ctx.gangName.c_str(), ctx.inTeam ? 1 : 0);
    return true;
}

void ChatChannel::LogModuleStatus()
{
    // 有现成模块的复用；没有的由本模块补齐（表见 ChatChannel.h 顶部注释）
    Log("[CHANNEL] 频道列表模块检查：\n");
    Log("[CHANNEL]   1 当前  #66 → ChatBox 本地喊话            [已有]\n");
    Log("[CHANNEL]   2 队伍  #65 → 队伍模块（QuickTeamWindow 只有入队界面，"
        "本模块补齐 是否在队伍 判断）                          [补齐]\n");
    Log("[CHANNEL]   3 帮派  #67 → GangStore::HasGang           [已有]\n");
    Log("[CHANNEL]   4 世界  #69 → 世界频道（单机全服 = 本机） [补齐]\n");
    Log("[CHANNEL]   5 ＧＭ  #70 → GmWindow 面板对应频道        [已有]\n");
    Log("[CHANNEL]   6 私聊  #72 → 私聊模块（私聊对象 + 本地发送）[补齐]\n");
}
