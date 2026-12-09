#pragma once
// ============================================================================
//  ItemStore.hpp -- sqlite「物品」表读写（口径照 lua 服务端）
//
//  表结构（data/save.db → 单机 data/game.db 同构）：
//    nid(主键, nanoid 21位) | rid(角色 id) | 名称 | 数量 | 获得时间 | 丢弃时间
//    | 位置 | 数据(msgpack blob)
//
//  位置编码（服务端 对象\角色\物品.lua 物品_初始化）：
//      普通背包   位置 = 1..N            （N=24，道具网格 6x4）
//      装备       位置 = 部位 | 256      （部位 1..12）
//      仓库       位置 = 槽位 | 512
//      孩子装备   位置 = 部位 | 1024
//
//  货币：仙玉存在「账户」表（账户.id == 角色.uid），列名 仙玉，默认 0
// ============================================================================

#include <string>
#include <vector>

#include "LuaValue.hpp"

struct DbItem
{
    std::string nid;
    std::string name;     // UTF-8
    int         count = 0;
    int         pos   = 0;   // 原始「位置」值（含 256/512/1024 位）
    LuaValue    data;        // 数据 blob（msgpack，lua 口径的物品表；装备的属性/要求都在里面）
};

namespace ItemStore
{
    static const int kMaxBagSlots  = 24;    // lua 道具网格 6x4，每页 24 格
    static const int kMaxEquipSlots = 12;   // lua 装备部位 1..12
    static const int kEquipFlag    = 256;

    // lua 角色_包裹数量()：24 * (转生 + 1)，最高 4 页 96 格
    int BagMaxSlotsForRole(long long rid);

    // ---- 账户 / 仙玉 ----
    // 保证 uid 对应账户行存在（单机首次进店时补建，初始仙玉见实现里的 kLocalStartXianYu）
    bool      EnsureAccount(long long uid, long long* xianyu = nullptr);
    long long GetXianYu(long long uid);
    bool      SetXianYu(long long uid, long long value);
    // 扣费：不足返回 false（不写库）
    bool      SpendXianYu(long long uid, long long cost, long long* left = nullptr);

    // ---- 物品 ----
    bool      LoadBag(long long rid, std::vector<DbItem>& out);      // 位置无 256/512/1024 位
    bool      LoadEquips(long long rid, std::vector<DbItem>& out);   // 位置 = 部位|256
    // 入库：按 lua 叠加规则（可叠则一条 count=n，不可叠则 n 条 count=1）
    //   返回失败原因（UTF-8，空串=成功）
    std::string AddNamed(long long rid, const std::string& name, int count);
    // 拆分用：在指定空位插一条（不合并，口径同 lua 角色_物品拆分 的 物品[b] = 物品[a]:拆分(n)）
    std::string AddNamedAt(long long rid, const std::string& name, int count, int slot);
    // 带数据 blob 的指定格插入（装备/新手整套用；不合并、不堆叠）
    std::string AddItemAt(long long rid, const std::string& name, int count, int slot, const LuaValue& data);
    int       FindFreeBagSlot(long long rid);   // 第一个空背包位（1..24），没有则 0
    bool      UpdateCount(const std::string& nid, int count);
    // 更新物品 数据.blob（作坊炼化/炼器/开光写回装备）
    bool      UpdateData(const std::string& nid, const LuaValue& data);
    // 神兵帽/衣升级后 lua 会改 名称（原名#等级_条数），行名和 数据.名称 一起改
    bool      UpdateName(const std::string& nid, const std::string& name);
    bool      UpdateNameAndData(const std::string& nid, const std::string& name,
                                const LuaValue& data);
    bool      Delete(const std::string& nid);
    bool      MoveToEquip(const std::string& nid, int part);         // 位置 = part|256
    bool      MoveToBag(const std::string& nid, int slot);           // 位置 = slot
    // lua 角色_物品整理：按物品 id 升序重排，当前位置从 startPos 开始紧凑
    bool      SortBag(const std::vector<std::string>& nids, int startPos = 1);
    // 背包两行互换位置（lua 角色_物品交换 的「交换」分支）；事务保证两行同时改
    bool      SwapBagSlots(const std::string& nidA, int posA,
                           const std::string& nidB, int posB);
    // lua 角色_物品交换 完整口径（对象\角色\物品.lua:角色_物品交换 →
    //   物品:检查合并2/合并/合并2）：同名可叠的整堆并进 → 1；补满目标、源留余量 → 3；否则交换 → 2；失败 0
    int       ExchangeBagSlots(const std::string& nidA, int posA,
                               const std::string& nidB, int posB);

    // ---- 装备（lua 角色_物品使用 / 角色_脱下装备）----
    // 读单件装备的数据 blob（不存在返回 false）
    bool      LoadItemData(const std::string& nid, LuaValue* out);
    // 建号送装：按 part|256 直接插一行（数据 blob 用 EquipCatalog::BuildStarterData）
    std::string AddEquipAt(long long rid, const std::string& name, int part, const LuaValue& data);
    // 穿装备：包里的 bagNid 挪到 part|256；原来这个部位有装备则换回 bagSlot
    bool      EquipSwap(const std::string& bagNid, int bagSlot, int part);
    // 读某个部位当前装备（没有返回 false）
    bool      LoadEquipAt(long long rid, int part, DbItem* out);

    std::string NewNid();
    std::string LastError();
}
