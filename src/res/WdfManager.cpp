#include "WdfManager.hpp"
#include "utils.hpp"
#include <cstdio>
#include <windows.h>
#include <cstring>
#include <cctype>
#include <algorithm>
#include <cerrno>
#include "Was.h"

// 全局搜索目录(按优先级排列)
// 目录集中在 utils.cpp：ResWdfDir() / ResWdfDirAlt()
static const char* g_dataDirs[] = { nullptr, nullptr };  // 运行时填

bool WdfManager::LoadAll() {
    g_dataDirs[0] = ResWdfDirGbk();   // FindFirstFileA 需要 ANSI(GBK)
    g_dataDirs[1] = ResWdfDirAlt();
    int dirCount = (int)(sizeof(g_dataDirs) / sizeof(g_dataDirs[0]));
    int okCount = 0;
    static const char* exts[] = {"*.wd1","*.wd2","*.wd3", "*.wd4", "*.wd5",
        "*.wd6","*.wd7","*.wd8","*.wd9","*.wda","*.wdb","*.wdc","*.wdd","*.wde","*.wdf","*.wdg","*.wdk","*.wdm" };
    int extCount = (int)(sizeof(exts) / sizeof(exts[0]));
    for (int d = 0; d < dirCount; d++) {
        for (int e = 0; e < extCount; e++) {
            ScanAndOpenDir(g_dataDirs[d], exts[e], okCount);
        }
    }
    printf("[DONE] 成功打开 %d 个 wdf,哈希索引总数: %zu\n",okCount, mHashIndex.size());
    return okCount > 0;
}

bool WdfManager::GetResource(uint32_t hash, std::vector<uint8_t>& outBuf) {
    auto it = mHashIndex.find(hash);
    if (it == mHashIndex.end()) return false;
    return it->second->GetResource(hash, outBuf);
}

void WdfManager::PrintSummary() const {
    for (auto& p : mWdfs) {
        printf("  %s -> 资源数 %zu\n", p->Path().c_str(), p->FileCount());
    }
}

void WdfManager::ScanAndOpenDir(const char* dir, const char* pattern, int& okCount) {
    char fullPattern[512];
    snprintf(fullPattern, sizeof(fullPattern), "%s/%s", dir, pattern);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(fullPattern, &fd);
    if (h == INVALID_HANDLE_VALUE) {
        // printf("[DEBUG] 目录不存在或没有匹配文件: %s\n", fullPattern);
        return;
    }
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        char fullPath[512];
        snprintf(fullPath, sizeof(fullPath), "%s/%s", dir, fd.cFileName);
        auto wdf = std::make_unique<Wdf>();
        if (!wdf->Open(fullPath)) {
            printf("[ERROR] 打开失败,跳过: %s\n", fullPath);
            continue;
        }
        // printf("[OK] %s, 资源数: %zu\n", fullPath, wdf->FileCount());
        for (auto& [hash, entry] : wdf->AllEntries()) {
            if (!mHashIndex.count(hash)) {
                mHashIndex[hash] = wdf.get();
            }
        }
        mWdfs.push_back(std::move(wdf));
        okCount++;
    } while (FindNextFileA(h, &fd));

    FindClose(h);
}

static void ToLower(const char* src, char* dst, size_t size) {
    size_t i = 0;
    for (; src[i] && i < size - 1; i++) {
        dst[i] = (char)tolower((unsigned char)src[i]);
    }
    dst[i] = '\0';
}

Wdf* WdfManager::FindByName(const char* wdfName) const {
    char want[256];
    strncpy(want, wdfName, sizeof(want) - 1);
    want[sizeof(want) - 1] = '\0';
    ToLower(want, want, sizeof(want));
    bool hasExt = strrchr(want, '.') != nullptr;
    for (auto& p : mWdfs) {
        const std::string& path = p->Path();
        size_t pos = path.find_last_of("/\\");
        std::string fname = (pos == std::string::npos) ? path : path.substr(pos + 1);
        char name[256];
        ToLower(fname.c_str(), name, sizeof(name));
        if (hasExt) {
            // 带扩展名:精确匹配整个文件名 "shape.wdg"
            if (strcmp(name, want) == 0) return p.get();
        } else {
            // 不带扩展名:只比主体部分
            char* dot = strrchr(name, '.');
            if (dot) *dot = '\0';
            if (strcmp(name, want) == 0) return p.get();
        }
    }
    return nullptr;
}

