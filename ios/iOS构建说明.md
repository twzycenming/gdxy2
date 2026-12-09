# gdxy2 iOS 端构建说明

## 先说清楚一件事：iOS 的二进制只能在 Mac 上编

`D:\GGELUA2\build\ios` 那套能纯 Windows 出 ipa，是因为它压根不编译——`GGELUA.zip` 里已经放好了预编译的 `GGELUA.app`（可执行文件只有 72KB，是个跑 Lua 的壳），`build.lua` 干的事只是「解压 → 换 assets → 改 Info.plist → 重新 zip」。

gdxy2 不是这种东西：198 个 cpp、约 34.8 万行原生 C++，必须交叉编译成 iOS 的 Mach-O arm64。Windows 上没有 iOS SDK、没有 clang 的 Apple 后端、没有 ld64、没有 Xcode，**这一步物理上做不到**。

所以本工程分成两半：

| 阶段 | 在哪做 | 产出 |
|---|---|---|
| 编译 + 塞资源 + 打 ipa | macOS（Xcode + CMake） | `ios/gdxy2_unsigned.ipa` |
| 后处理/重打 ipa | Windows（可选） | 用 `打包iOS.bat` 把 Mac 出的 `.app` 重新塞资源打 ipa |
| 签名安装 | Windows（爱思助手等） | 能装的 ipa |

如果你的 Mac 上已经把资源和 ipa 都出好了，Windows 这边什么都不用做，直接拿 ipa 去签。

---

## 目录结构

```
D:\c++\gdxy2\
├─ ios\
│  ├─ CMakeLists.txt        iOS 构建工程（源码清单与 Android.mk 完全对齐）
│  ├─ Info.plist            bundle id / 显示名 / 横屏全屏 / 图标清单
│  ├─ AppIcon\              13 张 png 图标（29 ~ 1024，已按 iOS 命名规则生成）
│  ├─ build_ios.sh          Mac 上一键：cmake + xcodebuild + 塞资源 + 打未签名 ipa
│  └─ iOS构建说明.md         本文件
├─ platform\
│  └─ ios_entry.c           iOS 入口胶水（SDL_main 转发 + 工作目录/资源软链）
└─ 打包iOS.bat              Windows 端：把 Mac 拷回来的 .app 塞资源打成 ipa
```

---

## 零、GGELUA 的 iOS 出包是怎么做的（对照）

调用链（`D:\GGELUA2\projects\xy\iso\.vscode\tasks.json`）：

```
VS Code 任务 ggebuild_ios
  → %GGELUA%/build/ios/build.bat <项目目录>
  → lua D:\GGELUA2\build\build.lua iOS
  → require('build/ios/build')                    -- D:\GGELUA2\build\ios\build.lua
  → 项目自己的 .vscode/ggebuild.lua 里的 iOS 分支
  → 写出iPhoneOS('mygame', '苹果西游', './.vscode/icon.png')
```

`build/ios/build.lua` 里 `iPhoneOS` 实际做的 8 件事：

1. 删 `.ggelua`，建 `.ggelua/ios/`
2. `unzip build/ios/GGELUA.zip -d .ggelua/ios/Payload` → 得到 `Payload/GGELUA.app/`
3. 删掉 app 里的 `assets`，`写出脚本` 把项目 Lua 编成 `GGELUA.app/ggelua.com`
4. 复制 `build/ios/Info.plist`，用 `gsub` 改两处：`org.ggelua.game` → `com.GGELUA.<包名>`、`GGEGAME` → `<显示名>`
5. 写资源：把 `assets` 整个目录复制进 `GGELUA.app/`；**遍历时发现路径含中文直接 `error('路径中包含了中文')`**
6. 写图标：**只生成一张 76×76 的 `Icon.png`** 放在 `.app` 根
7. 打包：`cd .ggelua/ios && zip -r ../../<appname>.ipa Payload`
8. 签名：函数体里就一句 `print('未实现')`

所以它在 Windows 上零编译出 ipa 的全部秘密，就是 `GGELUA.zip` 里那个 **预编译好的 `GGELUA.app`**（可执行文件 72KB + 一堆 `.framework`）。这一步是 GGE 作者在 Mac 上做好的，用户只是在做「换资源 + 改 plist + zip」。

