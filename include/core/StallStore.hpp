#pragma once
// ============================================================================
//  StallStore -- 摆摊本地存档（对齐 lua 对象\角色\摆摊.lua）
//
//  单机版没有周围玩家，只维护当前角色的摆摊状态；数据写入角色 数据.blob 的「摆摊」表：
//    开(布尔) / 名称 / 广告 / 收购(数组{名称,单价,数量}) / 记录(数组{类型,总价,玩家,数量,名称})
//    / 物品单价(表 nid->单价) / 召唤单价(表 nid->单价)
//  出售货架按「背包物品/召唤兽 当前还在且单价表里有记录」实时生成，对应服务端写在物品 数据.单价 上。
// ============================================================================

#include <map>
#include <string>
#include <vector>

struct RoleInfo;

namespace StallStore
{
    struct SaleItem
    {
        std::string nid;
        std::string name;
        int         count = 1;
        long long   price = 0;
        bool        summon = false;
        int         shape = 0;        // 召唤兽外形
        int         originShape = 0;  // 召唤兽原形（头像）
    };

    struct BuyOrder
    {
        std::string name;
        long long   unitPrice = 0;
        int         count = 0;
    };

    struct Record
    {
        int         type = 1;     // 1=交易记录（出售） 2=收购记录
        long long   total = 0;
        long long   player = 0;
        int         count = 0;
        std::string name;
    };

    struct Snapshot
    {
        bool                    open = false;
        std::string             roleName;
        int                     faceShape = 0;
        std::string             stallName = "商店";
        std::string             ad = "该玩家很懒，什么都没留下";
        long long               silver = 0;
        std::vector<SaleItem>   items;
        std::vector<SaleItem>   summons;
        std::vector<BuyOrder>   buys;
        std::vector<Record>     records;
        long long               prepaid = 0;
    };

    // 回收库分类 -> { 分类名 -> 物品名列表 }（照 lua 数据/回收库.lua）
    struct RecycleGroup { std::string category; std::vector<std::string> items; };
    const std::vector<RecycleGroup>& RecycleList();

    // 摆摊状态
    bool        IsOpen(const RoleInfo& role);
    bool        Open(RoleInfo& role, std::string* msg = nullptr);   // 只允许 1001/1236 地图（lua 摆摊出摊）
    void        Close(RoleInfo& role);
    std::string StallName(const RoleInfo& role);
    bool        Rename(RoleInfo& role, const std::string& name);
    std::string Ad(const RoleInfo& role);
    bool        SetAd(RoleInfo& role, const std::string& ad, std::string* err = nullptr);
    long long   Silver(const RoleInfo& role);
    bool        HasBuyOrders(const RoleInfo& role);   // 摆摊牌用：有收购单时换 0x9B3C153D 底图

    // 货架
    Snapshot    TakeSnapshot(RoleInfo& role);
    bool        SetItemPrice(RoleInfo& role, const std::string& nid, long long price, std::string* msg = nullptr);
    bool        SetSummonPrice(RoleInfo& role, const std::string& nid, long long price, std::string* msg = nullptr);
    bool        ClearPrice(RoleInfo& role, const std::string& nid, bool summon, std::string* msg = nullptr);

    // 收购
    bool        AddBuyOrder(RoleInfo& role, const std::string& name, long long unitPrice, int count,
                            std::string* msg = nullptr);
    bool        RemoveBuyOrder(RoleInfo& role, int index, std::string* msg = nullptr);
    long long   Prepaid(const RoleInfo& role);
    // 查看收购时自己背包里可卖的同名物品
    std::vector<SaleItem> SellableItems(const RoleInfo& role, const std::string& orderName);
    // 收购卖出：从当前角色背包扣物品，按买家收购单收银两（本地单机仅作展示/自测）
    bool        SellToBuyOrder(RoleInfo& role, int orderIndex, const std::string& nid, int count,
                               std::string* msg = nullptr);

    // 预览 / 查看购买（只读快照，出售/收购货架）
    Snapshot    Browse(const RoleInfo& role);

    // 工具：记录格式化（"#Y玩家#R12****34#Y花费..." 用到的掩码）
    static const int kMaxBuyOrders = 12;
    static const int kMaxPrice = 400000000;
}