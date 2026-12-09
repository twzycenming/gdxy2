// PetStore.hpp
//  单机版宠物存档：对齐 lua 服务端 对象\角色\宠物.lua + 数据库\存档属性_宠物.lua
//   - 宠物_添加(P) → 「宠物」表 insert 一行（nid 主键，rid=角色id，数据=cmsgpack 包）
//   - 「宠物」表列： nid/rid/外形/名称/等级/耐力/最大耐力/经验/最大经验/数据
//   - 是否选中 / 是否观看 / 名称颜色 / 获得时间 放在 数据 blob 里（与 lua 存档同口径）
#pragma once

#include <string>
#include <vector>

namespace PetStore
{
struct Pet
{
    std::string nid;
    long long   rid = 0;
    int         shape = 4001;      // 外形
    std::string name;
    int         level = 0;
    int         stamina = 0;       // 耐力
    int         maxStamina = 0;    // 最大耐力
    long long   exp = 0;           // 经验
    long long   maxExp = 0;        // 最大经验
    long long   nameColor = 0;     // 名称颜色（lua 0xAARRGGBB）
    bool        selected = false;  // 是否选中（＝角色.当前宠物）
    bool        watching = false;  // 是否观看
};

// lua 接口:领养时间宠(n)：没有宠物 → 宠物_添加 返回 1；已有 → 改第一只，返回 2
//   返回值：0 失败 / 1 新增 / 2 替换
int AddTimePet(long long roleId, const std::string& name, int shape, int turn,
               std::string* err, Pet* out = nullptr);

// 读「宠物」表：优先返回 数据.是否选中 的那只，没有就返回第一只
bool LoadCurrent(long long roleId, Pet* out);
bool LoadAll(long long roleId, std::vector<Pet>& out);
int  Count(long long roleId);

// 名称颜色：lua 接口:领养时间宠 里按 转生+1 取色
long long NameColorOfTurn(int turn);
} // namespace PetStore
