# =============================================================================
#  gdxy2 —— iOS 构建工程（CMake，需在 macOS + Xcode 上跑）
#
#  为什么不用 Android.mk / 安卓那套：安卓是 NDK 交叉编 .so 塞进 APK 壳，
#  iOS 必须产出 Mach-O arm64 可执行文件 + .app 目录结构，只能靠 Apple 工具链。
#  Windows 上没有 iOS SDK，所以这份 CMakeLists 只能在 Mac 上执行，见 README。
#
#  与安卓构建（build_android/ndkproj/jni/game/Android.mk）保持同一份源码清单：
#    - 排除 src/dk.cpp、src/PlayerNet.cpp        → 由 platform/android_dk_stub.cpp 顶
#    - 排除 src/h264/**、src/openh_bridge/**      → 由 platform/android_openh_stub.cpp 顶
#    - 排除 platform/android_assets.cpp           → iOS 资源在 .app 内，不需要解压
#    - 排除 platform/android_apk_reader.cpp       → 同上，不读 APK
#
#  用法（Mac）：
#    cmake -S ios -B ios/build-ios -G Xcode \
#          -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_ARCHITECTURES=arm64
#    cmake --build ios/build-ios --config Release
#  或者直接跑 ios/build_ios.sh（推荐，它还会把 assets 塞进 .app 并打成未签名 ipa）
# =============================================================================
cmake_minimum_required(VERSION 3.21)
project(gdxy2 LANGUAGES C CXX)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
    message(FATAL_ERROR
        "这份工程是 iOS 专用的，必须传 -DCMAKE_SYSTEM_NAME=iOS。\n"
        "PC 版请用根目录的 编译开发版.bat / 编译正式版.bat。")
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_OSX_DEPLOYMENT_TARGET "15.0" CACHE STRING "iOS 最低版本" FORCE)
set(CMAKE_OSX_ARCHITECTURES    "arm64" CACHE STRING "" FORCE)
set(CMAKE_XCODE_ATTRIBUTE_ONLY_ACTIVE_ARCH "NO")

