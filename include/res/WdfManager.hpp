#pragma once
#include <memory>
#include <vector>
#include <string>
#include <unordered_map>
#include "Wdf.h"
#include "gdxy2.hpp"

class WdfManager {
public:
    static WdfManager& Instance() {
        static WdfManager inst;
        return inst;
    }
    // 扫描所有目录下的 .wdf,逐个打开
    bool LoadAll();
    // 统一取资源入口:按哈希走全局索引
    bool GetResource(uint32_t hash, std::vector<uint8_t>& outBuf);
    // 显式指定从哪个 wdf 文件读取
    bool GetResourceFromFile(const char* wdfName, uint32_t hash,std::vector<uint8_t>& outBuf);
    // 按名字取资源,等价于 Godot 的 wdf.get("char\\0019\\defend.tcp")
    bool GetResourceByName(const std::string& path, std::vector<uint8_t>& outBuf);
    // 计算名字哈希
    uint32_t HashName(const std::string& path) {return m_gdxy2.string_id(path);}
    // 全局索引中是否存在该哈希
    bool HasHash(uint32_t hash) const {return mHashIndex.count(hash) > 0;}
    // 某个指定 wdf 中是否存在该哈希
    bool HasHashIn(const char* wdfName, uint32_t hash);
    // 调试:算名字的哈希,报告命中的所有 wdf
    void LookupName(const std::string& path);
    // 调试:列出所有已加载的 wdf
    void PrintSummary() const;
    // 导出指定 wdf 的哈希表到 ini
    int DumpHashToIni(const char* wdfName, const char* iniPath);
    // 枚举 char 动作名,命中结果写入 ini,返回命中数
    int DumpCharNamesToIni(const char* wdfName, const char* iniPath);
    // 探测指定 wdf 中未命名资源的类型,结果写入 ini,返回分类统计
    int DumpResourceTypeToIni(const char* wdfName, const char* iniPath);
    //通用导出mp3 png tga RAR 等等资源接口
    bool ExportResource(uint32_t hash, const char* outPath);
    // 按名字导出单个资源,自动按路径建目录
    // resPath  如 "char\\0001\\stand.tcp"
    // outRoot  输出根目录,如 "export",最终文件: export/char/0001/stand.tcp
    bool ExportByName(const std::string& resPath, const std::string& outRoot);
    // 批量导出某个 wdf 中所有能枚举到名字的 char 资源
    int ExportAllCharResources(const char* wdfName, const std::string& outRoot);
    // 把任意完整路径 WDF 的全部哈希条目导出为 .tcp；能反查到真实资源路径的按真实路径写出，
// 反查不到的按 8 位哈希名写出。返回成功数，失败返回 -1。namedCount 返回按真实文件名导出的数量。
    int ExportAllHashesToTcp(const std::string& wdfPath, const std::string& outDir, std::string* err = nullptr, int* namedCount = nullptr);

    // 反查真实名称
    bool IdentifyLocalFile(const char* localPath);

    // 禁止外部复制/构造，避免被误生成第二个实例
    WdfManager(const WdfManager&)            = delete;
    WdfManager& operator=(const WdfManager&) = delete;

private:
    WdfManager()  = default;       // 构造私有
    ~WdfManager() = default;
    void ScanAndOpenDir(const char* dir, const char* pattern, int& okCount);
    // 按文件名查找(带扩展名精确匹配,不带则按主体名匹配)
    Wdf* FindByName(const char* wdfName) const;
    std::vector<std::unique_ptr<Wdf>> mWdfs;
    std::unordered_map<uint32_t, Wdf*> mHashIndex;
    GDXY2 m_gdxy2;
};

//主程序调用方法
// #include "WdfManager.hpp"
// #include "Was.h"

// WdfManager g_wdfMgr;

// if (!g_wdfMgr.LoadAll()) {
//     printf("[ERROR] 没有任何 wdf 加载成功,后续功能不可用\n");
// }

