#pragma once
// ============================================================================
//  NpkReader.h -- 大话西游2 npk 包只读访问器（assets\data\npk\resource.npk / resource_1.npk）
//
//  文件结构（实测，E:\大话西游2_经典版\res\res2d\resource.npk 568MB）：
//    0x00  'NXPK'
//    0x04  u32 文件数 files
//    0x14  u32 记录表偏移 entry
//    记录表：entry + i*28，每条 28 字节
//        u32 h1, u32 off, u32 zsize, u32 size, u32 h2, u32 h3, u32 ctype
//        ctype==1 → 内容 zlib 压缩（off/zsize 是压缩段，size 是原长）
//        ctype==0 → 直存（zsize==size）
//    名字表：紧接记录表之后（entry + files*28 起，'\0' 分隔），长度 = files
//    记录按 h1 升序排列，所以名字表顺序即记录顺序 —— names[i] ↔ recs[i] 成立
//    （已实测：8544 记录 / 8544 名字，取到的 dds 全是合法 'DDS ' + DXT5）
//
//  访问器只读头部与名字表，600MB 的包不整体进内存。
//  zlib 解压用工程自带的 stb_image（实现体在 main.cpp）。
// ============================================================================
#include <cstdint>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>

class NpkReader
{
public:
    ~NpkReader();

    bool Open(const std::string& path);        // 打开并读名字表；失败 false（不抛异常）
    bool Ok() const { return fp_ != nullptr; }
    const char* Path() const { return path_.c_str(); }
    uint32_t FileCount() const { return (uint32_t)names_.size(); }

    const std::vector<std::string>& Names() const { return names_; }
    const std::unordered_map<std::string, uint32_t>& Index() const { return idx_; }

    // 取一条记录的内容（ctype==1 自动 zlib 解压）；失败返回 false，out 保持空
    bool Get(const std::string& name, std::vector<uint8_t>& out);

private:
    struct Rec
    {
        uint32_t off = 0, zsize = 0, size = 0, ctype = 0;
    };
    bool ReadRec(uint32_t i, Rec& r);

    FILE* fp_ = nullptr;
    std::string path_;
    uint32_t entry_ = 0;
    std::vector<std::string> names_;
    std::unordered_map<std::string, uint32_t> idx_;
};

// 多包合并查询：先查 0 号包，没有再查 1 号（resource.npk → resource_1.npk）
class NpkSet
{
public:
    bool Open(const std::string& a, const std::string& b);
    bool Ok() const { return pk_[0].Ok() || pk_[1].Ok(); }
    int  PackCount() const { return (pk_[0].Ok() ? 1 : 0) + (pk_[1].Ok() ? 1 : 0); }
    const char* PackPath(int i) const { return pk_[i].Path(); }

    // 名字是否存在；which 返回所在包下标（0/1），没有返回 -1
    bool Has(const std::string& name, int* which = nullptr) const;
    bool Get(const std::string& name, std::vector<uint8_t>& out);

    // 收集以 prefix 开头、以 suffix 结尾的全部名字（用于构建资源前缀索引）
    void NamesMatching(const std::string& prefix, const std::string& suffix,
                       std::vector<std::string>& out) const;

private:
    NpkReader pk_[2];
};
