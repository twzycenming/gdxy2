#pragma once
// ============================================================================
//  Reincarn -- 人物转生（lua lua-Server\对象\角色\接口.lua:1194 转生条件检测 /
//                      1255 转生处理；转生窗口 界面\窗口\npc\转生窗口.lua）
//
//  剧情入口（lua task\转生任务1.lua，0转 102 级由 引导_升级检测 派发）：
//    进度1 孟婆台词1 → 进度2 台词2(可转生) → 菜单1 → 进度3 台词3(要三件物品)
//    → 进度3 菜单1 → 转生条件检测 → 三件物品齐全 → 打开转生窗口 → 选外形 → 转生处理
//  物品：冥钞 / 千年血参 / 二十一味清目丸（各扣 1）
//
//  转生结果（lua 1255）：
//    · 转生记录 push(旧种族*1000+旧性别)
//    · 转生+1、等级 = {15,15,60}[旧转生]、经验=0
//    · 外形/头像/原形 = 新外形；种族/性别 = 新外形的基本信息
//    · 门派技能按「同门派组、同阶位」改名成新门派技能（技能:转换）
//    · 角色_人物洗点：四维 = 等级，潜力 = 等级*4 + 转生*60
// ============================================================================

#include <string>
#include <vector>

struct RoleInfo;

namespace Reincarn
{
    struct ShapeDef
    {
        int shape;
        int race;          // 1 人 / 2 魔 / 3 仙 / 4 鬼
        int sex;           // 1 男 / 2 女
        const char* name;
        const char* schools[3];   // 该外形的 3 个门派（lua 数据库\角色.lua 基本信息[外形].门派）
    };

    const ShapeDef* Shape(int shape);
    const char*     RaceName(int race);

    // 转生窗口的候选外形（lua 转生窗口.lua 的 _男人/_女人/_男魔/... 数组）
    //   已按 转生 过滤可见数量：转生 < 2 只显示 4 个（鬼族只有 3 个）
    std::vector<int> AvatarsFor(int race, int sex, int turn);

    // 转种族 / 转生重选窗口的候选外形（转种族.lua:10-17 + 置角色数量）
    //   turn=0 显示 3 个，turn=1~2 显示 4 个，turn>=3 显示 5 个（鬼族始终 3 个）
    std::vector<int> AvatarsForChange(int race, int sex, int turn);

    // 外形介绍文本（lua 转种族.lua / 转生窗口.lua 的 _说明，逐字保留 #r 换行）
    std::string DescOf(int shape);

    // lua 接口:转生条件检测(性别) —— 返回空串表示通过，否则是 lua 原样提示
    //   gender 传 0 表示不校验「已婚不能改性别」（本工程未接婚姻，恒为不校验）
    std::string Check(const RoleInfo& role, int gender = 0);

    // lua 接口:转生处理(种族, 性别, 外形)
    //   err 返回 lua 文案；成功时 role 已被改好并落库（含 外形/原形/头像/等级/转生/性别/种族 列）
    bool Process(RoleInfo& role, int shape, std::string* err = nullptr);

    // lua 接口:换角色检测(性别) —— 空串通过，否则返回 lua 原样提示
    std::string CheckRaceChange(const RoleInfo& role, int newSex = 0);

    // 转种族（npc\黄大仙.lua → 换角色窗口 → 换角色处理）：
    //   扣 50W 银子，改 外形/头像/原形/种族/性别，门派技能同阶转换并人物洗点
    bool ChangeRace(RoleInfo& role, int race, int sex, int shape, std::string* err = nullptr);

    // 剧情进度（数据 blob 的 转生剧情 = { 进度 = n }；对应 lua 的 转生任务1 任务对象）
    int  StoryProgress(const RoleInfo& role);
    void SetStoryProgress(RoleInfo& role, int progress, bool save = true);

    // 是否已经触发过 102 级转生引导（数据 转生剧情.已引导）
    bool StoryStarted(const RoleInfo& role);
    void MarkStoryStarted(RoleInfo& role);

    // ---- 转生任务1 的三件物品（lua 转生任务1.lua:84-107）----
    //   "冥钞" / "千年血参" / "二十一味清目丸"，各扣 1；缺任何一件返回 false
    bool HasStoryItems(long long roleId);
    bool TakeStoryItems(long long roleId, std::string* err = nullptr);
    bool BagCountAtLeast(long long roleId, const std::string& name, int count);

    // lua 转生任务1.lua 的 _台词[1..3]（逐字，含 menu 段与 # 色码）
    const char* StoryText(int which);

    // ======================================================================
    //  转生任务3（lua task\转生任务3.lua，2 转 142 级由 引导_升级检测 派发）
    //    进度1 孟婆台词1(menu) → 1 → 进度2 台词2(要月光宝盒+生死符)
    //    进度2 找地藏王 → 台词3（生死符被罗刹女盗走）并推到 进度3
    //    进度3 白骨山罗刹女：第一次点 = 台词4，第二次点 = 进战斗
    //    战斗胜利 → 生死符+1、进度4
    //    进度4 找玄阴仙子 → 菜单1 扣 5000000 银子 → 得月光宝盒、进度5
    //    进度5 找孟婆 → 台词1(menu) → 1 → 条件检测 + 两件物品 → 转生窗口
    //  状态存 数据 转生剧情3 = { 进度, 对话进度, 已引导 }
    // ======================================================================
    int  Story3Progress(const RoleInfo& role);
    void SetStory3Progress(RoleInfo& role, int progress, bool save = true);
    int  Story3Talk(const RoleInfo& role);
    void SetStory3Talk(RoleInfo& role, int talk, bool save = true);
    bool Story3Started(const RoleInfo& role);
    void MarkStory3Started(RoleInfo& role);

    // 转生任务3 的两件物品：生死符 / 月光宝盒（各扣 1）
    bool HasQuest3Items(long long roleId);
    bool TakeQuest3Items(long long roleId, std::string* err = nullptr);

    // lua 转生任务3.lua 的 _台词[1..6]（逐字）
    const char* Story3Text(int which);
} // namespace Reincarn