get_filename_component(GD_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
set(GD_THIRD "${GD_ROOT}/third_party")

# -----------------------------------------------------------------------------
#  依赖：全部源码自动下载编译（不依赖 brew / CocoaPods）
#  国内网络慢可以设 FETCHCONTENT_SOURCE_DIR_<名字> 指向本地已解压的源码目录。
# -----------------------------------------------------------------------------
include(FetchContent)
set(FETCHCONTENT_QUIET OFF)

# ---- zlib ----
FetchContent_Declare(zlib
    GIT_REPOSITORY https://github.com/madler/zlib.git
    GIT_TAG        v1.3.1
    GIT_SHALLOW    TRUE)
set(ZLIB_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(ZLIB_BUILD_TESTING  OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(zlib)

# ---- freetype（只要骨架，不要 png/harfbuzz/brotli，减少体积和坑） ----
FetchContent_Declare(freetype
    GIT_REPOSITORY https://github.com/freetype/freetype.git
    GIT_TAG        VER-2-13-3
    GIT_SHALLOW    TRUE)
set(FT_DISABLE_HARFBUZZ ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BROTLI   ON CACHE BOOL "" FORCE)
set(FT_DISABLE_PNG      ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BZIP2    ON CACHE BOOL "" FORCE)
set(FT_DISABLE_ZLIB     OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS   OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(freetype)

# ---- SDL2（uikit 后端由 SDL 自己按 CMAKE_SYSTEM_NAME=iOS 打开） ----
FetchContent_Declare(sdl2
    GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
    GIT_TAG        release-2.30.9
    GIT_SHALLOW    TRUE)
set(SDL2_STATIC          ON  CACHE BOOL "" FORCE)
set(SDL2_SHARED          OFF CACHE BOOL "" FORCE)
set(SDL2_TEST            OFF CACHE BOOL "" FORCE)
set(SDL2_DISABLE_SDL2MAIN OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(sdl2)

# ---- SDL2_ttf：只把 SDL_ttf.c 拿来自己编 ----
#  不走它自带的 CMakeLists，因为它 find_package(Freetype) 会去系统里找 freetype，
#  Mac 上没装就挂；我们已经在上面把 freetype 编成 target 了，直连更干净。
FetchContent_Declare(sdl2ttf
    GIT_REPOSITORY https://github.com/libsdl-org/SDL_ttf.git
    GIT_TAG        release-2.22.0
    GIT_SHALLOW    TRUE
    GIT_SUBMODULES "")            # 不拉 external/freetype 子模块
FetchContent_GetProperties(sdl2ttf)
if(NOT sdl2ttf_POPULATED)
    FetchContent_Populate(sdl2ttf)
endif()

add_library(gd_sdl2ttf STATIC "${sdl2ttf_SOURCE_DIR}/SDL_ttf.c")
target_include_directories(gd_sdl2ttf PUBLIC "${sdl2ttf_SOURCE_DIR}")
target_link_libraries(gd_sdl2ttf PUBLIC SDL2::SDL2-static freetype)

# ---- SDL2_mixer：走官方 CMake，只要 WAV + MP3(minimp3) ----
#  坑：2.8.0 里 MP3 走自带的 minimp3，dr_libs 在 src/codecs/dr_libs（源码树内），
#  根本不存在 external/dr_libs 这个子模块。原先写 GIT_SUBMODULES "external/dr_libs"
#  会让 FetchContent 去 update 一个不存在的子模块，配置阶段直接失败：
#    error: pathspec 'external/dr_libs' did not match any file(s) known to git
#  素材实际只有 .wav(2369) 和 .mp3(42)，OGG/FLAC/OPUS 全关，一个子模块都不用拉。
FetchContent_Declare(sdl2mixer
    GIT_REPOSITORY https://github.com/libsdl-org/SDL_mixer.git
    GIT_TAG        release-2.8.0
    GIT_SHALLOW    TRUE
    GIT_SUBMODULES "")
set(SDL2MIXER_VENDORED    ON  CACHE BOOL "" FORCE)
set(SDL2MIXER_MP3         ON  CACHE BOOL "" FORCE)
set(SDL2MIXER_MP3_MINIMP3 ON  CACHE BOOL "" FORCE)
set(SDL2MIXER_OGG      OFF CACHE BOOL "" FORCE)
set(SDL2MIXER_FLAC     OFF CACHE BOOL "" FORCE)
set(SDL2MIXER_OPUS     OFF CACHE BOOL "" FORCE)
set(SDL2MIXER_MOD      OFF CACHE BOOL "" FORCE)
set(SDL2MIXER_MIDI     OFF CACHE BOOL "" FORCE)
set(SDL2MIXER_WAVPACK  OFF CACHE BOOL "" FORCE)
set(SDL2MIXER_TESTS    OFF CACHE BOOL "" FORCE)
set(SDL2MIXER_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SDL2MIXER_INSTALL  OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(sdl2mixer)

# -----------------------------------------------------------------------------
#  游戏源码（规则与 Android.mk 完全一致）
# -----------------------------------------------------------------------------
file(GLOB GD_SRC_L1 "${GD_ROOT}/src/*.cpp")
file(GLOB GD_SRC_L2 "${GD_ROOT}/src/*/*.cpp")
set(GD_GAME_SRC ${GD_SRC_L1} ${GD_SRC_L2})
# 多开外壳 / 共享内存：iOS 单进程，用 stub 顶
list(FILTER GD_GAME_SRC EXCLUDE REGEX "/src/(dk|PlayerNet)\\.cpp$")
# 外部 exe 更新与 openh264 桥：移动端不接
list(FILTER GD_GAME_SRC EXCLUDE REGEX "/src/(h264|openh_bridge)/")

# 纯 C 源码：上面只 glob 了 .cpp，这两个得点名加（与 Android.mk 完全一致）
#   src/core/tweetnacl.c → Ed25519 验签，GameData.cpp 在用
#   src/sqlite3.c        → SQLite amalgamation，SQLiteDB.cpp 在用
#   src/audio/gsm610/*.c → GSM 6.10 解码器（老客户端音效全是这个格式，见 audio/GsmWav.h）
# 漏掉它们的后果是链接期 undefined symbol: crypto_sign_open / sqlite3_open_v2 / gsm_create
file(GLOB GD_GSM610_SRC "${GD_ROOT}/src/audio/gsm610/*.c")
list(APPEND GD_GAME_SRC
    "${GD_ROOT}/src/core/wire_crypto.c"
    "${GD_ROOT}/src/core/tweetnacl.c"
    "${GD_ROOT}/src/sqlite3.c"
    ${GD_GSM610_SRC})

# 平台层：posix 主体 + 三个垫片（安卓/iOS 共用）+ iOS 入口胶水
set(GD_PLAT_SRC
    "${GD_ROOT}/platform/platform_posix.cpp"
    "${GD_ROOT}/platform/path_alias.cpp"
    "${GD_ROOT}/platform/android_win32_stub.cpp"
    "${GD_ROOT}/platform/android_dk_stub.cpp"
    "${GD_ROOT}/platform/android_openh_stub.cpp"
    "${GD_ROOT}/platform/android_bcrypt.cpp"
    "${GD_ROOT}/platform/ios_entry.c"
    "${GD_ROOT}/platform/ios_splash.m")

add_executable(gdxy2 MACOSX_BUNDLE
    "${GD_ROOT}/main.cpp"
    ${GD_GAME_SRC}
    ${GD_PLAT_SRC})

# -----------------------------------------------------------------------------
#  头文件：platform/android_include 必须排第一，让 20 来个文件的
#  #include <windows.h> 命中垫片（和安卓构建同一个技巧）
# -----------------------------------------------------------------------------
target_include_directories(gdxy2 PRIVATE
    "${GD_ROOT}/platform/android_include"
    "${GD_ROOT}/platform"
    "${GD_ROOT}/include"
    "${GD_ROOT}/src")
file(GLOB GD_INC_SUBDIRS LIST_DIRECTORIES true "${GD_ROOT}/include/*")
foreach(_d IN LISTS GD_INC_SUBDIRS)
    if(IS_DIRECTORY "${_d}")
        target_include_directories(gdxy2 PRIVATE "${_d}")
    endif()
endforeach()

# -----------------------------------------------------------------------------
#  宏：GDXY2_IOS 是"我确实是 iOS"；
#  GDXY2_ANDROID 是历史命名，源码里那 24 处它代表的是"移动端 vs PC"，
#  iOS 需要同样的行为（固定画布缩放、UI 布局、输入法、退出进程），所以一起定义。
# -----------------------------------------------------------------------------
target_compile_definitions(gdxy2 PRIVATE
    GDXY2_ANDROID=1
    GDXY2_IOS=1
    # 版本串跟 Android.mk 保持一致（服务端 apk_version.txt 比对用；iOS 不走 APK 热更）
    GDXY2_APP_VERSION="1.0.1")

# 与安卓一致：整个工程不抛异常、不开 RTTI
target_compile_options(gdxy2 PRIVATE -fno-exceptions -fno-rtti)

target_link_libraries(gdxy2 PRIVATE
    gd_sdl2ttf
    SDL2_mixer::SDL2_mixer-static
    SDL2::SDL2-static
    freetype)

# -----------------------------------------------------------------------------
#  iOS 入口：必须由 SDL 的 main 起进程，才会走 UIApplicationMain
#  （NULL 掉这一步 = 黑屏；原因见 platform/ios_entry.c 顶部注释）
#   SDL 的 SDL2main 目标在 iOS 上就是 src/main/uikit/SDL_uikit_main.c，
#   它提供 main() → SDL_UIKitRunApp(argc, argv, SDL_main) → UIApplicationMain。
#   main.cpp 在 iOS 上不定义 SDL_MAIN_HANDLED，所以它的 main 会被 SDL_main.h
#   改名成 SDL_main（C 链接），正好被这个 main 调起来。
# -----------------------------------------------------------------------------
if(TARGET SDL2::SDL2main)
    target_link_libraries(gdxy2 PRIVATE SDL2::SDL2main)
else()
    # 兜底：万一这个 SDL 版本不导出 SDL2main 目标，就直接编那一个文件
    target_sources(gdxy2 PRIVATE "${sdl2_SOURCE_DIR}/src/main/uikit/SDL_uikit_main.c")
endif()

# -----------------------------------------------------------------------------
#  Apple Framework：SDL 的 CMakeLists 里挂框架用的是
#    target_link_libraries(SDL2-static PRIVATE ${EXTRA_LIBS})
#  PRIVATE 不会传给使用者，所以链接这个 app 时必须自己补一遍，
#  否则链接期一堆 undefined symbol: _OBJC_CLASS_$_UIApplication 之类。
#  纯静态库工程没有 CocoaPods / 没有其他方式自动带上，只能显式写。
# -----------------------------------------------------------------------------
target_link_libraries(gdxy2 PRIVATE
    "-framework UIKit"
    "-framework Foundation"
    "-framework CoreFoundation"
    "-framework CoreGraphics"
    "-framework QuartzCore"
    "-framework CoreVideo"
    "-framework CoreAudio"
    "-framework AudioToolbox"
    "-framework AVFoundation"
    "-framework CoreMotion"
    "-framework CoreHaptics"
    "-framework GameController"
    "-framework CoreBluetooth"
    "-framework Metal"
    "-framework OpenGLES"
    "-framework ImageIO"
    -lobjc)

# -----------------------------------------------------------------------------
#  Bundle 配置
# -----------------------------------------------------------------------------
set_target_properties(gdxy2 PROPERTIES
    OUTPUT_NAME                "gdxy2"
    MACOSX_BUNDLE_INFO_PLIST   "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist"
    MACOSX_BUNDLE_BUNDLE_NAME  "gdxy2"
    MACOSX_BUNDLE_GUI_IDENTIFIER "com.GGELUA.game"
    MACOSX_BUNDLE_BUNDLE_VERSION "1.0"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "1.0"
    RESOURCE_LOCK              ""
    # 全部不签名，签名留给用户用爱思助手等第三方工具做
    XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED "NO"
    XCODE_ATTRIBUTE_CODE_SIGN_IDENTITY  ""
    XCODE_ATTRIBUTE_CODE_SIGNING_REQUIRED "NO"
    XCODE_ATTRIBUTE_EXPANDED_CODE_SIGN_IDENTITY ""
    XCODE_ATTRIBUTE_ENABLE_BITCODE      "NO"
    XCODE_ATTRIBUTE_IPHONEOS_DEPLOYMENT_TARGET "15.0"
    XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2"
    XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_APPICON_NAME ""
    XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "com.GGELUA.game"
    XCODE_ATTRIBUTE_ENABLE_USER_SCRIPT_SANDBOXING "NO")

# 图标：直接放 .app 根，靠 Info.plist 的 CFBundleIconFiles 找（不搞 Assets.xcassets，
# 省掉 actool，爱思助手读的也是这几张 png）
file(GLOB GD_ICONS "${CMAKE_CURRENT_SOURCE_DIR}/AppIcon/*.png")
if(GD_ICONS)
    set_source_files_properties(${GD_ICONS} PROPERTIES MACOSX_PACKAGE_LOCATION "")
    target_sources(gdxy2 PRIVATE ${GD_ICONS})
endif()

# 启动图：点开图标到 main() 跑起来之间（34 张加密表在 main 之前就构造了），
#   进程还没有窗口，画不了任何东西，只能靠系统贴的这张启动图撑着，
#   否则那一段就是纯黑（用户会以为卡死）。Info.plist 的 UILaunchScreen/UIImageName 指向它。
file(GLOB GD_LAUNCH "${CMAKE_CURRENT_SOURCE_DIR}/LaunchImage*.png")
if(GD_LAUNCH)
    set_source_files_properties(${GD_LAUNCH} PROPERTIES MACOSX_PACKAGE_LOCATION "")
    target_sources(gdxy2 PRIVATE ${GD_LAUNCH})
endif()

# 注意：assets（约 2GB）不在这里 add，走 build_ios.sh 里的 rsync，
# 因为 CMake 的 copy 资源会给每个文件建依赖，2GB 内容会让 Xcode 索引卡死。
