#pragma once
// ============================================================================
//  ChatChannel.h -- 聊天"频道"模块（对齐 lua 客户端 界面\界面\聊天栏.lua）
//
//  lua 侧权威实现：
//    频道按钮   聊天栏.lua:399-421  输入区域左上角 (0,0)，41x25，6 张精灵
//    频道控件   聊天栏.lua:375-397  弹出列表（gires/main/border.tcp 拉伸 40x115，
//                                   行间距 3，白字，焦点色 (73,133,133)）
//    条目       当前 / 队伍 / 帮派 / 世界 / ＧＭ / 私聊（顺序即 频道ID 1..6）
//    发送分流   输入框:发送聊天文本 → __rpc:界面聊天(str, 频道ID[, 私聊ID])
//    服务端     对象\角色\界面.lua:154-292
//                 #66 当前   `#66 [#[0|nid$名称#]]正文`，发言间隔 2 秒
//                 #65 队伍   不在队伍 → 提示"少侠,您不在队伍里面!"；间隔 1 秒
//                 #67 帮派   没帮派   → 提示"少侠,您还没有加入帮派!"；间隔 1 秒
//                 #69 世界   间隔 5 秒
//                 #70 ＧＭ   无限制
//                 #72 私聊   需要私聊对象（客户端 输入框.私聊ID）
//
//  单机版没有服务器，"模块"检查结果（启动时写日志）：
//    当前  → ChatBox（已有）                 复用
//    队伍  → QuickTeamWindow 只是入队界面，  补齐：本地判断"是否在队伍"，
//             没有队伍成员数据                 不在队伍按服务端口径提示
//    帮派  → GangStore（已有 帮派数据）       复用：用 GangStore::HasGang 判断
//    世界  → 无（单机全服 = 本机）            补齐：本地世界频道
//    ＧＭ  → GmWindow（已有 GM 面板）          复用：频道发言不设限
//    私聊  → 无                              补齐：私聊对象 + 本地发送
// ============================================================================

#include <functional>
#include <string>

namespace ChatChannel
{
// 顺序 = lua 频道控件列表顺序，也 = lua 输入框.频道ID-1（lua 是 1 基）
enum Id
{
    Current = 0,   // 当前   #66
    Team    = 1,   // 队伍   #65
    Guild   = 2,   // 帮派   #67
    World   = 3,   // 世界   #69
    GMMsg   = 4,   // ＧＭ   #70
    Private = 5,   // 私聊   #72
    Count   = 6
};

const char* Name(int id);        // 当前 / 队伍 / 帮派 / 世界 / ＧＭ / 私聊
int         Icon(int id);        // 聊天前缀图标 66 / 65 / 67 / 69 / 70 / 72
const char* SpriteTcp(int id);   // 频道按钮精灵（相对 data/ 目录，GBK 文件名是哈希，纯 ASCII）

// 发送上下文：单机没有服务器，各频道能不能发由 main 提供的角色状态决定
struct Context
{
    std::string speaker;      // 说话人（当前角色名）
    std::string gangName;     // 所在帮派（空 = 没帮派，GangStore::HasGang 给）
    bool        inTeam = false;   // 是否在队伍里（单机暂无队伍数据，先给 false）
    std::string teamName;     // 队伍名（可空，只用于日志）
};

// 私聊对象（对应 lua 输入框.私聊ID）。点聊天里玩家名字即可设为私聊对象
const std::string& PrivateTarget();
void  SetPrivateTarget(const std::string& name);

// lua rpc:提示窗口（发言过快 / 不在队伍 / 没帮派）。
// 不注册时退化成 系统频道提示（聊天栏 #71），保证玩家一定看得到
void SetNoticeHandler(std::function<void(const std::string&)> h);

// 回车发送入口：按当前频道走对应模块。
// 返回 true = 已经发出；false = 没发（原因已经提示过玩家）
bool Send(const std::string& text, const Context& ctx);

// 启动时打一份"列表模块"检查结果（有模块的用现成的，没有的本模块补齐）
void LogModuleStatus();
}