bool WdfManager::GetResourceFromFile(const char* wdfName, uint32_t hash,std::vector<uint8_t>& outBuf) {
    Wdf* wdf = FindByName(wdfName);
    if (!wdf) {
        printf("[WARN] 找不到 wdf 文件: %s\n", wdfName);
        return false;
    }
    return wdf->GetResource(hash, outBuf);
}

bool WdfManager::GetResourceByName(const std::string& path, std::vector<uint8_t>& outBuf) {
    uint32_t hash = m_gdxy2.string_id(path);
    return GetResource(hash, outBuf);
}

void WdfManager::LookupName(const std::string& path) {
    uint32_t hash = m_gdxy2.string_id(path);
    printf("[DEBUG] \"%s\" -> 0x%08X : ", path.c_str(), hash);
    int found = 0;
    for (auto& p : mWdfs) {
        if (p->HasResource(hash)) {
            const auto& entries = p->AllEntries();
            const WdfEntry& e = entries.at(hash);
            printf("[%s offset=%u size=%u] ", p->Path().c_str(), e.offset, e.size);
            found++;
        }
    }
    if (!found) printf("未找到");
    printf("\n");
}


int WdfManager::DumpHashToIni(const char* wdfName, const char* iniPath) {
    Wdf* wdf = FindByName(wdfName);
    if (!wdf) {
        printf("[WARN] 找不到 wdf 文件: %s\n", wdfName);
        return -1;
    }
    FILE* fp = fopen(iniPath, "w");
    if (!fp) {
        printf("[ERROR] 无法创建 ini 文件: %s (errno=%d %s)\n",
               iniPath, errno, strerror(errno));
        return -1;
    }
    const auto& entries = wdf->AllEntries();
    fprintf(fp, "[info]\n");
    fprintf(fp, "file = %s\n", wdf->Path().c_str());
    fprintf(fp, "count = %zu\n\n", entries.size());
    fprintf(fp, "[hashes]\n");
    std::vector<uint32_t> keys;
    keys.reserve(entries.size());
    for (auto& [hash, e] : entries) keys.push_back(hash);
    std::sort(keys.begin(), keys.end());
    for (uint32_t hash : keys) {
        const WdfEntry& e = entries.at(hash);
        fprintf(fp, "0x%08X = %u,%u\n", hash, e.offset, e.size);
    }
    fclose(fp);
    printf("[OK] 已导出 %zu 条哈希到 %s\n", entries.size(), iniPath);
    return (int)entries.size();
}

int WdfManager::DumpCharNamesToIni(const char* wdfName, const char* iniPath) {
    Wdf* wdf = FindByName(wdfName);
    if (!wdf) {
        printf("[WARN] 找不到 wdf: %s\n", wdfName);
        return -1;
    }
    FILE* fp = fopen(iniPath, "w");
    if (!fp) {
        printf("[ERROR] 无法创建 ini: %s (errno=%d %s)\n",iniPath, errno, strerror(errno));
        return -1;
    }
    static const char* actions[] = { "stand", "walk", "run", "attack", "defend","hit", "die", "sit", "cry", "angry", "salute",
                                     "attack2", "rest", "shake", "turn" };
    int actCount = (int)(sizeof(actions) / sizeof(actions[0]));
    const auto& entries = wdf->AllEntries();
    size_t total = entries.size();
    std::unordered_map<uint32_t, std::string> matched;
    for (int id = 0; id <= 9999; id++) {
        for (int a = 0; a < actCount; a++) {
            char name[256];
            snprintf(name, sizeof(name), "char\\%04d\\%s.tcp", id, actions[a]);
            uint32_t hash = m_gdxy2.string_id(name);
            if (entries.count(hash)) {
                matched[hash] = name;
            }
        }
    }
    struct NamedEntry {
        std::string name;
        uint32_t    hash;
        uint32_t    offset;
        uint32_t    size;
    };
    std::vector<NamedEntry> namedList;
    namedList.reserve(matched.size());
    for (auto& [hash, name] : matched) {
        const WdfEntry& e = entries.at(hash);
        namedList.push_back({ name, hash, e.offset, e.size });
    }
    std::sort(namedList.begin(), namedList.end(),[](const NamedEntry& a, const NamedEntry& b) {return a.name < b.name;});
    struct RawEntry {uint32_t hash;uint32_t offset;uint32_t size;};
    std::vector<RawEntry> unmatchedList;
    for (auto& [hash, e] : entries) {
        if (!matched.count(hash)) {
            unmatchedList.push_back({ hash, e.offset, e.size });
        }
    }
    std::sort(unmatchedList.begin(), unmatchedList.end(),[](const RawEntry& a, const RawEntry& b) {return a.offset < b.offset;});
    fprintf(fp, "[info]\n");
    fprintf(fp, "wdf = %s\n", wdf->Path().c_str());
    fprintf(fp, "pattern = char\\%%04d\\%%s.tcp\n");
    fprintf(fp, "total_hashes = %zu\n", total);
    fprintf(fp, "named_count = %zu\n", matched.size());
    fprintf(fp, "unmatched_count = %zu\n\n", total - matched.size());
    fprintf(fp, "[char_names]\n");
    for (auto& n : namedList) {
        fprintf(fp, "%s = 0x%08X,%u,%u\n",n.name.c_str(), n.hash, n.offset, n.size);
    }
    fprintf(fp, "\n[unmatched_hashes]\n");
    for (auto& r : unmatchedList) {
        fprintf(fp, "0x%08X = %u,%u\n", r.hash, r.offset, r.size);
    }
    fclose(fp);
    printf("[OK] %s 枚举完成:\n", wdfName);
    printf("  资源总数      : %zu\n", total);
    printf("  已命名        : %zu (%.1f%%)\n",matched.size(), total ? 100.0 * matched.size() / total : 0.0);
    printf("  未命名        : %zu (已列在 [unmatched_hashes] 段)\n",total - matched.size());
    printf("  已写入        : %s\n", iniPath);
    return (int)matched.size();
}