**这条路的边界**：gdxy2 没有对应的预编译 `.app`，34.8 万行 C++ 必须自己编，所以不可能照抄。但有三件事可以直接借鉴，已经落到本工程里：

| GGELUA 的做法 | 本工程对应 |
|---|---|
| ipa = `Payload/<名字>.app` + zip | `build_ios.sh` 与 `打包iOS.bat` 同结构 |
| 只做一张 76×76 `Icon.png` 兜底 | 已补 `ios/AppIcon/Icon.png`（在 13 张规范尺寸之外多一张，侧载时最稳） |
| 资源路径含中文就报错 | 两个打包脚本都加了非 ASCII 路径检查（改成警告+清单，不中断，因为有 `path_alias` 的 `_uXXXX` 兜底） |
| 签名留空 | 一样不签，交给你用爱思助手 |

顺带一个印证：`ggebuild.lua` 的 Android 分支用 `assets/%08X`（`gge.hash`）给非 map 资源改名 —— 你工程里 `20029D76.was` 这类文件名就是这么来的，移动端本来就该走 hash 名，中文名是靠 `path_alias` 兜的。

---

## 一、Mac 上编译（只有这一步需要 Mac）

### 1. 准备环境

```bash
# 装 Xcode（App Store 里装完整版），然后：
sudo xcode-select -s /Applications/Xcode.app
xcodebuild -license accept

# 装 CMake
brew install cmake
```

要求：Xcode 13 以上（本工程最低 iOS 15.0，Xcode 13 起支持）。

### 2. 把工程拷到 Mac

整个 `D:\c++\gdxy2` 目录拷过去（含 `assets`，约 2GB；不含 `build_android`、`build` 之类中间目录也行，能省几个 G）。

### 3. 跑脚本

```bash
cd /path/to/gdxy2
chmod +x ios/build_ios.sh
./ios/build_ios.sh
```

脚本干的事：

1. `cmake -G Xcode -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_ARCHITECTURES=arm64` 配置
2. 首次运行会自动从 GitHub 拉 SDL2 2.30.9 / SDL2_ttf 2.22.0 / SDL2_mixer 2.8.0 / freetype 2.13.3 / zlib 1.3.1 源码并编译（首次 10~20 分钟）
3. 编 `gdxy2.app`，**不签名**（`CODE_SIGNING_ALLOWED=NO`）
4. `ditto` 把 `assets/` 塞进 `gdxy2.app/assets/`
5. 组装 `Payload/` 打成 `ios/gdxy2_unsigned.ipa`

产物：`ios/gdxy2_unsigned.ipa`（约 2GB，因为素材本身近 2GB 且多为已压缩格式）

### 4. 网络拉不动依赖怎么办

国内访问 GitHub 慢的话，先手动 clone 到任意目录，再用环境变量指过去，脚本会跳过下载：

```bash
export FETCHCONTENT_SOURCE_DIR_ZLIB=/opt/src/zlib
export FETCHCONTENT_SOURCE_DIR_FREETYPE=/opt/src/freetype
export FETCHCONTENT_SOURCE_DIR_SDL2=/opt/src/SDL
export FETCHCONTENT_SOURCE_DIR_SDL2TTF=/opt/src/SDL_ttf
export FETCHCONTENT_SOURCE_DIR_SDL2MIXER=/opt/src/SDL_mixer
./ios/build_ios.sh
```

`SDL_mixer` 只拉一个子模块（`external/dr_libs`，MP3 解码用）：

```bash
git clone --depth 1 -b release-2.8.0 https://github.com/libsdl-org/SDL_mixer.git /opt/src/SDL_mixer
cd /opt/src/SDL_mixer && git submodule update --init external/dr_libs
```

---

## 二、Windows 端后处理（可选）

如果 Mac 已经出了 ipa，这步跳过。

如果只拿到 `gdxy2.app`（比如想换素材/换图标后重打），把它整个目录拷到：

```
D:\c++\gdxy2\ios\build-ios\Release-iphoneos\gdxy2.app
```

