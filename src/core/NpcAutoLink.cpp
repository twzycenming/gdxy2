#include "core/NpcAutoLink.hpp"

#include "core/GameData.hpp"
#include "core/MapNameTable.hpp"
#include "core/utils.hpp"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <unordered_map>
#include <vector>

namespace
{

// 一个候选落点：图号 + 格坐标 + NPC 脚本路径里的「地名段」
//   脚本路径是原典 npc.lua 的 脚本 字段，形如 npc/长安/皇宫/魏征.lua，
//   目录段就是这张图在剧情台词里被叫到的地名（长安 / 皇宫 / 灵兽村 …），
//   比「展示地图名」更贴近剧情脚本文本里写的「前往某某地方」。
struct NpcLoc
{
    int         mapId = 0;
    int         x = 0;
    int         y = 0;
    bool        isQuest = false;       // 分类=任务（同名多图时，剧情脚本要找的多是这一只）
    std::vector<std::string> segs;
};

struct NpcIndex
{
    // 名字 → 全部候选（同一名字可能出现在多张图，各自带脚本路径地名段）
    std::unordered_map<std::string, std::vector<NpcLoc>> byName;
    // 首字节 → 以此开头的名字，按长度从长到短（同位置最长匹配优先）
    std::unordered_map<char, std::vector<std::string>> byFirst;
    // 短名字 → 以它结尾、且比它长的 NPC 名（防止把长名字的后半截当短名字）
    std::unordered_map<std::string, std::vector<std::string>> longerSuffix;
    // 地图名 → 图号（同名多图时链接按名字会认错图，需要退回图号写法）
    std::unordered_map<std::string, std::vector<int>> idsByName;
    bool ok = false;
};

// 该图号有没有地图文件（口径同 core/MapUtil.cpp:MapPathById：先 newscene 再 scene）。
bool MapFileExistsById(int id)
{
    char rel[64];
    std::snprintf(rel, sizeof(rel), "newscene\\%d.map", id);
    std::string p = ResDataPathGbk(rel);
    DWORD attr = GetFileAttributesA(p.c_str());
    if (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY)) return true;
    std::snprintf(rel, sizeof(rel), "scene\\%d.map", id);
    p = ResDataPathGbk(rel);
    attr = GetFileAttributesA(p.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

bool NameIsUnique(const NpcIndex& idx, const std::string& mapName, int mapId)
{
    auto it = idx.idsByName.find(mapName);
    if (it == idx.idsByName.end()) return false;
    return it->second.size() == 1 && it->second[0] == mapId;
}

// 从 npc/<地图>/<子场景>/<名字>.lua 取目录段（去掉 "npc" 与文件名）
std::vector<std::string> ScriptSegs(const std::string& script)
{
    std::vector<std::string> segs;
    std::vector<std::string> parts;
    std::string cur;
    for (char c : script)
    {
        if (c == '/') { parts.push_back(cur); cur.clear(); }
        else cur += c;
    }
    parts.push_back(cur);
    for (std::size_t i = 0; i < parts.size(); ++i)
    {
        if (i == 0 && parts[i] == "npc") continue;       // 顶层目录
        if (i + 1 == parts.size()) continue;              // 文件名（NPC 名.lua）
        if (parts[i].size() >= 6) segs.push_back(parts[i]);
    }
    return segs;
}

const NpcIndex& Index()
{
    static const NpcIndex idx = []()
    {
        NpcIndex x;
        // 数据来源同 res/AnimFactory 的 NpcMapData.inc（同一张 data/tables/NpcMapData.dat）：
        //   { 地图编号, 外形, "名称", 格x, 格y, 方向, "脚本", "分类" }
        const GameData::Rows kv("NpcMapData", "kNpcMapTable");
        int rows = 0;
        for (int i = 0; i < kv.Size(); ++i)
        {
            const GameData::Node& r = kv[i];
            const std::string name = r[2].S();
            if (name.size() < 6) continue;       // 少于 2 个汉字（UTF-8 3 字节/字）太容易误匹配
            if (name.find('#') != std::string::npos) continue;
            if (name.find('%') != std::string::npos) continue;
            int mapId = r[0].I();
            if (mapId >= 100000 && mapId < 110000) mapId -= 100000;   // 101349 → 1349
            const int gx = r[3].I();
            const int gy = r[4].I();             // lua 口径（从地图底边算），链接直接用
            ++rows;
            std::vector<NpcLoc>& v = x.byName[name];
            bool dup = false;
            for (const auto& l : v)
                if (l.mapId == mapId && l.x == gx && l.y == gy) { dup = true; break; }
            if (dup) continue;
            NpcLoc l;
            l.mapId = mapId;
            l.x = gx;
            l.y = gy;
            l.isQuest = (std::string(r[7].S()) == "任务");   // 分类：同名多图时优先剧情任务 NPC
            l.segs = ScriptSegs(r[6].S());
            v.push_back(std::move(l));
        }
        for (const auto& kv2 : x.byName) x.byFirst[(char)kv2.first[0]].push_back(kv2.first);
        for (auto& kv2 : x.byFirst)
            std::sort(kv2.second.begin(), kv2.second.end(),
                      [](const std::string& a, const std::string& b) { return a.size() > b.size(); });
        // 地图名 → 图号（判断「按名字拼链接会不会指到另一张同名图」）
        const GameData::Rows mnRows("MapNameData", "kMapNameTable");
        for (int i = 0; i < mnRows.Size(); ++i)
        {
            const GameData::Node& r = mnRows[i];
            const std::string name = r[1].S();
            if (name.size() < 6) continue;
            std::vector<int>& ids = x.idsByName[name];
            const int id = r[0].I();
            if (std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(id);
        }
        x.ok = true;
        Log("[NPCLINK] NPC 索引：%d 个名字 / %d 行（含脚本路径地名段）\n",
            (int)x.byName.size(), rows);
        return x;
    }();
    return idx;
}

// 脚本文本里「地名(格x,格y)」的提及点（剧情详情就是照这个写的目的地）
struct Mention
{
    std::size_t end = 0;        // ')' 之后的位置
    int         x = 0;
    int         y = 0;
    std::string token;          // 地名（地图名 / 脚本路径里那个地名）
};

std::vector<Mention> ParseMentions(const std::string& text)
{
    std::vector<Mention> out;
    const std::size_t n = text.size();
    for (std::size_t i = 0; i + 2 < n; ++i)
    {
        if (text[i] != '(') continue;
        // 排除 #m( 链接括号
        if (i >= 2 && text[i - 2] == '#' && text[i - 1] == 'm') continue;
        if (i >= 1 && text[i - 1] == '[') continue;

        // 括号内：x,y（可带空格）
        std::size_t j = i + 1;
        int nums[2] = {0, 0};
        int got = 0;
        std::string cur;
        while (j < n)
        {
            const char c = text[j];
            if (c == ',' || c == ' ') { if (!cur.empty()) { if (got < 2) nums[got++] = atoi(cur.c_str()); cur.clear(); } }
            else if (c == ')') { if (!cur.empty() && got < 2) nums[got++] = atoi(cur.c_str()); break; }
            else if (c >= '0' && c <= '9') cur += c;
            else break;
            ++j;
        }
        if (got != 2 || j >= n || text[j] != ')') continue;

        // 括号前的地名：往前取连续的非 ASCII 字符（遇 # 颜色码 / 空格 / 标点 就停，
        // 这样「前往#Y长安(201,199)」取到的是「长安」而不是「前往长安」）
        std::size_t k = i;
        std::string token;
        while (k > 0)
        {
            const unsigned char pc = (unsigned char)text[k - 1];
            if (pc < 0x80) break;
            token.insert(token.begin(), text[k - 1]);
            --k;
        }
        if (token.size() < 6) continue;                         // 至少 2 个汉字
        Mention m;
        m.end = j + 1;
        m.x = nums[0];
        m.y = nums[1];
        m.token = token;
        out.push_back(std::move(m));
    }
    return out;
}

// 本次会话里「剧情脚本已确认过」的 NPC 位置（复命步骤往往不再写地图，直接复用）
std::unordered_map<std::string, NpcLoc>& Memo()
{
    static std::unordered_map<std::string, NpcLoc> m;
    return m;
}

// 选落点：按剧情脚本给的「地名 + 坐标」证据打分
//   证据①：NPC 脚本路径里的地名段（npc/长安/皇宫/魏征.lua → 长安 / 皇宫）
//          或该图的地图名，出现在这个名字前面 → 越靠近名字越可信
//   证据②：同一地名后面写了 (x,y) → 用坐标算距离，越近越可信（同名同地名的多个候选靠它分）
//   都没有时：本次会话记过这个 NPC → 复用；否则只有一张图本工程带 .map 就用它；仍不行就不加链接
bool PickLoc(const std::vector<NpcLoc>& locs, const std::string& text,
             const std::vector<Mention>& mentions, std::size_t pos, const std::string& name, NpcLoc* out)
{
    long long bestScore = -1;
    long long bestDist = 1LL << 40;
    const NpcLoc* best = nullptr;

    for (const auto& l : locs)
    {
        const std::string mapName = MapNameTable::NameOf(l.mapId);

        // ① 找候选相关的地名：脚本目录段 + 地图名
        std::vector<std::string> tokens = l.segs;
        if (mapName.size() >= 6) tokens.push_back(mapName);

        std::size_t ctxEnd = 0;
        bool hasCtx = false;
        std::string ctxToken;
        for (const std::string& t : tokens)
        {
            if (t.size() < 6) continue;
            if (pos == 0) continue;
            const std::size_t at = text.rfind(t, pos - 1);
            if (at == std::string::npos) continue;
            if (at + t.size() > pos) continue;          // 不能压在名字上
            const std::size_t end = at + t.size();
            if (!hasCtx || end > ctxEnd) { hasCtx = true; ctxEnd = end; ctxToken = t; }
        }
        if (!hasCtx) continue;

        // ② 这个地名后面有没有写坐标，用距离分胜负
        long long dist = 1LL << 40;
        for (const auto& m : mentions)
        {
            if (m.end > pos) break;                      // 只看名字前面的
            // 地名对得上（「长安城」与「长安」这种包含关系也算）才用距离
            if (m.token != ctxToken &&
                m.token.find(ctxToken) == std::string::npos &&
                ctxToken.find(m.token) == std::string::npos) continue;
            const long long dx = (long long)m.x - l.x;
            const long long dy = (long long)m.y - l.y;
            const long long d = (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy);
            if (d < dist) dist = d;
        }

        const long long score = (long long)ctxEnd;
        const bool tie = (score == bestScore && dist == bestDist);
        if (score > bestScore ||
            (score == bestScore && dist < bestDist) ||
            (tie && l.isQuest && best && !best->isQuest))
        {
            bestScore = score;
            bestDist = dist;
            best = &l;
        }
    }

    if (best)
    {
        *out = *best;
        Memo()[name] = *best;             // 剧情脚本里确认过 → 记下来给复命步骤复用
        return true;
    }

    auto memo = Memo().find(name);
    if (memo != Memo().end() && MapFileExistsById(memo->second.mapId))
    {
        *out = memo->second;
        return true;
    }

    // 只有一张图本工程带了地图文件 → 用它（其余图点了也走不到）
    const NpcLoc* only = nullptr;
    int existCount = 0;
    const NpcLoc* questOnly = nullptr;
    int questCount = 0;
    for (const auto& l : locs)
    {
        if (!MapFileExistsById(l.mapId)) continue;
        only = &l;
        ++existCount;
        if (l.isQuest) { questOnly = &l; ++questCount; }
    }
    if (existCount == 1) { *out = *only; return true; }
    // 多张图都带了地图文件：分类=任务的只有一只 → 剧情脚本找的就是它
    if (questCount == 1) { *out = *questOnly; return true; }
    return false;
}

}   // namespace

namespace NpcAutoLink
{

bool HasNpcName(const std::string& name)
{
    return Index().byName.count(name) > 0;
}

int MapCountOf(const std::string& name)
{
    auto it = Index().byName.find(name);
    return (it == Index().byName.end()) ? 0 : (int)it->second.size();
}

std::string LinkifyNpcNames(const std::string& text)
{
    const NpcIndex& idx = Index();
    if (!idx.ok || text.empty()) return text;

    const std::vector<Mention> mentions = ParseMentions(text);

    std::string out;
    out.reserve(text.size() + text.size() / 2);

    bool underline = false;        // 当前 #u 状态：我们自己加的 #u 关掉后不能改原样式
    std::size_t i = 0;
    const std::size_t n = text.size();

    auto MatchName = [&](std::size_t p, std::string* name) -> bool
    {
        auto it = idx.byFirst.find(text[p]);
        if (it == idx.byFirst.end()) return false;
        for (const std::string& cand : it->second)
        {
            if (p + cand.size() > n) continue;
            if (text.compare(p, cand.size(), cand) != 0) continue;
            auto ls = idx.longerSuffix.find(cand);
            if (ls != idx.longerSuffix.end())
            {
                bool isTail = false;
                for (const std::string& longer : ls->second)
                {
                    if (p + cand.size() < longer.size()) continue;
                    const std::size_t back = longer.size() - cand.size();
                    if (text.compare(p - back, longer.size(), longer) == 0) { isTail = true; break; }
                }
                if (isTail) continue;
            }
            *name = cand;
            return true;
        }
        return false;
    };

    while (i < n)
    {
        const char ch = text[i];
        if (ch == '#')
        {
            if (i + 1 >= n) { out.append(text, i, n - i); break; }
            const char c = text[i + 1];

            if (c == 'm')
            {
                // 已是链接：整段 #m(...)正文#m 原样搬（新手剧情/打图/抓鬼这些本来就有）
                if (i + 2 < n && text[i + 2] == '(')
                {
                    const std::size_t close = text.find("#m", i + 3);
                    if (close == std::string::npos) { out.append(text, i, n - i); break; }
                    out.append(text, i, close + 2 - i);
                    i = close + 2;
                    continue;
                }
                out.append(text, i, 2);
                i += 2;
                continue;
            }
            // 另一种 lua 链接：#[图号|x|y|$显示文字#]（坐骑剧情等 NPC 跳转用的），整段跳过
            if (c == '[')
            {
                const std::size_t close = text.find("#]", i + 2);
                if (close == std::string::npos) { out.append(text, i, n - i); break; }
                out.append(text, i, close + 2 - i);
                i = close + 2;
                continue;
            }
            if (c == 'c')
            {
                const std::size_t cnt = std::min<std::size_t>(6, n - (i + 2));
                out.append(text, i, 2 + cnt);
                i += 2 + cnt;
                continue;
            }
            if (c == 'u') underline = !underline;
            out.append(text, i, 2);
            i += 2;
            continue;
        }

        std::string name;
        if (MatchName(i, &name))
        {
            NpcLoc loc;
            auto found = idx.byName.find(name);
            if (found != idx.byName.end() && PickLoc(found->second, text, mentions, i, name, &loc))
            {
                const std::string mn = MapNameTable::NameOf(loc.mapId);
                if (!mn.empty() && mn.find('#') == std::string::npos &&
                    mn.find('%') == std::string::npos &&
                    MapFileExistsById(loc.mapId))
                {
                    const bool addU = !underline;
                    if (addU) out += "#u";
                    out += "#m({";
                    // 同名多图（如「长安」= 1001/1410/1411）按名字会认错图 → 改用图号写法
                    out += NameIsUnique(idx, mn, loc.mapId) ? mn : std::to_string(loc.mapId);
                    out += ",";
                    out += std::to_string(loc.x);
                    out += ",";
                    out += std::to_string(loc.y);
                    out += "})";
                    out += name;
                    out += "#m";
                    if (addU) out += "#u";
                    i += name.size();
                    continue;
                }
            }
            // 定不了图或地图名不能用 → 保持原样（从下一个字节继续扫，避免漏掉后面的链接）
        }

        out += ch;
        ++i;
    }
    return out;
}

}   // namespace NpcAutoLink
