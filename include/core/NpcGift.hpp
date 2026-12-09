#pragma once
// ============================================================================
//  NpcGift.hpp -- NPC 的「发放 / 捐献 / 礼包标记」小工具
//
//  原典：
//    · 金银铜铁鬼  lua\scripts-Server配置\npc\地府\地狱迷宫三层\金银铜铁鬼.lua
//        i=='2' → 取物品是否存在("冥钞") 有 → "你身上拥有该道具了！"
//                 银子<10000 → "你的银两不足！"
//                 扣除银子(10000); 添加物品(生成物品{名称='冥钞',数量=1})
//    · 账房先生    lua\npc\帮派\账房先生.lua  i=='我要捐钱'
//                 输入窗口("请输入你要捐献的数额,你现在身上有 X 两银子")
//                 if 玩家:扣除银子(r) then 帮派数据.帮派贡献 += r end
//                 刷新属性() → 文本随「是否已选守护神」变化
//    · 推广大使    lua\npc\长安\推广大使.lua  i=='1'
//                 CDK == 'txc2023' → 礼包[2023] 已领 → "你已领取过此礼包,做人不可以太贪心!"
//                 否则 添加召唤(兔小厨) 成功 → 礼包[2023]=true → "这只兔小厨…"
//    · 点卡公证员  lua\npc\长安\皇宫\点卡交易公证员.lua  i=='2'
//                 '当前共计赞助<充值>,礼包领取状态如下#r' + 6 档「累计X礼包 已领取/未领取」
// ============================================================================

#include <string>

struct RoleInfo;

namespace NpcGift
{
    // ---------- 物品 ----------
    bool BagHas(long long roleId, const std::string& name);                       // lua 取物品是否存在
    bool GrantItem(long long roleId, const std::string& name, int count,
                   std::string* err = nullptr);                                   // lua 添加物品

    // ---------- 帮派 ----------
    long long Contribution(const RoleInfo& role);        // 数据.帮派数据.帮派贡献
    bool AddContribution(RoleInfo& role, long long n);   // += n 并落库
    bool GuardSelected(const RoleInfo& role);            // 守护神.主守护 非空

    // ---------- 礼包 / 充值（数据 blob 里的 礼包[档位]、充值）----------
    bool GiftClaimed(const RoleInfo& role, int key);
    bool MarkGiftClaimed(RoleInfo& role, int key);       // 置 true 并落库
    long long Recharge(const RoleInfo& role);            // 数据.充值（累计赞助额）

    // 点卡公证员 2|查询赞助 的整段文本（lua 原样拼）
    std::string RechargeStatusText(const RoleInfo& role);
} // namespace NpcGift
