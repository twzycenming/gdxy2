#pragma once
#include <cstdint>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>
#include <fstream>
#include <functional>
#include "gdxy2.hpp"

struct WdfEntry {
    uint32_t hash;
    uint32_t offset;
    uint32_t size;
    uint32_t spaces;
};

class Wdf {
public:
    // 定义哈希函数类型别名
    using HashFunc = std::function<uint32_t(const char*)>;

    Wdf() = default;
    ~Wdf() { if (mFile.is_open()) mFile.close(); }

    Wdf(const Wdf&) = delete;
    Wdf& operator=(const Wdf&) = delete;

    //新增：设置自定义哈希函数（如 gdxy2.string_id）
    // 如果不设置，则自动使用内置的 StringId
    void SetHashFunction(HashFunc func) {
        mHashFunc = std::move(func);
    }

    bool Open(const char* path) {
        if (mFile.is_open()) mFile.close();
        mPath = path;
        mFile.open(path, std::ios::binary);
        if (!mFile.is_open()) return false;

        // ---- Header ----
        char magic[4];
        mFile.read(magic, 4);
        if (memcmp(magic, "PFDW", 4) != 0) {
            mFile.close();
            return false;
        }

        uint32_t n      = ReadU32();
        uint32_t offset = ReadU32();

        // ---- 文件索引表 ----
        mFile.seekg(offset, std::ios::beg);
        for (uint32_t i = 0; i < n; i++) {
            WdfEntry e;
            e.hash   = ReadU32();
            e.offset = ReadU32();
            e.size   = ReadU32();
            e.spaces = ReadU32();
            mEntries[e.hash] = e;
        }
        return true;
    }

    bool GetResource(uint32_t hash, std::vector<uint8_t>& outBuf) {
        auto it = mEntries.find(hash);
        if (it == mEntries.end()) return false;

        const WdfEntry& e = it->second;
        outBuf.resize(e.size);
        mFile.seekg(e.offset, std::ios::beg);
        mFile.read((char*)outBuf.data(), e.size);
        return mFile.good();
    }

    // 接口保持不变，内部逻辑改为优先使用自定义哈希
    bool GetResource(const char* resourcePath, std::vector<uint8_t>& outBuf) {
        uint32_t hash = mHashFunc ? mHashFunc(resourcePath) : StringId(resourcePath);
        return GetResource(hash, outBuf);
    }

    bool HasResource(uint32_t hash) const {
        return mEntries.find(hash) != mEntries.end();
    }

    size_t FileCount() const { return mEntries.size(); }

    const std::string& Path() const { return mPath; }

    const std::unordered_map<uint32_t, WdfEntry>& AllEntries() const {
        return mEntries;
    }

private:
    std::string mPath;
    std::ifstream mFile;
    std::unordered_map<uint32_t, WdfEntry> mEntries;
    
    //新增：存储自定义哈希函数，默认为空
    HashFunc mHashFunc;

    uint32_t ReadU32() {
        uint32_t v = 0;
        mFile.read((char*)&v, 4);
        return v;
    }

    //静态哈希函数完整保留，作为默认回退方案
    static uint32_t StringId(const char* s) {
        uint32_t hash = 0;
        for (const char* p = s; *p; p++) {
            char c = *p;
            if (c >= 'A' && c <= 'Z') c += 32;
            if (c == '\\') c = '/';
            hash = (hash << 4) + (uint8_t)c;
            uint32_t g = hash & 0xF0000000;
            if (g) {
                hash ^= (g >> 24);
                hash ^= g;
            }
        }
        return hash;
    }
};