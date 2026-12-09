#pragma once
// ============================================================================
//  WorkshopStore.hpp -- 作坊数据层（lua 对象\角色\作坊.lua 的 C++ 对齐）
//
//  覆盖：
//    · 角色 数据.blob 的「作坊」数组（默认 6 个：步摇坊/湛卢坊/七巧坊/生莲坊/同心坊/炼器坊）
//    · 角色体力（数据.blob「体力」）与银子（角色表「银子」列）
//    · 炼化装备 / 打造 / 重铸 的配方识别、费用/体力、材料消耗
//    · 开光 / 炼器 的配方识别、开光次数、炼器属性
//    · 炼化属性 / 炼器属性 / 开光 写回装备 数据.blob
//
//  lua 口径要点：
//    · _作坊限制 = 帽子/武器/衣服/鞋子/项链，作坊列表下标与角色 作坊 数组一致
//    · 炼化装备：6 格（装备 + 内丹精华 + 血玲珑 + 九彩云龙珠×3）
//    · 打造：3 格（装备 + 千年寒铁/天外飞石... + 血玲珑）
//    · 重铸：3 格（装备 + 补天神石... + 内丹精华）
//    · 开光：武器(>=11级) + 九玄仙玉，费用 100000，体力 10
//    · 炼器：武器(>=11级，已开光) + 落魂砂×3，费用 100000（神功笔录保留 500000）
// ============================================================================

#include <string>
#include <vector>

#include "LuaValue.hpp"

struct RoleInfo;
struct DbItem;

namespace WorkshopStore
{

struct Entry
{
    std::string name;
    long long   proficiency = 0;   // 熟练度
    long long   rank        = 0;   // 段位
    long long   level       = 0;   // 等级
    long long   achievement = 0;   // 成就
};

struct SubmitItem
{
    std::string nid;
    std::string name;      // UTF-8
    int         count = 1;
    LuaValue    data;      // 物品 数据.blob（装备需要）

    SubmitItem() = default;
    SubmitItem(const SubmitItem& other);
    SubmitItem& operator=(const SubmitItem& other);
};

struct Result
{
    bool        valid = false;
    std::string action;        // 炼化/打造/重铸/开光/炼器
    long long   value = 0;     // 显示价值
    long long   silver = 0;    // 费用
    int         stamina = 0;   // 体力
};

// 读作坊数组；blob 里没有或为空时按 lua 加载存档补 6 个默认作坊并落库。
bool Load(RoleInfo& role, std::vector<Entry>& out, bool createDefault = true);
bool Save(RoleInfo& role, const std::vector<Entry>& entries);

// 银子以「角色.银子」列为准；体力以 数据.blob「体力」为准（lua 默认 90）
long long Silver(const RoleInfo& role);
bool      SpendSilver(RoleInfo& role, long long cost);
long long Stamina(const RoleInfo& role);
bool      SpendStamina(RoleInfo& role, int cost);
bool      SaveStamina(RoleInfo& role);

// 作坊下标（0 基，对应角色 作坊 数组）→ 装备类别
std::string CategoryOf(int index);

// 提交物品清单 → 识别公式、按钮文本和费用（不落库）
Result Preview(const RoleInfo& role, int workshopIndex, const std::vector<SubmitItem>& items,
               bool enchantTab, bool retain);

// 执行：完整校验、扣银子/体力、扣材料、生成属性、写回装备、加熟练度并落库
// 返回空串=成功；否则是给提示窗/聊天框的 UTF-8 文案。
std::string Execute(RoleInfo& role, int workshopIndex, const std::vector<SubmitItem>& items,
                    bool enchantTab, bool retain, Result* out = nullptr,
                    std::string* successText = nullptr);

// 作坊总管三项提升（lua 作坊.lua:2502-2573）
// 返回空串=成功；否则为错误文案。成功文案写 successText。
std::string RaiseProficiency(RoleInfo& role, std::vector<Entry>& entries, int index, int times,
                             std::string* successText = nullptr, int* added = nullptr);
std::string RaiseLevel(RoleInfo& role, std::vector<Entry>& entries, int index,
                       std::string* successText = nullptr);
std::string RaiseRank(RoleInfo& role, std::vector<Entry>& entries, int index,
                      std::string* successText = nullptr);

// 便捷：按 nid 读当前背包物品（执行时重读，防止界面数据过期）
bool LoadBagItem(const RoleInfo& role, const std::string& nid, DbItem* out,
                 int* remainCount = nullptr);

} // namespace WorkshopStore
