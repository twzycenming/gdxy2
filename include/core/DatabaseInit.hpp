//DatabaseInit.hpp
//  单机版不再建库、不再写死角色：DB 就是 lua 服务端那套同构的 sqlite（data/game.db），
//  角色由登录页的「创建角色」写入，读档按 id 取。
#pragma once

#include <filesystem>
#include <fstream>
#include <ctime>
#include <string>
#include <vector>

#include "LuaValue.hpp"
#include "SQLiteDB.h"
#include "utils.hpp"

// 连接并校验数据库（表结构不对就报错，不自动建库/建表/插角色）
bool InitGameDatabase();

const std::string& GetDatabaseError();

// 键名统一走"编码自适应"：库里 数据/blob 与表的列名都是 UTF-8，
// 源码字面量无论是 GBK（老文件）还是 UTF-8（main.cpp 转码后）都能正确命中。
inline std::string U(const char* s)
{
    return ToUtf8Auto(s);
}

struct RoleInfo
{
    SQLiteDB::Row row;
    LuaValue data;
    //时间戳转字符串
    std::string DBTime(const char* key) const
    {
        auto it = row.find(U(key));
        if(it == row.end())
            return "";
        std::time_t t =(std::time_t)SQLiteDB::ToInt(it->second);
        std::tm* tm =std::localtime(&t);
        char buf[64];
        std::strftime(buf,sizeof(buf),"%Y-%m-%d %H:%M:%S",tm);
        return buf;
    }
    //字段数字
    long long DBNum(const char* key) const
    {
        auto it = row.find(U(key));
        if(it == row.end())
            return 0;
        return SQLiteDB::ToInt(it->second);
    }
    //字段字符串（转 GBK 给 printf 用）
    std::string DBStr(const char* key) const
    {
        auto it = row.find(U(key));
        if(it == row.end())
            return "";
        return SQLiteDB::ToString(it->second);   // 直接 UTF-8（控制台/日志已是 UTF-8）
    }
    //table数字
    long long DataNum(const char* key) const
    {
        if (!HasData()) return 0;              // 新角色还没有 数据 blob
        return data[U(key)].AsNum();
    }
    //table 里有没有这个键（不触发 LuaValue 的“不存在字段”打印）
    bool DataHas(const char* key) const
    {
        return HasData() && data.Has(U(key));
    }
    //table数字（缺键用默认值，不打印警告）—— 给 lua 有默认值的字段（如 师贡）用
    long long DataNumDefault(const char* key, long long def = 0) const
    {
        if (!DataHas(key)) return def;
        return data[U(key)].AsNum();
    }
    //table字符串（缺键返回空串，不打印警告）
    std::string DataStrDefault(const char* key, const std::string& def = std::string()) const
    {
        if (!DataHas(key)) return def;
        return data[U(key)].AsStr();
    }
    //table字符串
    std::string DataStr(const char* key) const
    {
        if (!HasData()) return "";
        return data[U(key)].AsStr();
    }
    //table二级数字
    long long DataNum2(const char* tabKey,const char* fieldKey) const
    {
        if (!HasData()) return 0;
        return data[U(tabKey)][U(fieldKey)].AsNum();
    }
    //table二级字符串
    std::string DataStr2(const char* tabKey,const char* fieldKey) const
    {
        if (!HasData()) return "";
        return data[U(tabKey)][U(fieldKey)].AsStr();
    }
    //字符串数组
    std::vector<std::string>
    DataStrArray(const char* key) const
    {
        std::vector<std::string> result;
        auto& arr =data[U(key)].AsArray();
        for(const auto& v : arr)
        {
            result.push_back(v.AsStr());
        }
        return result;
    }
    //数字数组
    std::vector<long long>
    DataNumArray(const char* key) const
    {
        std::vector<long long> result;
        auto& arr =data[U(key)].AsArray();
        for(const auto& v : arr)
        {
            result.push_back(v.AsNum());
        }
        return result;
    }
    //二级table
    const LuaArray& DataArray(const char* key) const
    {
        return data[U(key)].AsArray();
    }
    bool HasData() const { return data.type != LuaValue::Type::Nil; }
};

// 角色选择页要用的轻量信息（名字用 UTF-8 原文，界面直接渲染）
struct RoleBrief
{
    long long   id      = 0;
    std::string nid;
    std::string name;      // UTF-8
    int         shape   = 0;
    int         icon    = 0;
    int         level   = 0;
    int         reincarn= 0;
    int         sex     = 0;   // 1 男 / 2 女
    int         race    = 0;   // 1 人 / 2 魔 / 3 仙 / 4 鬼
    long long   created = 0;
};

// 角色表读取（单机：最多 6 个，按 id 升序）
bool ListRoles(std::vector<RoleBrief>& out, int limit = 6);

bool RoleNameExists(const std::string& utf8Name);

// lua 对象:改名(r)：检查重名并把角色.名称落库
bool RoleRename(long long roleId, const std::string& utf8Name, std::string* err = nullptr);

// 建角色：完全照 lua 存档.角色创建 的写法，只插 8 列（uid/nid/创建时间/名称/外形/性别/种族/头像）
// 返回新角色 id，0 = 失败（err 里是给玩家看的 UTF-8 文案）
long long CreateRole(const std::string& utf8Name, int shape, std::string& err);

// 按 id 读一个角色（含 数据 blob）
bool LoadRole(long long roleId, RoleInfo& role);

// 随机角色名：直接读客户端 lua 的 界面/登录/随机名称.lua（姓库/单字/双字 三张表）
std::string RandomRoleName();

bool SaveRoleField(long long roleId,const std::string& fieldName,const SQLiteDB::Value& value);
bool SaveRoleData(long long roleId,const LuaValue& data);
