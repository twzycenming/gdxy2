// MountStore.hpp
//  单机版坐骑存档：对齐 lua 服务端
//    对象/坐骑/坐骑.lua
//    数据库/存档属性_坐骑.lua
//    数据库/坐骑信息库.lua
//    数据库/经验库.lua 的 坐骑经验库
//  表「坐骑」列：nid/rid/名称/等级/几座/获得时间/数据
//  数据 blob：种族/体力/最大体力/经验/最大经验/灵性/力量/根骨/初灵/初力/初根/
//            管制/技能/是否乘骑
#pragma once

#include <string>
#include <vector>

namespace MountStore
{
    struct Skill
    {
        std::string nid;
        std::string name;
        int         proficiency = 0;   // 熟练度 0..100000
    };

    struct Mount
    {
        std::string nid;
        long long   rid = 0;
        std::string name;
        int         seat = 0;      // 几座 1..6
        int         race = 0;      // 生成时的角色种族 1..4
        int         level = 0;
        int         stamina = 1000;
        int         maxStamina = 1000;
        long long   exp = 0;
        long long   maxExp = 15;
        int         ling = 0;      // 当前灵性（等级成长后的值）
        int         li = 0;        // 当前力量
        int         gugen = 0;     // 当前根骨
        int         initLing = 0;  // 初灵
        int         initLi = 0;    // 初力
        int         initGugen = 0; // 初根
        bool        riding = false;
        long long   obtained = 0;
        std::vector<std::string> controlNids;  // 管制的召唤兽 nid
        std::vector<Skill>       skills;
    };

    // lua 数据库/坐骑信息库.lua
    const char* MountName(int race, int seat);

    // lua 坐骑:取坐骑初值信息 / 取坐骑初值上限
    bool RollInitial(int race, int seat, int* ling, int* li, int* gugen,
                     std::string* err = nullptr);
    bool InitialCap(int race, int seat, int* ling, int* li, int* gugen);

    // lua 坐骑经验库[等级 + 1]；等级 0 返回 15
    long long ExpNeed(int level);

    // 一只角色最多 6 个座位的坐骑
    int MaxCount();

    // 读取角色整张「坐骑」表；roleRace 用于数据里没有种族时兜底
    bool LoadAll(long long roleId, int roleRace, std::vector<Mount>& out);
    bool LoadOne(long long roleId, int roleRace, const std::string& nid, Mount* out);

    // 对应 角色:添加坐骑(几座)：按角色种族生成一只，重复座位拒绝
    int Add(long long roleId, int race, int seat, std::string* err = nullptr,
            Mount* out = nullptr);

    // 坐骑:坐骑_乘骑(v)：全表只保留一只乘骑；false 只取消目标
    bool SetRiding(long long roleId, const std::string& nid, bool riding,
                   std::string* err = nullptr, Mount* out = nullptr);

    // 坐骑:坐骑_管制召唤(nid)：返回 1=新管制，0=取消管制，-1=失败
    int ControlSummon(long long roleId, const std::string& mountNid,
                      const std::string& summonNid, std::string* err = nullptr);
    bool ClearControl(long long roleId, const std::string& mountNid,
                      std::string* err = nullptr);

    // 坐骑:添加经验(n)：while 经验 >= 最大经验 升级；等级 100 封顶
    bool AddExp(long long roleId, const std::string& nid, long long add,
                std::string* err = nullptr, Mount* out = nullptr);

    // 坐骑:添加熟练(n)：每个技能 +n，封顶 100000
    bool AddProficiency(long long roleId, const std::string& nid, int add,
                        std::string* err = nullptr, Mount* out = nullptr);

    // 坐骑接口:学习技能 / 修改坐骑技能 / 亡魂草清空
    bool LearnSkill(long long roleId, const std::string& nid, const std::string& name,
                    std::string* err = nullptr, Mount* out = nullptr);
    bool ReplaceSkill(long long roleId, const std::string& nid,
                      const std::string& oldName, const std::string& newName,
                      std::string* err = nullptr, Mount* out = nullptr);
    bool ClearSkills(long long roleId, const std::string& nid,
                     std::string* err = nullptr);

    // 筋骨提气丸：初灵/初力/初根各自 +1，封顶 = 初值上限 + 3；随后刷新属性
    bool EnhanceInitial(long long roleId, const std::string& nid,
                        std::string* err = nullptr, Mount* out = nullptr);

    // 技能描述：对齐 9 个 scripts\skill\坐骑\*.lua 的 取描述(坐骑)
    std::string SkillDescription(const Mount& mount, const Skill& skill);

    // ---- 坐骑技能对召唤兽的实际加成（scripts\skill\坐骑\*.lua 的 计算(坐骑, 召唤)）----
    //   Lua 原样：气血/魔法/攻击/速度 按百分比加（math.floor(值*pct*0.01)），
    //   抗性/命中/连击/狂暴/忽视防御/加强仙法 按点数加（效果计算里已 ceil 到 2 位）。
    struct SkillEffect
    {
        double hpPct = 0;      // 增加HP%        （后发制人/金身不坏/心如止水）
        double mpPct = 0;      // 增加MP%        （天雷怒火/万劫不复/兴风作浪）
        double atkPct = 0;     // 增加AP%
        double spdPct = 0;     // 增加SP%

        double hit = 0;        // 抗性.命中率
        double zhiMing = 0;    // 抗性.致命几率
        double combo = 0;      // 抗性.连击率
        double kuangBao = 0;   // 抗性.狂暴几率
        double ignoreDefRate = 0;    // 抗性.忽视防御几率
        double ignoreDefDegree = 0;  // 抗性.忽视防御程度

        double kangLei = 0, kangShui = 0, kangFeng = 0, kangHuo = 0, kangGuiHuo = 0;
        double kangWuli = 0, kangZhenShe = 0, kangZhongDu = 0, kangSanShi = 0;
        double kangFengYin = 0, kangHunLuan = 0, kangHunShui = 0, kangYiWang = 0;

        double ampLei = 0, ampHuo = 0, ampGuiHuo = 0, ampShui = 0, ampFeng = 0;
    };
    bool SkillEffectOf(const Mount& mount, const Skill& skill, SkillEffect* out);
    // 创建/读取技能时补齐 nid
    std::string NewSkillNid();
} // namespace MountStore
