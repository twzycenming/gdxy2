#pragma once
// ============================================================================
//  MapNameTable -- 「地图名 → 图号」查表（数据来自 lua\lua-Client\数据\地图库.lua）
//
//  为什么需要：聊天 / 对话 / 任务追踪里的超链接是 lua 口径的
//      #m({东海渔村,45,158})御武盟盟主#m
//  也就是「地图名 + 格坐标」，而不是图号。要判断「同图寻路」还是「跨图跳转」，
//  必须先按名字把图号找出来。
//
//  lua 地图库里同一个名字可能对应多个图号（历史命名重复，例如
//  东海渔村 = 101464 和 1208），所以 FindId 要求调用方传一个「这张图在不在」的
//  判定（本工程就是 MapPathById() 能不能找到 .map 文件），按顺序取第一个可用的。
//
//  生成物：src\core\MapNameData.inc（tools\gen_map_names.py，勿手改）
// ============================================================================

#include <functional>
#include <string>
#include <vector>

namespace MapNameTable
{

// name → 图号；exists 为空表示不校验。找不到（或同名全部不可用）返回 0
int FindId(const std::string& name, const std::function<bool(int)>& exists);

// name → 全部同名候选图号（按表内顺序、长号已折成短号、去重）。
//   同名多图（如 东海渔村 = 101464→1464 和 1208）时，调用方可以按「当前图 / 跳转可达」再挑一次，
//   不能只认表里第一个有 .map 的（别名图 1464 在跳转网络里没有边，跨图寻路会直接失败）。
std::vector<int> IdsOf(const std::string& name);

// 图号 → 名字（第一个对得上的）；查不到返回空串
std::string NameOf(int id);

// 表项数（自检日志用）
int Count();

} // namespace MapNameTable
