// ===========================================================================
//  platform/android_apk_reader.cpp
//  ---------------------------------------------------------------------------
//  最小 zip 读取器（只读、支持 stored / deflate），用于从 APK 里取 assets。
//  实现要点：
//    · EOCD 从文件末尾 64 KB 内倒着找签名
//    · 中央目录整段读进内存再解析（条目数万级也只占几 MB）
//    · 解压用 zlib 的 raw inflate（windowBits = -15）
//  只在 __ANDROID__ 下参与编译。
// ===========================================================================
#if defined(__ANDROID__)

#include "android_apk_reader.h"

#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <zlib.h>

namespace apkfs {
namespace {

const uint32_t kEocdSig  = 0x06054b50;
const uint32_t kCdSig    = 0x02014b50;
const uint32_t kLocalSig = 0x04034b50;

inline uint16_t U16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
inline uint32_t U32(const uint8_t* p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

struct Entry {
    std::string name;
    uint16_t    method     = 0;
    uint32_t    compSize   = 0;
    uint32_t    uncompSize = 0;
    uint32_t    localOff   = 0;
};

// 读整个中央目录；成功返回 true
bool LoadCentralDirectory(const std::string& apkPath, std::vector<Entry>& entries)
{
    FILE* f = ::fopen(apkPath.c_str(), "rb");
    if (!f) return false;

    bool ok = false;
    uint8_t* cd = nullptr;

    do {
        if (::fseek(f, 0, SEEK_END) != 0) break;
        const long fileSize = ::ftell(f);
        if (fileSize <= 22) break;

        // ---- 找 EOCD ----
        const long tailLen = (fileSize < 65557) ? fileSize : 65557;
        std::vector<uint8_t> tail((size_t)tailLen);
        if (::fseek(f, fileSize - tailLen, SEEK_SET) != 0) break;
        if (::fread(tail.data(), 1, tail.size(), f) != tail.size()) break;

        long eocdPos = -1;
        for (long i = (long)tail.size() - 22; i >= 0; --i) {
            if (U32(&tail[(size_t)i]) == kEocdSig) { eocdPos = i; break; }
        }
        if (eocdPos < 0) break;

        const uint8_t* e = &tail[(size_t)eocdPos];
        const uint32_t totalEntries = U16(e + 10);
        const uint32_t cdSize       = U32(e + 12);
        const uint32_t cdOffset     = U32(e + 16);

        if (cdSize == 0 || cdSize > (uint32_t)fileSize) break;

        cd = (uint8_t*)::malloc(cdSize);
        if (!cd) break;
        if (::fseek(f, (long)cdOffset, SEEK_SET) != 0) break;
        if (::fread(cd, 1, cdSize, f) != cdSize) break;

        uint32_t off = 0;
        for (uint32_t i = 0; i < totalEntries; ++i) {
            if (off + 46 > cdSize) break;
            const uint8_t* p = cd + off;
            if (U32(p) != kCdSig) break;

            Entry en;
            en.method     = U16(p + 10);
            en.compSize   = U32(p + 20);
            en.uncompSize = U32(p + 24);
            const uint16_t nameLen  = U16(p + 28);
            const uint16_t extraLen = U16(p + 30);
            const uint16_t cmtLen   = U16(p + 32);
            en.localOff   = U32(p + 42);

            if (off + 46 + nameLen > cdSize) break;
            en.name.assign((const char*)(p + 46), nameLen);
            entries.push_back(std::move(en));

            off += 46u + nameLen + extraLen + cmtLen;
        }
        ok = true;
    } while (false);

    if (cd) ::free(cd);
    ::fclose(f);
    return ok;
}

bool LoadEntriesCached(const std::string& apkPath, std::vector<Entry>& entries)
{
    static std::string cachedPath;
    static std::vector<Entry> cached;
    if (!cached.empty() && cachedPath == apkPath) { entries = cached; return true; }

    std::vector<Entry> tmp;
    if (!LoadCentralDirectory(apkPath, tmp) || tmp.empty()) return false;
    cachedPath = apkPath;
    cached = tmp;
    entries = std::move(tmp);
    return true;
}

} // namespace

// ===========================================================================
std::string FindApkPath()
{
    FILE* f = ::fopen("/proc/self/maps", "r");
    if (!f) return std::string();

    std::string found;
    char line[2048];
    while (::fgets(line, sizeof(line), f)) {
        // 形态一（extractNativeLibs=false，Android 6+ 常见）：
        //   ... /data/app/~~xx==/com.GGELUA.game-1/base.apk!/lib/x86/libmain.so
        const char* bang = std::strstr(line, ".apk!/");
        if (bang) {
            const char* end = bang + 4;                 // 指向 ".apk" 之后
            const char* start = line;
            for (const char* q = end; q > line; --q) {
                if (*q == ' ') { start = q + 1; break; }
            }
            found.assign(start, (size_t)(end - start));
            break;
        }

        // 形态二（lib 被安装器解压出来，模拟器/老系统常见）：
        //   ... /data/app/com.GGELUA.game-1/lib/x86/libmain.so
        // 此时 apk 与 lib 同级：/data/app/com.GGELUA.game-1/base.apk
        const char* libSeg = std::strstr(line, "/lib/");
        if (libSeg && std::strstr(line, "/data/app/")) {
            const char* start = line;
            for (const char* q = libSeg; q > line; --q) {
                if (*q == ' ') { start = q + 1; break; }
            }
            std::string apk(start, (size_t)(libSeg - start));
            apk += "/base.apk";
            if (::access(apk.c_str(), R_OK) == 0) { found = apk; break; }
        }
    }
    ::fclose(f);
    return found;
}

// ===========================================================================
bool EntryInfo(const std::string& apkPath, const std::string& entryName,
               uint32_t* compressedSize, uint32_t* uncompressedSize, uint16_t* method)
{
    std::vector<Entry> entries;
    if (!LoadEntriesCached(apkPath, entries)) return false;

    for (const auto& e : entries) {
        if (e.name == entryName) {
            if (compressedSize)   *compressedSize   = e.compSize;
            if (uncompressedSize) *uncompressedSize = e.uncompSize;
            if (method)           *method           = e.method;
            return true;
        }
    }
    return false;
}

bool ReadEntry(const std::string& apkPath, const std::string& entryName, std::vector<uint8_t>& out)
{
    std::vector<Entry> entries;
    if (!LoadEntriesCached(apkPath, entries)) return false;

    const Entry* hit = nullptr;
    for (const auto& e : entries) {
        if (e.name == entryName) { hit = &e; break; }
    }
    if (!hit) return false;

    FILE* f = ::fopen(apkPath.c_str(), "rb");
    if (!f) return false;

    bool ok = false;
    do {
        // ---- 本地文件头 ----
        uint8_t lh[30];
        if (::fseek(f, (long)hit->localOff, SEEK_SET) != 0) break;
        if (::fread(lh, 1, sizeof(lh), f) != sizeof(lh)) break;
        if (U32(lh) != kLocalSig) break;

        const uint16_t nameLen  = U16(lh + 26);
        const uint16_t extraLen = U16(lh + 28);
        if (::fseek(f, (long)hit->localOff + 30 + nameLen + extraLen, SEEK_SET) != 0) break;

        std::vector<uint8_t> comp(hit->compSize);
        if (hit->compSize && ::fread(comp.data(), 1, comp.size(), f) != comp.size()) break;

        if (hit->method == 0) {                       // stored
            out = std::move(comp);
            ok = true;
        } else if (hit->method == 8) {                // deflate
            out.resize(hit->uncompSize ? hit->uncompSize : 1);
            z_stream zs;
            std::memset(&zs, 0, sizeof(zs));
            if (inflateInit2(&zs, -15) != Z_OK) break;
            zs.next_in  = comp.data();
            zs.avail_in = (uInt)comp.size();
            zs.next_out  = out.data();
            zs.avail_out = (uInt)out.size();
            const int rc = inflate(&zs, Z_FINISH);
            inflateEnd(&zs);
            if (rc == Z_STREAM_END) {
                out.resize(zs.total_out);
                ok = true;
            } else {
                out.clear();
            }
        }
    } while (false);

    ::fclose(f);
    return ok;
}

// ===========================================================================
bool ListDir(const std::string& apkPath, const std::string& dirPrefix,
             std::vector<std::string>& entryNames)
{
    std::vector<Entry> entries;
    if (!LoadEntriesCached(apkPath, entries)) return false;

    std::string prefix = dirPrefix;
    if (!prefix.empty() && prefix.back() != '/') prefix.push_back('/');

    entryNames.clear();
    for (const auto& e : entries) {
        if (e.name.compare(0, prefix.size(), prefix) != 0) continue;
        const std::string rest = e.name.substr(prefix.size());
        if (rest.empty()) continue;
        if (rest.find('/') != std::string::npos) continue;   // 只取直接子项
        entryNames.push_back(e.name);
    }
    return true;
}

bool ListTree(const std::string& apkPath, const std::string& dirPrefix,
              std::vector<std::string>& entryNames)
{
    std::vector<Entry> entries;
    if (!LoadEntriesCached(apkPath, entries)) return false;

    std::string prefix = dirPrefix;
    if (!prefix.empty() && prefix.back() != '/') prefix.push_back('/');

    entryNames.clear();
    for (const auto& e : entries) {
        if (e.name.compare(0, prefix.size(), prefix) != 0) continue;
        if (!e.name.empty() && e.name.back() == '/') continue;   // 目录项
        entryNames.push_back(e.name);
    }
    return true;
}

} // namespace apkfs

#endif // __ANDROID__