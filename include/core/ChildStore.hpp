#pragma once
// ============================================================================
//  ChildStore.hpp -- 孩子系统数据层（严格对齐 lua 服务端）
//
//  lua 来源：
//    对象\角色\角色.lua:654-894      角色_初始化孩子 / 刷新评价 / 参战 / 培养 / 穿脱装备
//    我的函数.lua:150-190           取孩子装备性别限制 / 取孩子装备类型 / rank
//    我的函数.lua                   取孩子随机天资 / 高级天资 / 取孩子技能几率
//
//  存储：角色 数据 blob 的 `孩子` 数组（无独立表）；装备在「物品」表，
//        位置 = ((孩子-1)*4 + 部位) | 1024。
// ============================================================================

#include <string>
#include <vector>

#include "core/LuaValue.hpp"
#include "core/ItemStore.hpp"

struct RoleInfo;

// lua 孩子表字段（顺序/默认值照 角色_初始化孩子）
struct Child
{
    std::string name;
    std::string sex;              // 男 / 女
    long long   age = 0;
    long long   qizhi = 0;        // 气质
    long long   wuxing = 0;       // 悟性
    long long   zhili = 0;        // 智力
    long long   naili = 0;        // 耐力
    long long   neili = 0;        // 内力
    long long   intimacy = 0;     // 亲密
    long long   xiaoxin = 0;      // 孝心
    long long   wenbao = 0;       // 温饱
    long long   pilaio = 0;       // 疲劳
    std::string status = "正常";
    std::string talent[3];        // 天资一/二/三
    bool        fighting = false; // 参战
    long long   trainCount = 0;   // 培养次数
    long long   rating = 0;       // 评价
};

// 孩子培养道具（scripts/item/孩子/*.lua 的 属性 字段直出）
struct ChildGrowthAttr
{
    const char* name;
    int qizhi, wuxing, zhili, naili, neili;
};

namespace ChildStore
{
    static const int kMaxChildren = 8;      // 接口:领养孩子 上限
    static const int kTrainCap = 1728;      // 培养次数上限

    // 读取角色 数据 blob 的 孩子 数组；缺省返回空
    void LoadAll(const RoleInfo& role, std::vector<Child>& out);

    // 写回 数据 blob 并落库（RoleSaveData）
    bool SaveAll(RoleInfo& role, const std::vector<Child>& in, std::string* err = nullptr);

    // lua 角色_初始化孩子（性别 50% 女，天资 淘气/天真/好奇）
    Child CreateInitial(const std::string& roleName);

    // lua 角色_刷新孩子评价：五维降序 {600,180,150,120,90} × 值^0.2 + 亲密*20 + 孝心*20
    void RefreshRating(Child& c);

    // lua 角色_孩子参战：切换选中孩子，其他全部取消
    void ToggleFight(std::vector<Child>& list, int index);

    // lua 取孩子装备性别限制：返回 "男"/"女"/"通用"/""（非孩子装备）
    std::string EquipSexLimit(const std::string& name);

    // lua 取孩子装备类型：返回 1=武器 2=帽子 3=衣服 4=鞋子 0=非孩子装备
    int EquipPart(const std::string& name);

    // 是否为孩子装备（部位 != 0）
    bool IsChildEquip(const std::string& name);

    // 培养道具属性；不是五维培养道具返回 false
    bool GrowthAttrs(const std::string& name, ChildGrowthAttr* out);
    bool IsGrowthItem(const std::string& name);

    // 猕猴桃 / 金丹（随机天资，需选择覆盖槽位）
    bool IsTalentItem(const std::string& name, bool* advanced);
    std::string RollRandomTalent();      // 取孩子随机天资
    std::string RollAdvancedTalent();    // 取孩子高级天资

    // 取孩子技能几率（评价,亲密,孝心,技能）—— 单位 %
    double SkillChance(long long rating, long long intimacy, long long xiaoxin, const std::string& skill);

    // 天资描述（孩子.lua 顶部 技能描述），%s 已替换为几率字符串
    std::string TalentDescription(const Child& c, int slot);
}

// ---- 孩子装备 DB（物品表 位置 = ((孩子-1)*4+部位)|1024）----
namespace ChildEquipStore
{
    static const int kChildEquipFlag = 1024;

    // 读某个孩子的 4 个部位（数组下标 1..4，未穿为无效项 count=0）
    bool Load(long long rid, int childIndex, std::vector<DbItem>* out);
    bool MoveToChildEquip(const std::string& nid, int childIndex, int part);
    bool MoveToBag(const std::string& nid, int bagSlot);
}
