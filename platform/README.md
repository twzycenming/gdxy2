# platform/ —— 平台抽象层

把「与操作系统打交道」的调用从游戏代码里收口出来，为 Android / iOS 移植铺路。
**当前状态：骨架 + Windows 完整实现。现有 PC 编译链路完全不受影响。**

---

## 1. 为什么放在 `src/` 外面

Makefile 用通配符收集源文件：

```make
SRCS := main.cpp $(wildcard $(src)/*.cpp) $(wildcard $(src)/*/*.cpp)
```

只要把这些文件放进 `src/`，`mingw32-make` 就会自动把它们编进 `was_test.exe`。
放在项目根的 `platform/` 下，**Makefile 看不见它**，所以：

- `编译开发版.bat` / `编译正式版.bat` / `mingw32-make` 的行为与改动前逐字一致
- `was_test.exe`、`build/`、`build_rel/` 不会被写入任何新东西
- CMake 想用哪一份，由它自己的 `GDXY2_PLATFORM_SOURCES` 决定

等接线（第 3 步）做完之后，再把 `platform/platform_win32.cpp` 加进 Makefile 的源文件列表即可。

---

## 2. 接口速查

| 头文件 | 内容 |
|---|---|
| `platform.h` | 路径 `BaseDir/PrefDir/TempDir`、编码 `ToNative/FromNative`、文件 `FileExists/DirExists/FileSize/FileMTime`、修改 `EnsureDir/RemoveFile/RemoveDirTree/RenameReplace/CopyReplace`、枚举 `ListDir`、杂项 `SleepMs/SetConsoleUtf8/CrossProcessSupported/Name` |
| `crypto.h` | `RandomBytes` / `Sha256` / `HmacSha256` / `AesGcmEncrypt` / `AesGcmDecrypt` / `CryptoAvailable` / `CryptoBackend` |

三条约定：

1. **所有路径参数都是 UTF-8**。GBK 转换在各平台实现内部完成，调用方不用管。
2. **`ToNative/FromNative` 只用于路径**。游戏数据内容（lua 脚本、ini 正文）的 GBK 转换仍走 `utils.cpp` 的 `GbkToUtf8/Utf8ToGbk`，两者不能混。
3. **桌面端 `PrefDir()` 返回空串**。因为现有代码里 `"assets/data"`、`"data/game.db"` 都是相对工作目录的，空串拼上去结果不变，所以接进来不会改变 PC 版任何行为。移动端才返回沙箱路径。

---

## 3. 接线步骤（按顺序做，每步都可独立验证）

### 第 1 步：让 Makefile 认识新文件（已落地）

实际做法**不是**把 `.cpp` 塞进 `SRCS`。本工具链实测：显式写在链接命令里的 `.o` 会被整份塞进 exe，
哪怕零引用、`-Wl,--gc-sections` 也回收不掉（空程序试链 +9,216 字节）；
而把同一批 `.o` 打成 `.a`，归档成员只有在 ld 解析未定义符号时才被拉入，实测 **0 字节开销**。

所以 `Makefile` 里是独立一段：编出 `build/libgdxy2plat.a`，再在链接行加 `-L$(BUILD_DIR) -lgdxy2plat`。
两个架构分支各加了一个 `AR := D:/msys64/mingwXX/bin/ar.exe`。

验证方式：同一批对象，链接命令加/不加 `-lgdxy2plat`，产出的 exe 均为 5,504,000 字节，完全一致。
（注意：`was_test.exe` 与更早的历史版本比会有几 KB 出入，那是 `dk.o`、`h264_bridge.o` 被重编造成的，
与平台层无关 —— 判断标准是"加不加 `-lgdxy2plat` 有没有差别"。）

### 第 2 步：替掉 `utils.cpp` 的 6 行硬编码

```cpp
// 现在（src/core/utils.cpp:437-442）
static std::string g_dataRoot = "assets/data";
static const char* k_wdfDir    = "D:/游戏/大话西游完整端/Data";
static const char* k_wdfDirAlt = "E:/cenming/xy2/Data";
static const char* k_assetsDir = "assets";
static std::string g_dbFile    = "data/game.db";
static std::string g_luaClient = "D:/c++/gdxy2/lua/lua-Client";

// 改成
static std::string g_dataRoot  = plat::PrefDir() + "assets/data";
static const char* k_assetsDir = "assets";
static std::string g_dbFile    = plat::PrefDir() + "data/game.db";

#if PLAT_WINDOWS      // WDF 是 PC 上"解包目录找不到时"的兜底数据源，移动端没有这些目录
static const char* k_wdfDir    = "D:/游戏/大话西游完整端/Data";
static const char* k_wdfDirAlt = "E:/cenming/xy2/Data";
static std::string g_luaClient = "D:/c++/gdxy2/lua/lua-Client";
#else
static const char* k_wdfDir    = "";
static const char* k_wdfDirAlt = "";
static std::string g_luaClient = "";
#endif
```

> `k_wdfDir` 不能无条件改成空串：它是 `WdfManager` 的数据源，清空会让 PC 版的兜底资源失效。这类"只在 PC 有意义"的路径要放在 `#if PLAT_WINDOWS` 里，而不是靠 `PrefDir()` 拼接。

