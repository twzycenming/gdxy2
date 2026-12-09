#include "ResLoad.h"

#include <cstdio>
#include <string>
#include <windows.h>

#include "utils.hpp"
#include "WdfManager.hpp"

static bool ReadWhole(const char* path, std::vector<uint8_t>& out)
{
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0) { fclose(f); return false; }
    out.resize((size_t)n);
    size_t rd = fread(out.data(), 1, (size_t)n, f);
    fclose(f);
    return rd == (size_t)n;
}

bool ResLoadLooseFirst(const char* rel, std::vector<uint8_t>& out, const char** srcOut)
{
    out.clear();
    if (!rel || !*rel) return false;

    // ① 解包 data 目录（lua 客户端读的就是这里）——中文目录名要先转 GBK
    if (ReadWhole(ResDataPathGbk(rel).c_str(), out) && !out.empty()) {
        if (srcOut) *srcOut = "解包";
        return true;
    }

    // ② WDF：带目录（内部路径用反斜杠）
    std::string bs(rel);
    for (auto& c : bs) if (c == '/') c = '\\';
    out.clear();
    if (WdfManager::Instance().GetResourceByName(bs, out) && !out.empty()) {
        if (srcOut) *srcOut = "WDF";
        return true;
    }

    // ③ WDF：只留文件名（大量资源在 WDF 里不带目录前缀）
    size_t p = bs.find_last_of('\\');
    if (p != std::string::npos) {
        std::string base = bs.substr(p + 1);
        out.clear();
        if (WdfManager::Instance().GetResourceByName(base, out) && !out.empty()) {
            if (srcOut) *srcOut = "WDF(裸名)";
            return true;
        }
    }
    out.clear();
    return false;
}

void ResProbe(const char* rel)
{
    std::string p = ResDataPathGbk(rel);
    std::vector<uint8_t> b;
    bool ok = ReadWhole(p.c_str(), b);
    Log("[PROBE] rel=%s path=%s fopen=%d size=%d\n", rel, p.c_str(), (int)ok, (int)b.size());
}

#if defined(GDXY2_ENABLE_DEBUG_HOOKS)
int ResScanWdfDiff(const char* dirRel, int* outTotal)
{
    int total = 0, diff = 0;
    if (outTotal) *outTotal = 0;
    if (!dirRel || !*dirRel) return 0;

    std::string dir = std::string(ResDataRootGbk()) + "\\" + dirRel;
    for (auto& c : dir) if (c == '/') c = '\\';

    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((dir + "\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) {
        Log("[WDFSCAN] 目录打不开：%s\n", dirRel);
        return 0;
    }
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;

        char rel[512];
        snprintf(rel, sizeof(rel), "%s/%s", dirRel, fd.cFileName);
        long long ls = (long long)fd.nFileSizeLow;   // 素材都远小于 4GB
        ++total;

        std::string bs(rel);
        for (auto& c : bs) if (c == '/') c = '\\';
        std::vector<uint8_t> wbuf;
        long long ws = -1;
        const char* wn = "";
        if (WdfManager::Instance().GetResourceByName(bs, wbuf) && !wbuf.empty()) { ws = (long long)wbuf.size(); wn = "带目录"; }
        else {
            wbuf.clear();
            size_t p = bs.find_last_of('\\');
            std::string base = (p == std::string::npos) ? bs : bs.substr(p + 1);
            if (WdfManager::Instance().GetResourceByName(base, wbuf) && !wbuf.empty()) { ws = (long long)wbuf.size(); wn = "裸名"; }
        }

        if (ws < 0) {
            // WDF 里没有：本来就只能用解包，不算差异
        } else if (ls != ws) {
            ++diff;
            Log("[WDFSCAN] %s 素材不同：解包=%lld / WDF(%s)=%lld\n", rel, ls, wn, ws);
        }
    } while (FindNextFileA(h, &fd));
    FindClose(h);

    Log("[WDFSCAN] %s：共 %d 个文件，解包与 WDF 字节不同 %d 个\n", dirRel, total, diff);
    if (outTotal) *outTotal = total;
    return diff;
}
#endif
