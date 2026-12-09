#pragma once
// ============================================================================
//  GangStore.hpp -- 帮派存档（对齐 lua 服务端 对象\帮派\帮派.lua / 对象\角色\帮派.lua）
//
//  数据库：
//    「帮派」表 nid / 名称 / 帮主 / 等级 / 数据(blob)
//    数据 blob = lua 数据库\存档属性_帮派.lua 的完整结构：
//      编号 名称 创始人 帮主 等级 帮派资金 成员数量 战绩值 建设度 名望值 威望值
//      帮战次数 帮战胜利 帮战失败 帮战等级 雇佣信息 成员列表 最大成员数量
//      核心成员 战队 响应列表 帮派仓库 申请列表 宗旨 创建时间 贸易金库 响应 守护
//
//  角色侧：
//    角色 数据 blob 的 帮派(名称) / 帮派数据 = {帮派成就,帮派贡献,守护神}
//    称谓列表 = 字符串数组，帮派称谓为「帮派名+职务」
//
//  本模块只做数据 + 规则，不碰 UI / 地图。窗口层 GangWindow 直接调用这里。
// ============================================================================

#include <string>
#include <vector>

struct RoleInfo;

namespace GangStore
{
// ---- lua 帮派.lua 的三张职位表 ----
int       TitleLimit(const std::string& title);       // 职位数量上限
int       AdminLevelOfTitle(const std::string& title); // 职位管理级别
long long SalaryOfTitle(const std::string& title);    // 每周俸禄

// ---- 列表（长安帮派总管菜单用）----
struct Brief
{
    std::string name;
    std::string founder;    // lua 响应列表里的「创始人」= 帮主
    std::string leader;
    std::string purpose;
    int         level = 1;
    int         members = 0;
    int         response = 1;
};

struct Member
{
    std::string nid;        // 角色 nid（帮派成员表 key）
    long long   id = 0;     // 角色 id
    std::string name;
    std::string title;      // 职务
    int         adminLevel = 8;
    int         level = 0;
    int         rebirth = 0;
    int         race = 0;
    int         sex = 0;
    int         model = 0;
    long long   achievement = 0;
    long long   contribution = 0;
    std::string status = "离线";
    bool        online = false;
};

struct Application
{
    std::string nid;
    std::string name;
    int         level = 0;
    int         rebirth = 0;
    int         race = 0;
    int         sex = 0;
};

struct Info
{
    std::string nid;
    std::string name;
    std::string founder;
    std::string leader;
    std::string purpose;
    int         level = 1;
    int         members = 0;
    int         maxMembers = 150;
    int         response = 1;
    long long   battleScore = 0;
    long long   funds = 0;
    long long   construction = 0;
    long long   fame = 0;
    long long   prestige = 0;
    std::vector<Member>      memberList;
    std::vector<Application> applications;
};

// 当前角色是否已在帮派里；name 返回帮派名
bool HasGang(const RoleInfo& role, std::string* name = nullptr);

// lua 帮派总管菜单 2/3：响应中（响应<10）/ 已建成（响应==10）
bool ListForRespond(std::vector<Brief>& out);
bool ListForApply(std::vector<Brief>& out);

// 当前角色帮派完整信息（含成员/申请，成员按在线→离线、管理级别升序排好）
bool LoadInfo(long long roleId, Info& out, std::string* err = nullptr);

// ---- 创建 / 响应 / 申请 ----
bool Create(RoleInfo& role, const std::string& name, const std::string& purpose,
            std::string* err = nullptr);
bool Apply(RoleInfo& role, const std::string& gangName, std::string* err = nullptr);
bool Respond(RoleInfo& role, const std::string& gangName, std::string* err = nullptr);

// ---- 管理 ----
bool Approve(RoleInfo& admin, const std::string& gangName, const std::string& applicantNid,
             std::string* err = nullptr);
bool Reject(RoleInfo& admin, const std::string& gangName, const std::string& applicantNid,
            std::string* err = nullptr);
bool ClearApplications(RoleInfo& admin, const std::string& gangName, std::string* err = nullptr);
bool Promote(RoleInfo& admin, const std::string& gangName, const std::string& targetNid,
             const std::string& title, std::string* err = nullptr);
bool Kick(RoleInfo& admin, const std::string& gangName, const std::string& targetNid,
          std::string* err = nullptr);
bool Leave(RoleInfo& role, std::string* err = nullptr);

// 帮派地图内 帮派总管：升级 / 改宗旨（帮主限定）
bool Upgrade(RoleInfo& role, std::string* err = nullptr);
bool SetPurpose(RoleInfo& role, const std::string& purpose, std::string* err = nullptr);

// 进入帮派地图：lua 帮派:进入地图 的编号规则
int  MapIdForLevel(int level);

// lua 接口:添加帮派建设(n)：建设度 +n（没有帮派就直接返回 false），返回是否落库
bool AddConstruction(RoleInfo& role, long long n, std::string* err = nullptr);

// 给角色初始化帮派数据字段（新建角色 / 老档补齐）
void EnsureRoleDefaults(RoleInfo& role);

}   // namespace GangStore