// 判断缓冲区是否像合法的 SP/WAS 动画头(已按本客户端校准:Flag = 0x5053 "SP")
static bool LooksLikeWas(const std::vector<uint8_t>& buf) {
    if (buf.size() < sizeof(WAS_HEADER)) return false;
    const WAS_HEADER* h = (const WAS_HEADER*)buf.data();
    bool flagOk = (h->Flag == 0x5053 || h->Flag == 0x0A0D || h->Flag == 0x0D0A);
    bool fieldsOk =
        h->Group  >= 1 && h->Group  <= 8 &&
        h->Frame  >= 1 && h->Frame  <= 500 &&
        h->Width  >= 1 && h->Width  <= 2000 &&
        h->Height >= 1 && h->Height <= 2000 &&
        h->Key_X  > -500 && h->Key_X < 2000 &&
        h->Key_Y  > -500 && h->Key_Y < 2000;
    // 头 + 调色板(512) + 帧偏移表 不能超出文件
    uint32_t hlen = h->HLen + 4;
    uint32_t need = hlen + 512 + (uint32_t)h->Group * h->Frame * 4;
    return flagOk && fieldsOk && buf.size() >= need;
}

static bool LooksLikeTga(const std::vector<uint8_t>& buf) {
    if (buf.size() < 18) return false;
    const uint8_t* b = buf.data();
    bool hdrOk =
        (b[2] == 1 || b[2] == 2 || b[2] == 3 ||
         b[2] == 9 || b[2] == 10 || b[2] == 11) &&
        b[3] == 0 && b[4] == 0 &&
        b[7] == 0 &&
        b[8] == 0 && b[9] == 0;
    uint16_t w = *(const uint16_t*)(b + 12);
    uint16_t h = *(const uint16_t*)(b + 14);
    return hdrOk && w > 0 && w <= 4096 && h > 0 && h <= 4096;
}

