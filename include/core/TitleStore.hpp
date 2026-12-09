#pragma once
// ============================================================================
//  TitleStore -- 角色称谓（lua 服务端 lua\对象\角色\称谓.lua）
//
//  · 当前称谓：数据 blob 的「称谓」（string）
//  · 称谓列表：「称谓列表」（string array）
//  · 更换/隐藏/删除后写回 blob 并 RoleSaveData 落库
// ============================================================================

#include <string>
#include <vector>

class RoleInfo;

// 当前显示的称谓；空串表示隐藏
std::string CurrentTitle(const RoleInfo& role);

// 称谓列表（不包含当前称谓，lua 的 角色_取称谓列表 把当前称谓放在 [1]）
std::vector<std::string> TitleList(const RoleInfo& role);

// 角色_添加称谓(t)：已存在返回 false；否则入列表 + 立刻设为当前称谓
//   lua 原文（称谓.lua 角色_添加称谓）：重复直接 return false，成功时
//     self.称谓 = t → table.insert(称谓列表, t) → rpc:提示窗口('#Y恭喜你获得了一个新的称谓：'..t)
//   popup 文本由调用方按上面的原文拼（这里只负责数据）
bool AddTitle(RoleInfo& role, const std::string& title, bool* isNew = nullptr,
              std::string* err = nullptr);

// 角色_更换称谓(i)：1 基下标；返回 false 表示越界
bool ChangeTitle(RoleInfo& role, int index, std::string* err = nullptr);

// 角色_隐藏称谓()
bool HideTitle(RoleInfo& role, std::string* err = nullptr);

// 角色_删除称谓(t)：按字符串删除；如果删的是当前称谓，同时隐藏
bool DeleteTitle(RoleInfo& role, const std::string& title, std::string* err = nullptr);