// 1、通过was类调用本地was资源
// Was csq;
// csq.Load(renderer, "assets\\C0570C07.was");
// csq.SetDirection(0);
// const std::vector<std::pair<int, int>> csqPositions = {{100,600},{300,600},{600,600}};

// 2、通过was类调用本地tcp资源
// Was myWas;
// if (myWas.Load(renderer, "Export/char/0001/attack.tcp")) {
//     printf("[OK] 本地文件加载成功: %dx%d\n",myWas.GetWidth(), myWas.GetHeight());
//     myWas.SetDirection(0);
// } else {
//     printf("[ERROR] 本地文件加载失败\n");
// }

// 3、通过wdf类调用哈希资源
// uint32_t targetHash = 0xAD0491D7;
// Was myWas;
// std::vector<uint8_t> buf;
// if (g_wdfMgr.GetResource(targetHash, buf)) {
//     bool ok = myWas.LoadFromMemory(renderer, buf.data(), (int)buf.size());
//     if (ok) {
//         printf("成功加载 WAS 资源! 尺寸: %dx%d\n",myWas.GetWidth(), myWas.GetHeight());
//         myWas.SetDirection(0);
//     }
// } else {
//     printf("通过 Hash 读取失败\n");
// }

// 4、通过wdf类调用真实路径资源
// Was myWas;
// std::vector<uint8_t> buf;
// if (g_wdfMgr.GetResourceByName("char\\0019\\defend.tcp", buf)) {
//     if (myWas.LoadFromMemory(renderer, buf.data(), (int)buf.size())) {
//         printf("[OK] %dx%d\n", myWas.GetWidth(), myWas.GetHeight());
//         myWas.SetDirection(0);
//     }
// } else {
//     printf("[ERROR] 找不到资源\n");
// }

// g_wdfMgr.DumpCharNamesToIni("shape.wdf", "char_names.ini");//导出tcp文件到ini
// g_wdfMgr.DumpResourceTypeToIni("gires3.wdf", "shape_types.ini");//探测资源类型

// 导出各种资源
// g_wdfMgr.ExportResource(0x09FAE793, "out.png");
// g_wdfMgr.ExportResource(0xF9D0868B, "mystery_800x600.tga");
// g_wdfMgr.ExportResource(0xF7426640, "test.wav");
// g_wdfMgr.ExportResource(0x4DFD1764, "mystery.rar");

// 单个导出动画资源
// g_wdfMgr.ExportByName("char\\0001\\stand.tcp", "export");

// 批量导出 shape.wdf 里所有命名的 char 资源
// g_wdfMgr.ExportAllCharResources("shape.wdf", "export");

// 导出 shape 的哈希
// g_wdfMgr.DumpHashToIni("shape.wdf", "shape_hashes.ini");

// 导出到指定位置
// g_wdfMgr.DumpHashToIni("cdr", "D:/output/cdr_hashes.ini");

// // 默认:按优先级自动选
// g_wdfMgr.GetResource(targetHash, buf);

// // 指定用 shape.wdf 里的资源
// g_wdfMgr.GetResourceFromFile("shape.wdf", targetHash, buf);
// // 指定用 cdr.wdf 里的;找不到这个文件时回退到默认
// if (!g_wdfMgr.GetResourceFromFile("cdr.wdf", targetHash, buf)) {
//     g_wdfMgr.GetResource(targetHash, buf);
// }

// g_wdfMgr.IdentifyLocalFile("E:/cenming/GGELUA2/projects/xy2/客户端-3/data/gires3/button/close.tcp");
// g_wdfMgr.IdentifyLocalFile("E:/cenming/GGELUA2/projects/xy2/客户端-3/data/gires3/worldmap/傲来国.tcp");
// g_wdfMgr.IdentifyLocalFile("E:/cenming/GGELUA2/projects/xy2/客户端-3/data/gires3/拼合元素老界面/单个物品格子.tcp");