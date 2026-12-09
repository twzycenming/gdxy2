#pragma once
// 任务怪表工具（B2 拆分：原 main.cpp 第 112~218 行，逐字搬出，逻辑未改）
//   任务名 ↔ lua 脚本路径 ↔ 刷怪规则 → 落一条 QuestStore::MonsterInfo
//   以及把 lua string.format 模板填成 NPC 台词

#include <string>

#include "core/QuestStore.hpp"   // QuestStore::MonsterInfo

// QuestCatalog 的 script 是相对 task 目录（"打海盗.lua" / "日常\\日常_抓鬼任务.lua"），
// TaskMonsterData 的 script 是 "scripts/task/..."，这里做一次换算。
// 注意：返回的是内部 static 缓冲的地址，调用方不要保存指针、也不要跨线程用。
const char* TaskMonsterScriptOfQuest(const char* questName);

// QuestCatalog 里 script 反查任务名（SpawnTaskMonsters 读任务存档用）；同上返回内部缓冲。
const char* QuestNameOfScript(const char* taskScript);

// 取任务刷怪规则里该脚本的目标图，再在图上随机一个可走格（lua 地图:随机坐标）
bool MakeTaskMonsterInfo(const char* script, QuestStore::MonsterInfo* mi);

// 把 lua string.format 的模板填成 NPC 台词。
//   普通台词：%s 依次是 位置、怪名（各脚本自己的顺序）
//   带地图链接（#m({%s,%s,%s})%s#m）：按 lua 打图任务 的顺序 位置 / 地图名 / 格x / 格y / 怪名 / 剩余分钟
std::string FillQuestTalk(const char* tmpl, const std::string& loc, const std::string& monName);
std::string FillQuestTalk(const char* tmpl, const QuestStore::MonsterInfo& mi);
