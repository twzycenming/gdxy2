#pragma once
// ============================================================================
//  GameData.hpp -- 运行时数据表加载器（加密二进制 .dat）
//
//  数据流：
//    src/core/*.inc  --[tools/inc加密/inc批量转二进制.py]-->  data/tables/*.dat
//    加密算法与工装完全一致：AES-256-GCM + Ed25519 签名，INCG v4 容器格式
//    （一个 .inc 里的所有表打进同一个 .dat，表内保留原始嵌套结构）
//
//  用法（在各模块的 .inc 装配文件里）：
//    GameData::Rows t("ItemTable", "kItemTable");
//    for (int i = 0; i < t.Size(); ++i) { ... t[i].At(0).I() ... }
//
//  路径查找顺序：
//    1) 环境变量 GDXY2_TABLE_DIR
//    2) <exe 所在目录>/data/tables/
//    3) 当前工作目录/data/tables/
// ============================================================================

#include <cstdint>
#include <string>
#include <vector>

namespace GameData
{

enum NodeKind : uint8_t
{
    NodeArray  = 0,
    NodeInt    = 1,
    NodeFloat  = 2,
    NodeString = 3,
    NodeIdent  = 4,   // 枚举名 / 表引用名（如 KMon、kWarFire）
    NodeNull   = 5,
};

// 与 .inc 里的花括号初始化器一一对应的树节点
struct Node
{
    uint8_t           kind = NodeNull;
    long long         i = 0;
    double            f = 0.0;
    std::string       s;
    std::vector<Node> arr;

    bool        IsArr() const { return kind == NodeArray; }
    int         Size()  const { return (int)arr.size(); }
    const Node& At(int idx) const;
    const Node& operator[](int idx) const { return At(idx); }

    long long   I64(long long def = 0) const;
    int         I(int def = 0) const { return (int)I64(def); }
    double      D(double def = 0.0) const;
    bool        B(bool def = false) const;
    const char* S(const char* def = "") const;
};

// 一张表的行只读视图
struct Rows
{
    const Node* root;

    Rows(const char* datName, const char* tableName);
    bool        Ok()       const { return root != nullptr; }
    int         Size()     const { return root ? root->Size() : 0; }
    const Node& At(int i)  const { return root->At(i); }
    const Node& operator[](int i) const { return At(i); }
};

// 由 tools/inc加密 生成的密钥拆分代码实现（src/core/TableKey.cpp）
void BuildPackKey(uint8_t out[32]);

// 取某个 .dat 里的具名表；失败返回 nullptr（错误见 LastError）
const Node* Table(const char* datName, const char* tableName);

const char* LastError();
int         LoadedFileCount();
void        PrintErrors();     // 打印累计的加载失败（启动自检用）

// 把累计的加载失败拼成多行字符串（手机上 printf 收不到，走游戏自己的日志）
std::string ErrorSummary(int maxItems = 40);

// 不吃缓存，真正去磁盘重读一张表并返回一行结果（含实际命中的路径）
std::string Diagnose(const char* datName);

} // namespace GameData
