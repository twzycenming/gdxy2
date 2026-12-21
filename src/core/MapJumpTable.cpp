#include <vector>
#include "core/GameData.hpp"   // 运行时数据表（.inc 已改为从 data/tables/*.dat 装配）

#include "core/MapJumpTable.hpp"
#include "utils.hpp"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <string>

namespace
{
// 生成的静态表（tools/gen_map_jumps.py -> src/core/MapJumpData.inc）
#include "MapJumpData.inc"

int NormalizeJumpMapId(int id)
{
    return (id >= 100000 && id < 110000) ? id - 100000 : id;
}

std::string JumpFsPath(const std::string& utf8)
{
#if defined(_WIN32)
    return Utf8ToGbk(utf8);
#else
    return utf8;
#endif
}

bool FileExistsForJump(const std::string& utf8)
{
    FILE* f = std::fopen(JumpFsPath(utf8).c_str(), "rb");
    if (!f) return false;
    std::fclose(f);
    return true;
}

std::string FindJumpIncSource()
{
    static const char* kCandidates[] = {
        "tools/inc加密/inc原文件/MapJumpData.inc",
        "D:/c++/gdxy2/tools/inc加密/inc原文件/MapJumpData.inc",
        "../tools/inc加密/inc原文件/MapJumpData.inc",
    };
    for (size_t i = 0; i < sizeof(kCandidates) / sizeof(kCandidates[0]); ++i)
        if (FileExistsForJump(kCandidates[i])) return kCandidates[i];
    return std::string();
}

bool ReadWholeFile(const std::string& utf8Path, std::string& out)
{
    FILE* f = std::fopen(JumpFsPath(utf8Path).c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    long n = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (n < 0) { std::fclose(f); return false; }
    out.resize((size_t)n);
    const size_t got = n > 0 ? std::fread(&out[0], 1, (size_t)n, f) : 0;
    std::fclose(f);
    return got == (size_t)n;
}

bool WriteWholeFile(const std::string& utf8Path, const std::string& data)
{
    const std::string fs = JumpFsPath(utf8Path);
    const std::string tmp = fs + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) return false;
    const size_t put = data.empty() ? 0 : std::fwrite(data.data(), 1, data.size(), f);
    const bool ok = (put == data.size()) && (std::fflush(f) == 0) && !std::ferror(f);
    std::fclose(f);
    if (!ok) { std::remove(tmp.c_str()); return false; }
    std::remove(fs.c_str());
    if (std::rename(tmp.c_str(), fs.c_str()) != 0)
    {
        std::remove(tmp.c_str());
        return false;
    }
    return true;
}

std::string TrimCopy(const std::string& s, size_t* a = nullptr, size_t* b = nullptr)
{
    size_t i = 0, j = s.size();
    while (i < j && std::isspace((unsigned char)s[i])) ++i;
    while (j > i && std::isspace((unsigned char)s[j - 1])) --j;
    if (a) *a = i;
    if (b) *b = j;
    return s.substr(i, j - i);
}

bool ReplaceJumpEntryCoords(const std::string& src, int targetIndex, int mapId,
                            int gx, int gy, std::string& out, std::string& err)
{
    const size_t keyPos = src.find("kMapJumpTable");
    if (keyPos == std::string::npos) { err = "原文件里找不到 kMapJumpTable"; return false; }
    const size_t eq = src.find('=', keyPos);
    const size_t arrayOpen = (eq == std::string::npos) ? std::string::npos : src.find('{', eq);
    if (arrayOpen == std::string::npos) { err = "原文件表结构不完整"; return false; }

    int depth = 1;
    int entryIdx = 0;
    size_t entryStart = 0, entryEnd = std::string::npos;
    bool inStr = false, inLine = false, inBlock = false;
    for (size_t i = arrayOpen + 1; i < src.size(); ++i)
    {
        const char c = src[i];
        const char n = (i + 1 < src.size()) ? src[i + 1] : '\0';
        if (inLine) { if (c == '\n') inLine = false; continue; }
        if (inBlock) { if (c == '*' && n == '/') { inBlock = false; ++i; } continue; }
        if (inStr)
        {
            if (c == '\\' && i + 1 < src.size()) ++i;
            else if (c == '"') inStr = false;
            continue;
        }
        if (c == '/' && n == '/') { inLine = true; ++i; continue; }
        if (c == '/' && n == '*') { inBlock = true; ++i; continue; }
        if (c == '"') { inStr = true; continue; }
        if (c == '{')
        {
            if (depth == 1) entryStart = i;
            ++depth;
        }
        else if (c == '}')
        {
            --depth;
            if (depth == 1)
            {
                if (entryIdx == targetIndex) { entryEnd = i; break; }
                ++entryIdx;
            }
            else if (depth == 0) break;
        }
    }
    if (entryEnd == std::string::npos)
    {
        err = "原文件里找不到第 " + std::to_string(targetIndex) + " 行跳转数据";
        return false;
    }

    // 把该行 { mid, gx, gy, tid, tx, ty, isNpc, "desc" } 按顶层逗号拆字段
    struct Span { size_t s, e; };
    std::vector<Span> fields;
    bool fStr = false, fLine = false, fBlock = false;
    int fDepth = 0;
    size_t fieldStart = entryStart + 1;
    for (size_t i = entryStart + 1; i < entryEnd; ++i)
    {
        const char c = src[i];
        const char n = (i + 1 < entryEnd) ? src[i + 1] : '\0';
        if (fLine) { if (c == '\n') fLine = false; continue; }
        if (fBlock) { if (c == '*' && n == '/') { fBlock = false; ++i; } continue; }
        if (fStr)
        {
            if (c == '\\' && i + 1 < entryEnd) ++i;
            else if (c == '"') fStr = false;
            continue;
        }
        if (c == '/' && n == '/') { fLine = true; ++i; continue; }
        if (c == '/' && n == '*') { fBlock = true; ++i; continue; }
        if (c == '"') { fStr = true; continue; }
        if (c == '{' || c == '[' || c == '(') { ++fDepth; continue; }
        if (c == '}' || c == ']' || c == ')') { --fDepth; continue; }
        if (c == ',' && fDepth == 0)
        {
            size_t a = 0, b = 0;
            TrimCopy(src.substr(fieldStart, i - fieldStart), &a, &b);
            fields.push_back({ fieldStart + a, fieldStart + b });
            fieldStart = i + 1;
        }
    }
    {
        size_t a = 0, b = 0;
        TrimCopy(src.substr(fieldStart, entryEnd - fieldStart), &a, &b);
        fields.push_back({ fieldStart + a, fieldStart + b });
    }
    if (fields.size() < 7)
    {
        err = "跳转数据字段不足";
        return false;
    }

    const std::string midTok = src.substr(fields[0].s, fields[0].e - fields[0].s);
    const int origMid = NormalizeJumpMapId(std::atoi(midTok.c_str()));
    if (origMid != mapId)
    {
        err = "原文件第 " + std::to_string(targetIndex) + " 行地图号不匹配(" +
              std::to_string(origMid) + " != " + std::to_string(mapId) + ")";
        return false;
    }
    if (fields[1].e < fields[1].s || fields[2].e < fields[2].s) { err = "坐标字段异常"; return false; }

    out = src;
    // 从后往前替换，避免前面的偏移失效
    out.replace(fields[2].s, fields[2].e - fields[2].s, std::to_string(gy));
    out.replace(fields[1].s, fields[1].e - fields[1].s, std::to_string(gx));
    return true;
}
}  // namespace