int WdfManager::DumpResourceTypeToIni(const char* wdfName, const char* iniPath) {
    Wdf* wdf = FindByName(wdfName);
    if (!wdf) {
        printf("[WARN] 找不到 wdf: %s\n", wdfName);
        return -1;
    }
    const auto& entries = wdf->AllEntries();
    FILE* fp = fopen(iniPath, "w");
    if (!fp) {
        printf("[ERROR] 无法创建 ini: %s (errno=%d %s)\n",iniPath, errno, strerror(errno));
        return -1;
    }
    int cntWas = 0, cntJpeg = 0, cntPng = 0,cntTga = 0, cntBmp = 0, cntText = 0,cntRar = 0, cntWav = 0, cntMp3 = 0, cntUnknown = 0;
    fprintf(fp, "[info]\n");
    fprintf(fp, "wdf = %s\n", wdf->Path().c_str());
    fprintf(fp, "\n[resources]\n");
    fprintf(fp, "; 格式: 0x哈希 = 类型,大小,头16字节\n");
    for (auto& [hash, e] : entries) {
        std::vector<uint8_t> buf;
        if (!wdf->GetResource(hash, buf) || buf.empty()) continue;
        const uint8_t* b = buf.data();
        const char* type = "unknown";
        if (LooksLikeWas(buf)) {
            type = "was"; cntWas++;
        }
        else if (buf.size() >= 2 && b[0] == 0xFF && b[1] == 0xD8) {
            type = "jpeg"; cntJpeg++;
        }
        else if (buf.size() >= 4 && b[0] == 0x89 && b[1] == 0x50 && b[2] == 0x4E && b[3] == 0x47) {
            type = "png"; cntPng++;
        }
        else if (LooksLikeTga(buf)) {
            type = "tga"; cntTga++;
        }
        else if (buf.size() >= 14 && b[0] == 0x42 && b[1] == 0x4D && b[14] == 0x28 && b[15] == 0x00 && b[2] != 0) {
            type = "bmp"; cntBmp++;
        }
        else if (buf.size() >= 7 && b[0] == 0x52 && b[1] == 0x61 && b[2] == 0x72 && b[3] == 0x21 && b[4] == 0x1A && b[5] == 0x07) {
            type = "rar"; cntRar++;
        }
        else if (buf.size() >= 12 && b[0] == 0x52 && b[1] == 0x49 && b[2] == 0x46 && b[3] == 0x46 && b[8]  == 0x57 && b[9]  == 0x41 &&
                 b[10] == 0x56 && b[11] == 0x45) {
            type = "wav"; cntWav++;
        }
        else if (buf.size() >= 2 && b[0] == 0xFF && (b[1] & 0xE0) == 0xE0) {
            type = "mp3"; cntMp3++;
        }
        else {
            bool isText = true;
            size_t n = std::min<size_t>(buf.size(), 64);
            for (size_t i = 0; i < n; i++) {
                uint8_t c = b[i];
                if (c < 0x20 && c != '\t' && c != '\r' && c != '\n' && c != 0) {
                    isText = false; break;
                }
            }
            if (isText && n > 0) { type = "text"; cntText++; }
            else cntUnknown++;
        }
        char hex[64] = {};
        for (int i = 0; i < 16 && i < (int)buf.size(); i++)
            snprintf(hex + i * 3, 4, "%02X ", b[i]);
        fprintf(fp, "0x%08X = %s,%u,\"%s\"\n", hash, type, e.size, hex);
    }
    fprintf(fp, "\n[stats]\n");
    fprintf(fp, "was = %d\n", cntWas);
    fprintf(fp, "jpeg = %d\n", cntJpeg);
    fprintf(fp, "png = %d\n", cntPng);
    fprintf(fp, "tga = %d\n", cntTga);
    fprintf(fp, "bmp = %d\n", cntBmp);
    fprintf(fp, "wav = %d\n", cntWav);
    fprintf(fp, "mp3 = %d\n", cntMp3);
    fprintf(fp, "text = %d\n", cntText);
    fprintf(fp, "rar = %d\n", cntRar);
    fprintf(fp, "unknown = %d\n", cntUnknown);
    fclose(fp);

    printf("[OK] 类型探测完成: was=%d jpeg=%d png=%d tga=%d bmp=%d rar=%d wav=%d mp3=%d text=%d unknown=%d\n",
           cntWas, cntJpeg, cntPng, cntTga, cntBmp, cntRar, cntWav, cntMp3,
           cntText, cntUnknown);
    return 0;
}

bool WdfManager::ExportResource(uint32_t hash, const char* outPath) {
    std::vector<uint8_t> buf;
    if (!GetResource(hash, buf)) {
        printf("[ERROR] 找不到资源 0x%08X\n", hash);
        return false;
    }
    FILE* fp = fopen(outPath, "wb");
    if (!fp) {
        printf("[ERROR] 无法创建 %s\n", outPath);
        return false;
    }
    fwrite(buf.data(), 1, buf.size(), fp);
    fclose(fp);
    printf("[OK] 0x%08X (%zu 字节) -> %s\n", hash, buf.size(), outPath);
    return true;
}

// 把资源路径转成安全的相对目录路径
// "char\0001\stand.tcp" -> "char/0001/stand.tcp"
static std::string PathToRelative(const std::string& resPath) {
    std::string rel = resPath;
    for (auto& c : rel) {
        if (c == '\\') c = '/';
    }
    return rel;
}