然后双击 `打包iOS.bat`，它做三件事：清空 `.app/assets` → 用 robocopy 把 `D:\c++\gdxy2\assets` 镜像进去 → 7-Zip 以 UTF-8 文件名标志打 zip 成 `ios\gdxy2_unsigned.ipa`。

> 注意：`.app` 是在 Mac 上编的，PowerShell/bat 只做搬运和打包，不碰二进制。

---

## 三、签名安装

1. 把 `gdxy2_unsigned.ipa` 拷到 Windows
2. 爱思助手 → 应用游戏 → 导入 ipa → 一键签名/自签安装
3. 免费开发者证书 7 天过期；过期后**直接对同一个 ipa 重签就行**，不用重新打包

包信息：bundle id `com.GGELUA.game`（与安卓一致），显示名「西游2单机版」，横屏全屏。

---

## 四、这次对源码做了哪些改动（安卓/PC 都没影响）

| 文件 | 改动 | 影响面 |
|---|---|---|
| `main.cpp` | 素材解压块的条件从 `#if defined(GDXY2_ANDROID)` 改为 `&& !defined(GDXY2_IOS)` | iOS 走空实现（资源就在包里，无需解压）；安卓原样 |
| `platform/android_win32_stub.cpp` | 编译条件扩为 `__ANDROID__ \|\| GDXY2_IOS`；`android/log.h` 换成 `STUB_LOG` 宏，iOS 走 stderr | 安卓仍走 `__android_log_print` |
| `platform/android_openh_stub.cpp` | 同上，条件扩到 iOS | 安卓不变 |
| `platform/android_bcrypt.cpp` | 同上 | 安卓不变 |
| `platform/android_dk_stub.cpp` | 同上（原本无 log 依赖） | 安卓不变 |
| `platform/ios_entry.c` | **新增**，SDL_main 转发 + 工作目录切到 `Documents/gdxy2` + `assets` 软链到包内 | 只参与 iOS 编译 |

`GDXY2_IOS` 与 `GDXY2_ANDROID` 会在 iOS 构建里**同时定义**：源码里那 24 处 `GDXY2_ANDROID` 表达的是「移动端 vs PC」（固定画布缩放、UI 布局、输入法、退出进程），iOS 需要一模一样的移动端行为；真正安卓专属的只有素材解压那一块，已经用 `!defined(GDXY2_IOS)` 精确切掉了。

---

## 五、待真机验证的点（我没有 Mac，无法本地验证）

按风险从高到低：

1. **依赖首次编译**：SDL2_mixer 2.8.0 在 iOS 上如果报缺符号（`music_mp3` 之类），把 `ios/CMakeLists.txt` 里 `SDL2MIXER_MP3` 改成 `OFF` 先跑通纯 WAV，再补 MP3。游戏里的登录音乐会掉，但主流程不受影响。
2. **`assets` 软链**：`platform/ios_entry.c` 里用 `symlink` 把 `Documents/gdxy2/assets` 指到包内。iOS 沙箱允许容器内建软链、也允许读自己 bundle，理论上没问题；真机若报资源找不到，把这段改成「首次启动整目录 ditto 拷贝」即可（代价是双倍占空间）。
3. **横向画布与触摸坐标**：复用安卓那套 `FixedCanvas` / `InputScale`，理论上一致，但 iOS 的 `SDL_GetWindowSize` 在启动瞬间可能返回 0（Safe Area 未生效），若出现坐标整体偏移要在这里加一次延迟重算。
4. **返回/退出**：iOS 没有返回键，`atl+s` 系统窗口里的「退出游戏」按钮就是唯一出口，`_exit(0)` 在 iOS 上同样可用。
5. **文件共享**：`Info.plist` 已开 `UIFileSharingEnabled`，存档在「文件」App 的 `gdxy2` 目录下可见，方便导出 `debug.txt` 排查。

---

## 六、和安卓构建的关系

`build_android/` 那一整套（`编译安卓包.bat`、`tools.cfg`、`ndkproj`、`shell_smali`）**一个字都没动**，安卓继续按原来的方式出包。iOS 只是新增了 `ios/` 目录和 `platform/ios_entry.c`，外加四个 stub 的编译条件扩了一档。