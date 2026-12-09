// ============================================================================
//  NpkReader.cpp -- 详见 include/res/NpkReader.h 头注释
// ============================================================================
#include "res/NpkReader.h"

#include <cstdlib>
#include <cstring>

#include "stb_image.h"      // stbi_zlib_decode_*（实现体在 main.cpp：STB_IMAGE_IMPLEMENTATION）

NpkReader::~NpkReader()
{
    if (fp_) { fclose(fp_); fp_ = nullptr; }
}

bool NpkReader::Open(const std::string& path)
{
    if (fp_) { fclose(fp_); fp_ = nullptr; }
    names_.clear();
    idx_.clear();
    path_ = path;

    fp_ = fopen(path.c_str(), "rb");
    if (!fp_) return false;

    unsigned char hdr[0x18] = {0};
    if (fread(hdr, 1, 0x18, fp_) != 0x18 || memcmp(hdr, "NXPK", 4) != 0)
    {
        fclose(fp_); fp_ = nullptr;
        return false;
    }
    const uint32_t files = *(const uint32_t*)(hdr + 4);
    entry_ = *(const uint32_t*)(hdr + 0x14);
    if (files == 0 || files > 500000u)
    {
        fclose(fp_); fp_ = nullptr;
        return false;
    }

    // ---- 名字表：entry + files*28 → 文件尾 ----
    const long nameStart = (long)entry_ + (long)files * 28L;
    if (fseek(fp_, 0, SEEK_END) != 0) { fclose(fp_); fp_ = nullptr; return false; }
    const long fileEnd = ftell(fp_);
    const long nameLen = fileEnd - nameStart;
    if (nameLen <= 0 || nameLen > 64L * 1024 * 1024)
    {
        fclose(fp_); fp_ = nullptr;
        return false;
    }
    if (fseek(fp_, nameStart, SEEK_SET) != 0) { fclose(fp_); fp_ = nullptr; return false; }

    std::vector<unsigned char> nb((size_t)nameLen);
    if (fread(nb.data(), 1, (size_t)nameLen, fp_) != (size_t)nameLen)
    {
        fclose(fp_); fp_ = nullptr;
        return false;
    }

    // 按 '\0' 切，空段也占一个下标，保证 names[i] ↔ recs[i] 严格对齐
    names_.reserve(files);
    std::string cur;
    for (size_t i = 0; i < nb.size(); ++i)
    {
        const unsigned char c = nb[i];
        if (c == 0)
        {
            names_.push_back(cur);
            cur.clear();
            if (names_.size() >= files) break;
        }
        else
        {
            cur.push_back((char)c);
        }
    }
    if (names_.empty()) { fclose(fp_); fp_ = nullptr; return false; }

    idx_.reserve(names_.size() * 2);
    for (uint32_t i = 0; i < (uint32_t)names_.size(); ++i)
    {
        if (names_[i].empty()) continue;
        idx_.emplace(names_[i], i);          // 同名只留第一条（先到先得）
    }
    return true;
}

bool NpkReader::ReadRec(uint32_t i, Rec& r)
{
    if (!fp_ || i >= names_.size()) return false;
    const long pos = (long)entry_ + (long)i * 28L;
    if (fseek(fp_, pos, SEEK_SET) != 0) return false;
    uint32_t raw[7] = {0};
    if (fread(raw, 4, 7, fp_) != 7) return false;
    r.off   = raw[1];
    r.zsize = raw[2];
    r.size  = raw[3];
    r.ctype = raw[6];
    return true;
}

bool NpkReader::Get(const std::string& name, std::vector<uint8_t>& out)
{
    out.clear();
    if (!fp_) return false;
    auto it = idx_.find(name);
    if (it == idx_.end()) return false;

    Rec r;
    if (!ReadRec(it->second, r)) return false;
    if (r.zsize == 0 || r.off >= (uint32_t)0x7FFFFFFF) return false;

    if (fseek(fp_, (long)r.off, SEEK_SET) != 0) return false;
    std::vector<uint8_t> blob((size_t)r.zsize);
    if (fread(blob.data(), 1, (size_t)r.zsize, fp_) != (size_t)r.zsize) return false;

    if (r.ctype != 1)
    {
        out.swap(blob);
        return true;
    }

    int outLen = 0;
    char* buf = stbi_zlib_decode_malloc_guesssize_headerflag((const char*)blob.data(),
                                                             (int)blob.size(),
                                                             (int)(r.size ? r.size : blob.size() * 4),
                                                             &outLen, 1);
    if (!buf) return false;
    out.assign((uint8_t*)buf, (uint8_t*)buf + outLen);
    free(buf);
    return true;
}

// ============================ NpkSet ============================

bool NpkSet::Open(const std::string& a, const std::string& b)
{
    const bool ok0 = pk_[0].Open(a);
    const bool ok1 = pk_[1].Open(b);
    return ok0 || ok1;
}

bool NpkSet::Has(const std::string& name, int* which) const
{
    for (int i = 0; i < 2; ++i)
    {
        if (!pk_[i].Ok()) continue;
        if (pk_[i].Index().count(name))
        {
            if (which) *which = i;
            return true;
        }
    }
    if (which) *which = -1;
    return false;
}

bool NpkSet::Get(const std::string& name, std::vector<uint8_t>& out)
{
    int w = -1;
    if (!Has(name, &w) || w < 0) { out.clear(); return false; }
    return pk_[w].Get(name, out);
}

void NpkSet::NamesMatching(const std::string& prefix, const std::string& suffix,
                           std::vector<std::string>& out) const
{
    out.clear();
    for (int i = 0; i < 2; ++i)
    {
        if (!pk_[i].Ok()) continue;
        const std::vector<std::string>& v = pk_[i].Names();
        for (size_t k = 0; k < v.size(); ++k)
        {
            const std::string& n = v[k];
            if (n.size() < prefix.size() + suffix.size()) continue;
            if (n.compare(0, prefix.size(), prefix) != 0) continue;
            if (n.size() >= suffix.size() &&
                n.compare(n.size() - suffix.size(), suffix.size(), suffix) != 0) continue;
            out.push_back(n);
        }
    }
}