bool WdfManager::ExportByName(const std::string& resPath, const std::string& outRoot) {
    uint32_t hash = m_gdxy2.string_id(resPath);
    std::vector<uint8_t> buf;
    if (!GetResource(hash, buf)) {
        printf("[ERROR] 找不到资源: %s (0x%08X)\n", resPath.c_str(), hash);
        return false;
    }
    // 拼输出路径:outRoot/char/0001/stand.tcp
    std::string rel  = PathToRelative(resPath);
    std::string full = outRoot + "/" + rel;
    // 逐级创建目录(兼容 windows.h 的 CreateDirectoryA)
    std::string dir = full.substr(0, full.find_last_of('/'));
    std::string cur;
    for (size_t i = 0; i <= dir.size(); i++) {
        if (i == dir.size() || dir[i] == '/') {
            cur = dir.substr(0, i);
            if (!cur.empty()) CreateDirectoryA(cur.c_str(), NULL);  // 已存在时返回失败,忽略
        }
    }
    FILE* fp = fopen(full.c_str(), "wb");
    if (!fp) {
        printf("[ERROR] 无法创建文件: %s\n", full.c_str());
        return false;
    }
    fwrite(buf.data(), 1, buf.size(), fp);
    fclose(fp);
    printf("[OK] %s (%zu 字节) -> %s\n", resPath.c_str(), buf.size(), full.c_str());
    return true;
}

int WdfManager::ExportAllCharResources(const char* wdfName, const std::string& outRoot) {
    Wdf* wdf = FindByName(wdfName);
    if (!wdf) {
        printf("[WARN] 找不到 wdf: %s\n", wdfName);
        return -1;
    }
    static const char* actions[] = { "stand", "walk", "run", "attack", "defend",
                                     "hit", "die", "sit", "cry", "angry", "salute",
                                     "attack2", "rest", "shake", "turn" };
    int actCount = (int)(sizeof(actions) / sizeof(actions[0]));
    const auto& entries = wdf->AllEntries();
    int ok = 0, total = 0;
    for (int id = 0; id <= 9999; id++) {
        for (int a = 0; a < actCount; a++) {
            char name[256];
            snprintf(name, sizeof(name), "char\\%04d\\%s.tcp", id, actions[a]);

            uint32_t hash = m_gdxy2.string_id(name);
            if (!entries.count(hash)) continue;   // 该 wdf 里没有这个资源,跳过
            total++;
            // 复用单资源导出(注意这里直接按 hash 从指定 wdf 读)
            std::vector<uint8_t> buf;
            if (!wdf->GetResource(hash, buf)) continue;
            std::string rel  = PathToRelative(name);
            std::string full = outRoot + "/" + rel;
            std::string dir = full.substr(0, full.find_last_of('/'));
            std::string cur;
            for (size_t i = 0; i <= dir.size(); i++) {
                if (i == dir.size() || dir[i] == '/') {
                    cur = dir.substr(0, i);
                    if (!cur.empty()) CreateDirectoryA(cur.c_str(), NULL);
                }
            }
            FILE* fp = fopen(full.c_str(), "wb");
            if (!fp) continue;
            fwrite(buf.data(), 1, buf.size(), fp);
            fclose(fp);
            ok++;
        }
    }
    printf("[OK] 导出完成: 命中 %d 个,成功导出 %d 个 -> %s/char/\n",total, ok, outRoot.c_str());
    return ok;
}

bool WdfManager::IdentifyLocalFile(const char* localPath) {
    FILE* fp = fopen(localPath, "rb");
    if (!fp) {
        printf("[ERROR] 打不开本地文件: %s\n", localPath);
        return false;
    }
    fseek(fp, 0, SEEK_END);
    long size = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    std::vector<uint8_t> local(size);
    fread(local.data(), 1, size, fp);
    fclose(fp);

    printf("[DEBUG] 本地文件 %s: %ld 字节, 头8字节: ", localPath, size);
    for (int i = 0; i < 8 && i < size; i++) printf("%02X ", local[i]);
    printf("\n");

    // 在所有 wdf 里找大小一致的资源,再比对内容
    for (auto& w : mWdfs) {
        for (auto& [hash, e] : w->AllEntries()) {
            if (e.size != (uint32_t)size) continue;
            std::vector<uint8_t> buf;
            if (!w->GetResource(hash, buf)) continue;
            if (memcmp(buf.data(), local.data(), size) == 0) {
                printf("[FOUND] 完全匹配! %s (0x%08X)\n",
                       w->Path().c_str(), hash);
                return true;
            }
        }
    }
    printf("[MISS ] 所有 wdf 中都没有内容完全一致的资源\n");
    return false;
}