namespace MapJumpTable
{

int Count()
{
    return kMapJumpRowCount;
}

const MapJumpEntry* All()
{
    return kMapJumpTable.data();
}

std::vector<const MapJumpEntry*> ExitsFrom(int mapId)
{
    std::vector<const MapJumpEntry*> out;
    for (int i = 0; i < kMapJumpRowCount; ++i)
        if (kMapJumpTable[i].mid == mapId) out.push_back(&kMapJumpTable[i]);
    return out;
}

// lua 我的函数.lua:13 findPaths —— 同样以目标图为 key 做 BFS，
// 先到先得即为最短（lua 原版是逐层展开再挑最短，层序遍历等价）
std::vector<const MapJumpEntry*> FindPath(int fromMap, int toMap)
{
    std::vector<const MapJumpEntry*> out;
    if (fromMap == toMap) return out;

    std::map<int, const MapJumpEntry*> parent;   // 目标图 → 走到它的那条跳转
    std::map<int, bool> seen;
    seen[fromMap] = true;

    std::deque<int> q;
    q.push_back(fromMap);

    while (!q.empty())
    {
        const int cur = q.front();
        q.pop_front();
        // 同一跳优先「踩点」：地上有看得见的门就先走到门口踩上去，
        // 本图没有踩点出口时才退而用 NPC 传送（jump.lua 的 isNpc 标记）
        for (int pass = 0; pass < 2; ++pass)
        {
            for (int i = 0; i < kMapJumpRowCount; ++i)
            {
                const MapJumpEntry& e = kMapJumpTable[i];
                if (e.mid != cur) continue;
                if ((e.isNpc != 0) != (pass != 0)) continue;
                if (seen.find(e.tid) != seen.end()) continue;
                seen[e.tid] = true;
                parent[e.tid] = &e;
                if (e.tid == toMap)
                {
                    // 回溯成链
                    std::vector<const MapJumpEntry*> chain;
                    int k = toMap;
                    while (k != fromMap)
                    {
                        auto it = parent.find(k);
                        if (it == parent.end()) return std::vector<const MapJumpEntry*>();
                        chain.push_back(it->second);
                        k = it->second->mid;
                    }
                    for (int n = (int)chain.size() - 1; n >= 0; --n) out.push_back(chain[n]);
                    return out;
                }
                q.push_back(e.tid);
            }
        }
    }
    return out;
}

int IndexOf(const MapJumpEntry* e)
{
    if (!e || kMapJumpTable.empty()) return -1;
    const MapJumpEntry* base = kMapJumpTable.data();
    if (e < base || e >= base + kMapJumpTable.size()) return -1;
    return (int)(e - base);
}

bool SaveSourcePositionInInc(int tableIndex, int mapId, int gx, int gy, std::string* err)
{
    if (tableIndex < 0 || tableIndex >= kMapJumpRowCount)
    {
        if (err) *err = "跳转点行号超出范围";
        return false;
    }
    if (gx < 0 || gy < 0)
    {
        if (err) *err = "坐标不能为负数";
        return false;
    }
    const std::string srcPath = FindJumpIncSource();
    if (srcPath.empty())
    {
        if (err) *err = "找不到 tools/inc加密/inc原文件/MapJumpData.inc";
        return false;
    }
    std::string src;
    if (!ReadWholeFile(srcPath, src))
    {
        if (err) *err = "读取 MapJumpData.inc 失败";
        return false;
    }
    std::string out, parseErr;
    if (!ReplaceJumpEntryCoords(src, tableIndex, mapId, gx, gy, out, parseErr))
    {
        if (err) *err = parseErr;
        return false;
    }
    if (!WriteWholeFile(srcPath, out))
    {
        if (err) *err = "写入 MapJumpData.inc 失败";
        return false;
    }
    // 当前进程内存表也跟着改，本局回图重建传送点时不会又变回旧坐标
    kMapJumpTable[tableIndex].gx = gx;
    kMapJumpTable[tableIndex].gy = gy;
    return true;
}

} // namespace MapJumpTable