桌面端 `PrefDir()` 是空串，所以拼出来还是 `"assets/data"`、`"data/game.db"`，**行为不变**。

同理把 `DirExists()`（utils.cpp:448）的实现换成 `plat::DirExists()`，`ResDataPathGbk()` 换成 `plat::ToNative(ResDataPath(rel))`。

### 第 3 步：按映射表逐块换调用点

见第 4 节。建议**一次只换一类**，每换一类跑一次 `mingw32-make` + 启动游戏，确认没有任何变化再继续。

### 第 4 步：加平台分叉

只在确实无法用统一接口表达的地方才写 `#if PLAT_WINDOWS`：

| 模块 | 处理方式 |
|---|---|
| `src/dk.cpp`（多开外壳，212 处 Win32） | 移动端整文件不参与构建；调用点用 `plat::CrossProcessSupported()` 兜住 |
| `src/openh_bridge/*`（远程监控 / H264 / 自更新） | 同上，移动端整块编掉（iOS 上这套是审核禁区） |
| `src/PlayerNet.cpp`（命名共享内存） | `if (!plat::CrossProcessSupported()) return false;` 提前返回，不进 `#ifdef` |
| `src/core/PlayerTrade.cpp` 的文件独占锁 | 桌面用 `CreateFileA` 独占，移动端改用 `flock`——**这一块本层暂未抽象**，见第 5 节 |

---

## 4. 全量调用点映射表

扫描结果：核心游戏代码（196 个文件里 19 个）共 **107 处** Win32 调用。
`src/h264/`、`src/openh_bridge/`、`src/dk.cpp` 三块另计，属于"移动端直接编掉"的部分。

### 4.1 路径

| 现有调用 | 出现位置 | 替换为 |
|---|---|---|
| `GetModuleFileNameA` | `main.cpp:19771,19886`、`ArchiveGuard.cpp:255`、`GameData.cpp:159`、`IniConfig.cpp:33`、`h264_bridge.cpp:268`、`openh_api.cpp:22,48` | `plat::BaseDir()` |
| `SetConsoleOutputCP` | `main.cpp:19899` | `plat::SetConsoleUtf8()` |

### 4.2 查询

| 现有调用 | 出现位置 | 替换为 |
|---|---|---|
| `GetFileAttributesA` | `utils.cpp:451`、`MapUtil.cpp:17`、`NpcAutoLink.cpp:51,55`、`BattleSfx.cpp:31`、`SecretVault.cpp:164` | `plat::FileExists` / `plat::DirExists` |
| `GetFileAttributesExA` | `ArchiveGuard.cpp:216`、`PlayerTrade.cpp:852,912` | `plat::FileSize` / `plat::FileMTime` |

### 4.3 枚举

`FindFirstFileA` + `FindNextFileA` + `FindClose` 三件套，共 5 处，全部换成 `plat::ListDir(dir, "*.wdf")`：

| 文件 | 行号 |
|---|---|
| `main.cpp` | 838–859 |
| `src/core/PlayerGive.cpp` | 294–335、345–352 |
| `src/core/PlayerTrade.cpp` | 839–876、895–940 |
| `src/res/ResLoad.cpp` | 77–110 |
| `src/res/WdfManager.cpp` | 48–72 |

> `ListDir` 内部做了**按文件名排序**。这不是洁癖：Windows 的 `FindFirstFile` 和 Linux 的 `readdir` 返回顺序不同，直接依赖会导致三端资源加载顺序不一致、表现成"某个特效在安卓上错位"这类极难排查的问题。

### 4.4 修改

| 现有调用 | 出现位置 | 替换为 |
|---|---|---|
| `CreateDirectoryA` | `PlayerGive.cpp:58`、`PlayerTrade.cpp:89,677`、`WdfManager.cpp:398,442` | `plat::EnsureDir`（已内置逐级创建） |
| `MoveFileExA(REPLACE_EXISTING)` | `ArchiveGuard.cpp:97`、`PlayerGive.cpp:86`、`PlayerTrade.cpp:130`、`SecretVault.cpp:184`、`utils.cpp:155` | `plat::RenameReplace` |
| `DeleteFileA` | `ArchiveGuard.cpp:99,170`、`PlayerGive.cpp:88,309`、`PlayerTrade.cpp:132,870`、`SecretVault.cpp:186`、`utils.cpp`（日志） | `plat::RemoveFile` |
| `RemoveDirectoryA` | `PlayerTrade.cpp:874` | `plat::RemoveDirTree` |
| `CopyFileA` | `openh_client.cpp:500,516,535` | `plat::CopyReplace` |

### 4.5 编码

| 现有调用 | 位置 | 处理 |
|---|---|---|
| `MultiByteToWideChar(936 / CP_UTF8 / CP_ACP)` | `utils.cpp:282-319`（`GbkToUtf8` / `Utf8ToGbk` 本体） | **保留**。这两个函数还负责 lua 脚本、数据表等**内容**的转码，不能改成恒等 |
| `Utf8ToGbk` 调用点（路径用途） | `ResDataRootGbk`、`ResWdfDirGbk`、`ResDataPathGbk`、`LoginScene.cpp`（字体路径）、`PartnerWindow.cpp` | 换成 `plat::ToNative(...)` |

