#pragma once
// ============================================================================
//  QuestStore -- 任务存档（game.db 的「任务」表）
//
//  lua 口径：
//    数据库\存档.lua:120 角色创建    —— 建号只插角色行，不写任务
//    对象\角色\角色.lua:65-71        —— 首次登录（角色数据里 新手剧情 还没 true）时
//                                       self.新手剧情 = true
//                                       __沙盒.生成任务{名称='新手剧情'}    → 任务_添加
//                                       __沙盒.生成任务{名称='引导_升级检测'} → 任务_添加
//                                       后者 是否隐藏=true，任务窗口不显示（所以任务栏只看到 1 条）
//    对象\任务\任务.lua:97 取存档数据 —— 存档字段 rid / nid / 名称 / 获得时间 / 数据
//
//  本工程任务表的元数据（类型/别名/是否可取消/详情/是否BUFF/是否隐藏）不落库，
//  统一从 QuestCatalog（lua 任务脚本静态表）按 名称 查；库里只放
//  nid / rid / 名称 / 获得时间 / 数据 五列。
// ============================================================================

#include <string>

#include "LuaValue.hpp"

struct RoleInfo;

namespace QuestStore
{
    // 该角色是否已经有同名任务（lua 任务_添加 里 `not self:任务_获取(名称)` 的等价判断）
    bool HasQuest(long long roleId, const std::string& name);

    // 按名称给一条任务（重复给会跳过）。返回 1=新增 0=已存在/失败
    //   progress：lua 生成任务 里的 `进度=` 初值（没写就是 1）
    int AddQuest(long long roleId, const std::string& name, std::string* err = nullptr,
                 int progress = 1);

    // ---- 任务 数据 列（lua 对象\任务\任务.lua 的 self.数据）----
    //   新手剧情 这类脚本任务把 进度 / 计数 存这里；lua 存档字段名就是「数据」
    bool ReadData(long long roleId, const std::string& name, LuaValue* out);
    bool WriteData(long long roleId, const std::string& name, const LuaValue& data);

    // ---- 任务怪的位置/名字（lua 任务:生成怪物 写在任务对象上的 self.MAP/位置/怪名）----
    //   lua 打海盗.lua:42 生成怪物：
    //      self.怪名 = _随机名称(3)
    //      X,Y = map:取随机坐标()
    //      self.位置 = string.format('%s(%d,%d)', map.名称, X, Y)
    //   接任务时定下来，NPC 台词和刷怪都读它
    struct MonsterInfo
    {
        int         mapId = 0;
        int         gx = 0, gy = 0;      // 真坐标（格）
        int         shape = 0;           // 任务 NPC 外形（lua self.NPC.外形，如海岛寻人 3002）
        std::string loc;                 // "东海渔村(36,88)"（lua self.位置）
        std::string name;                // 怪名（lua self.怪名）
        long long   expireAt = 0;        // 到期时间戳（lua self.时间 = os.time() + ttl）
        bool        valid = false;
    };

    bool SetMonsterInfo(long long roleId, const std::string& name, const MonsterInfo& info);
    bool GetMonsterInfo(long long roleId, const std::string& name, MonsterInfo* out);

    // 任务详情文本：目录里的模板 + 任务怪信息填充
    //   打海盗：'#Y任务目的:#r#W去#Y%s#W击退#G#u%s#W#u(剩余%d分钟)'
    //           %s 依次是 位置 / 怪名，%d 是剩余分钟（lua 任务取详情）
    //   模板参数个数对不上（如 日常_抓鬼任务 要 9 个参数）就原样返回，避免填错位
    std::string DetailText(long long roleId, const std::string& name);

    // lua 任务:删除() —— 任务走完最后一步后从存档移除（新手剧情 进度到 18 就删）
    bool DeleteQuest(long long roleId, const std::string& name);

    // lua 角色.lua:65-71 的建号/首次登录初始化（幂等）：
    //   新手剧情 + 引导_升级检测 两条，角色数据 新手剧情 置 true
    // 返回新增条数（0 = 已经初始化过）
    int GrantNewbieQuests(RoleInfo& role, std::string* err = nullptr);
}
