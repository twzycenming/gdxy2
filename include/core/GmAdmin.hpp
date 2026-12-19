#pragma once
// ============================================================================
//  GmAdmin.hpp -- 单机 GM / 测试管理功能
//
//  lua 服务端对应的管理 RPC（2-服务端\lua\server.lua）：
//    查询角色 / 强制下线 / 修改禁言 / 修改封号 / 修改仙玉 / 添加物品
//   lua 没有“GM 管理员装备”静态表；装备走 数据库\装备生成.lua 的 生成装备。
//   单机版没有管理员权限校验，F12 面板直接对当前存档角色执行测试操作。
//
//  本文件只提供“可落库”的操作，窗口只负责显示和收集参数。
// ============================================================================

#include <string>

struct RoleInfo;

namespace GmAdmin
{
    struct Status
    {
        std::string name;
        long long level = 0;
        long long reincarn = 0;
        long long hp = 0;
        long long maxHp = 0;
        long long mp = 0;
        long long maxMp = 0;
        long long atk = 0;
        long long speed = 0;
        long long silver = 0;
        long long xianyu = 0;
        int bagCount = 0;
        int equipCount = 0;
    };

    bool BuildStatus(const RoleInfo& role, Status* out);

    // GM 测试神装：按角色性别给 6 个核心部位（武器/帽子/衣服/项链/鞋子/披风）
    //   每件都写入 lua 口径的 基本属性，并直接走 EquipFromBag 穿上；
    //   装备名都取自 装备库.lua，保证图标/部位/性别检查正常。
    //   返回成功穿上的件数；err 为失败原因。
    int GrantGmSet(RoleInfo& role, std::string* err);

    // 通用加物品：装备名走带数据 blob 的装备入库，其它走 lua 叠加规则。
    bool AddItem(RoleInfo& role, const std::string& name, int count, std::string* err);

    bool FillVitals(RoleInfo& role, std::string* err);          // 气血/魔法回满并落库
    bool SetXianYu(RoleInfo& role, long long value, std::string* err);
    // 在当前仙玉基础上增加 delta（服务端 GM 指令/F12 共用落库通道）；delta 必须 > 0
    bool AddXianYu(RoleInfo& role, long long delta, std::string* err);
    int  LevelTo(RoleInfo& role, int target, std::string* err); // 返回实际升了几级
    int  ResetActivities(RoleInfo& role, std::string* err);     // 清「活动次数_*」，返回清了几项

    // 转生任务3 造状态（GM 测试用，严格对齐 lua 转生条件）：
    //   转生=2 / 等级=142 / 经验=0 / 称谓「九天圣佛」+「火眼金睛」
    //   / 五法之一（九龙冰封）熟练度满 20000 / 卸下全部装备
    //   / 背包补「生死符」×1、「月光宝盒」×1 / 转生剧情3 进度=1
    //   最后整包落库（签名由游戏自己写，外部改档会被 ArchiveGuard 拒载）。
    bool PrepareReincarn3(RoleInfo& role, std::string* err);

    // 直接把「银子」写成指定值（GM 测试用；转生任务3 找玄阴仙子要 500W）
    bool SetSilver(RoleInfo& role, long long value, std::string* err);

    // 召唤兽转生就绪（GM 测试用）：参战召唤兽 0转/等级100/亲密100000/四维满
    //   msg 回传被改造的那只（如「小五叶 Lv100 亲密100000」）
    bool PrepareSummonReincarn(RoleInfo& role, std::string* msg, std::string* err);

    // 神兽飞升验收：造一只 类型>=5 的神兽（超级蝙蝠 Lv100 0转）+ 银子补到 6000000
    bool PrepareDivineBeast(RoleInfo& role, std::string* msg, std::string* err);
}