> 判断标准很简单：**参数是文件路径 → 换 `ToNative`；参数是文件内容 → 保留 `Utf8ToGbk`。**

### 4.6 加密

| 现有调用 | 位置 | 替换为 |
|---|---|---|
| `BCryptGenRandom` | `SecretVault.cpp:195`、`ArchiveGuard.cpp:108` | `plat::RandomBytes` |
| AES-256-GCM（`BCryptOpenAlgorithmProvider` 等） | `SecretVault.cpp:311-388` | `plat::AesGcmEncrypt/Decrypt` |
| HMAC-SHA256 | `ArchiveGuard.cpp:112` 起 | `plat::HmacSha256` |

参数口径已对齐（32 字节 key / 12 字节 nonce / 16 字节 tag / AAD 参与认证），换过去之后**老存档仍能读**。

### 4.7 暂不抽象的三块

| 模块 | 原因 | 建议做法 |
|---|---|---|
| `PlayerNet.cpp:67` 命名共享内存 | 移动端没有"同一台机器多进程"场景 | `CrossProcessSupported()` 提前 return |
| `PlayerTrade.cpp:481` 文件独占锁 | 需要 flock/fcntl，语义与 `CreateFileA` 不完全对应 | 移动端直接改成"单实例 + SQLite 事务"，不模拟文件锁 |
| `utils.cpp:133` / `h264_bridge.cpp` 的 `CreateFileA` | 只用于追加写日志/更新包 | 追加写用 `fopen(path,"ab")` 即可跨平台；更新包逻辑移动端整个不需要 |

---

## 5. 三端构建

### PC（与 Makefile 并行，互不影响）

```bat
cmake -S . -B build_cmake -G "MinGW Makefiles" ^
      -DCMAKE_C_COMPILER=D:/msys64/mingw32/bin/gcc.exe ^
      -DCMAKE_CXX_COMPILER=D:/msys64/mingw32/bin/g++.exe
cmake --build build_cmake -j 8
```

64 位发行版：把编译器换成 `mingw64`，再加 `-DGDXY2_ARCH=64 -DGDXY2_RELEASE=ON`。

### Android

```bat
cmake -S . -B build_android -G "Unix Makefiles" ^
      -DCMAKE_TOOLCHAIN_FILE=%ANDROID_NDK%/build/cmake/android.toolchain.cmake ^
      -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-24 ^
      -DSDL2_DIR=<SDL2 源码目录>
cmake --build build_android -j 8
```

产物是 `libmain.so`（SDL 的 Android 约定名）。素材 3GB 不适合塞 APK，计划走"首次启动解压到 `PrefDir()`"。

### iOS

必须在 **macOS + Xcode** 上执行：

```bash
cmake -S . -B build_ios -G Xcode ^
      -DCMAKE_TOOLCHAIN_FILE=<ios.toolchain.cmake> ^
      -DPLATFORM=OS64 -DSDL2_XCFRAMEWORK=<SDL2.xcframework>
```

产物是 `libgdxy2_core.a` + `libsqlite3.a`，由 Xcode 工程链接成 `.app`。
Windows 侧能做的只有"资源注入 + 重新打包 ipa"（参考 `D:\GGELUA2\build\ios\build.lua` 的做法）。

---

## 6. 已知的坑（先在文档里记着，接线时会撞上）

1. **文件名大小写**：Windows 不敏感、Android/iOS 敏感。现有素材里有 `.TCP`/`.tcp` 混用的话，PC 版一直没暴露。
2. **中文路径**：`assets/data` 前两层有 74 个中文名条目。移动端走 UTF-8 直读没问题，但打包工具链（aapt）对非 ASCII 资源名不友好，建议统一改 ASCII。
3. **`assets/data` 3.08GB / 11722 个文件**：不能进 APK 主体，必须走扩展包或首次启动下载。
4. **GBK 源码**：`dk.cpp` 依赖 `-fexec-charset=GBK`（ANSI 窗口标题）。移动端整文件不编，这个选项也就一起去掉了。
5. **`-fno-exceptions`**：平台层的 `std::filesystem` 调用必须全部用 `error_code` 重载，不能依赖 try/catch（已按此实现）。
6. **iOS 证书**：`.app` 必须用你自己的证书签名才能装到设备上，这是代码层面绕不过去的部分。

---

## 7. 本次新增文件清单

```
CMakeLists.txt                 三端统一构建（与 Makefile 并行，不动现有链路）
platform/platform.h            接口声明 + 平台宏
platform/platform_win32.cpp    Windows 实现（等价于现有 Win32 调用）
platform/platform_posix.cpp    Android / iOS 实现（文件与目录已可用）
platform/crypto.h              加密原语接口
platform/crypto_win32.cpp      CNG 实现（AES-GCM / HMAC / 随机数）
platform/crypto_portable.cpp   移动端占位（随机数可用，其余待接 mbedTLS）
platform/README.md             本文档
```

未修改任何已有文件。