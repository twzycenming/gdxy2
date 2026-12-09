#pragma once
// ============================================================================
//  QuestCatalog -- lua 任务目录（静态表）
//
//  数据由 tools/gen_quest_catalog.py 从
//      lua\scripts-Server配置\task\**\*.lua
//  抽取生成到 src\core\QuestCatalog.inc，本模块只做查表。
//
//  lua 口径（对象\任务\任务.lua）：
//    · 任务元数据（名称/类型/别名/是否可取消/是否BUFF/是否隐藏）来自任务脚本的
//      `local 任务 = { ... }` 表，不在数据库 schema 里
//    · 详情 = 任务取详情(玩家)，缺省回落 '无详情'（本表取 lua 初始进度那一段）
//    · 任务窗（角色_打开任务窗口）过滤 是否BUFF / 是否隐藏 的任务
//
//  nid：lua 是运行期 _生成ID() 生成、不固定；本工程给每份脚本一个固定 nid
//  （7101 起，按 新手剧情 → 类型 → 名称 排序），保证存档与目录能对上。
// ============================================================================

#include <string>

struct QuestDef
{
    int         nid = 0;            // 固定 nid（7101 起）
    const char* name = "";          // 名称
    const char* type = "";          // 类型（任务窗分类名，缺省"其它任务"）
    const char* alias = "";         // 别名（任务窗显示名，缺省用 名称）
    bool        canCancel = true;   // 是否可取消
    bool        isBuff = false;     // 是否BUFF（任务窗不显示）
    bool        isHidden = false;   // 是否隐藏（任务窗不显示）
    const char* detail = "";        // 详情（lua 初始进度那段富文本；动态任务为 format 模板）
    const char* script = "";        // 来源脚本（相对 task 目录，便于对照 lua）
};

namespace QuestCatalog
{
    const QuestDef* All();
    int Count();

    // 按名称查（lua 生成任务 { 名称 = 'xxx' } 的入口）；查不到返回 nullptr
    const QuestDef* FindByName(const std::string& name);
    const QuestDef* FindByNid(int nid);

    // lua 角色_打开任务窗口 的过滤口径：BUFF / 隐藏 不进任务栏
    bool Visible(const QuestDef& d);

    // 任务的详情文本；查不到目录时回落 lua 的 '无详情'
    std::string DetailOf(const std::string& name);
    // 任务窗显示名：有别名用别名（lua v.别名 or v.名称）
    std::string DisplayNameOf(const std::string& name);
    // 分类名：类型为空时回落 '其它任务'
    std::string TypeOf(const std::string& name);
}
