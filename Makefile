#================ Architecture Switch ================
# 用法：
#   mingw32-make            编译 32 位（默认）
#   mingw32-make ARCH=64    编译 64 位
#
# 两套工具链都装在 D:\msys64 下，这里写死完整路径，避免依赖 PATH。
# 32 位：mingw32\bin  + libs\   （libSDL2.dll.a / libSDL2_ttf.dll.a）
# 64 位：mingw64\bin  + libs64\ （libSDL2.dll.a / libSDL2_ttf.dll.a）

ARCH ?= 32

# 本文件所有 recipe 都是 cmd 语法（if not exist / mkdir / del /Q / copy /Y / rmdir /S），
# 必须显式指定 cmd.exe：GNU Make 默认 SHELL=sh.exe，只要 PATH 里能找到 sh.exe
# 就会用 sh 执行，cmd 语法会报成 "The syntax of the command is incorrect" 或
# "Access is denied" 这类看起来毫不相关的错误。
SHELL := cmd.exe
.SHELLFLAGS := /c

ifeq ($(ARCH),64)
    CXX       := D:/msys64/mingw64/bin/g++.exe
    CC        := D:/msys64/mingw64/bin/gcc.exe
    LIBDIR    := libs64
    BUILD_DIR := build64
    DLLSRC    := libs64
    ARCHNAME  := 64
    # 本机 gcc 默认解析的 as.exe 路径不对（会在汇编阶段静默失败），
    # 用 -B 强制指定工具目录，下面的 CXXFLAGS/CFLAGS 都会带上。
    TOOLBIN   := D:/msys64/mingw64/bin
    WINDRES   := D:/msys64/mingw64/bin/windres.exe
    # mingw64 是 posix 线程模型，静态 libstdc++ 之后仍会残留
    # libwinpthread-1.dll 这个运行期依赖。
    # 想彻底去掉它，必须显式链静态库 libwinpthread.a 本体：
    # gcc 默认的 -lwinpthread 会先命中 libwinpthread.dll.a（导入库），
    # 而 -Wl,-Bstatic 对 .dll.a / .a 两个都是 archive 的库不起作用。
    RTLINK    := -static-libgcc -static-libstdc++
    # --whole-archive 是必须的：libwinpthread.a 若按常规顺序排在
    # 隐式 -lstdc++ 之前，扫描它时还没有未定义的 pthread 符号，
    # 整个 archive 会被跳过，符号最后还是由 libwinpthread.dll.a 提供。
    THREADLIB := -Wl,--whole-archive D:/msys64/mingw64/lib/libwinpthread.a -Wl,--no-whole-archive
else
    CXX       := D:/msys64/mingw32/bin/g++.exe
    CC        := D:/msys64/mingw32/bin/gcc.exe
    LIBDIR    := libs
    BUILD_DIR := build
    DLLSRC    := libs
    ARCHNAME  := 32
    # 本机 gcc 默认解析的 as.exe 路径不对（会在汇编阶段静默失败），
    # 用 -B 强制指定工具目录，下面的 CXXFLAGS/CFLAGS 都会带上。
    TOOLBIN   := D:/msys64/mingw32/bin
    WINDRES   := D:/msys64/mingw32/bin/windres.exe
    # mingw32 是 win32 线程模型，本身不依赖 libwinpthread
    RTLINK    := -static-libgcc -static-libstdc++
    THREADLIB :=
endif

TARGET := was_test.exe

# 显式指定默认目标：文件里第一个出现的目标会被当成默认，
# 而 ggulua.dll 规则排在前面，不写这句 make 就只编 DLL、不编 exe。
.DEFAULT_GOAL := all

#================ Debug Hooks (自检钩子) ================
# 默认 0：调试钩子的代码根本不编进 exe（release）。
# DEBUG_HOOKS=1：加 -DGDXY2_ENABLE_DEBUG_HOOKS，输出独立的 was_test_dbg.exe，
#                且用 build_dbg 目录，避免两套编译选项共用对象文件。
# 运行时仍需 GDXY2_DEBUG_HOOKS=1 才会真正执行。
DEBUG_HOOKS ?= 0
ifeq ($(DEBUG_HOOKS),1)
    HOOK_FLAGS := -DGDXY2_ENABLE_DEBUG_HOOKS -DGDXY2_ENABLE_RESIGN
    BUILD_DIR := $(BUILD_DIR)_dbg
    TARGET := was_test_dbg.exe
endif
# 发行版（DEBUG_HOOKS=0）不定义 GDXY2_ENABLE_RESIGN：
# --resign 解析与重签分支都不编进 exe，存档升级/抢救必须用调试构建跑一次。

#================ Release Build (发行版 / 发出去给别人玩的包) ================
# 默认 0 = 开发构建：保留控制台窗口，debug.txt / debug.txt.raw / scene_ani_cal.log /
#   dk_tabs.log 照常生成（自检、抓日志都靠它）。
# 1 = 发行版（发出去给别人玩的包）：
#     -DGDXY2_RELEASE  代码里关掉所有日志落盘（utils.hpp 的 LOG_ON 失效 → ClearLog 直接 return，
#                      不建 debug.txt.raw/debug.txt、不装 atexit 与看门狗线程；
#                      SceneAni 的 scene_ani_cal.log、dk.cpp 的 dk_tabs.log 也不写）
#     -mwindows        链接子系统从 console 改成 windows：双击运行不再弹黑框
#   编译选项不同，必须换对象目录（build_rel / build64_rel），否则 make 会复用开发版 .o，
#   宏根本没生效、链接出来还是带控制台的版本。
#
#   用法：
#     mingw32-make                 → 开发版  build\was_test.exe   （带控制台、写日志）
#     mingw32-make RELEASE=1       → 发行版  build_rel\was_test.exe（无控制台、无日志文件）
#     mingw32-make ARCH=64 RELEASE=1
RELEASE ?= 0
ifeq ($(RELEASE),1)
    REL_FLAGS  := -DGDXY2_RELEASE
    BUILD_DIR  := $(BUILD_DIR)_rel
    REL_LDFLAGS := -mwindows
    # 发行版产物另起名字，避免把开发用的 was_test.exe（带控制台/写日志）覆盖掉。
    # 打包发给别人时把 was_test_rel.exe 改名成 was_test.exe 即可（同一份 exe 内部自己
    # 提路径都走 GetModuleFileName，不认文件名）。
    # 和 DEBUG_HOOKS=1 别一起用（那个走 was_test_dbg.exe），这里不抢它的产物名。
ifneq ($(DEBUG_HOOKS),1)
    TARGET     := was_test_rel.exe
endif
endif

# SQLite 独立动态库：导入库放 $(LIBDIR)，运行时 DLL 部署到 exe 同级目录
SQL_DLL    := $(LIBDIR)/sqlite3.dll
SQL_IMPLIB := $(LIBDIR)/libsqlite3.dll.a

#================ 主程序版本号 ================
# 编译进 openh 桥接层（src/openh_bridge/h264_bridge.cpp），用于和服务端下发的 exe 版本比对。
# 默认 1.0.0 —— 对齐服务端 SERVER_EXE_VERSION，首次部署不会触发下载；
# 以后服务端换新 exe 时两边一起加版本：make APPVER=1.0.1。
# gdxy2.ini [H264] ExeVersion 可运行时覆盖（一般不用填）。
APPVER ?= 1.0.5

#================ Compile Options ================
# 源码是 GBK 编码：GCC 默认把源码当 UTF-8 处理，但实测中文注释/字符串
# 会原样透传，所以不加 -finput-charset 也能编译且运行时仍是 GBK 字节。
CXXFLAGS := \
    -B $(TOOLBIN) \
    -Os \
    -s \
    -fno-rtti \
    -fno-exceptions \
    -ffunction-sections \
    -fdata-sections \
    -fno-ident \
    -std=c++17 \
    -Iinclude \
    -Iinclude/war \
    -Iinclude/core \
    -Iinclude/res \
    -Iinclude/ui \
    -Iinclude/map \
    -Iinclude/data \
    -Iinclude/audio \
    -Isrc \
    -Iinclude/SDL2 \
    -DGDXY2_APP_VERSION=\"$(APPVER)\" \
    $(HOOK_FLAGS) \
    $(REL_FLAGS)

#================ C Compile Options ================
# src/sqlite3.c 是 SQLite 官方 amalgamation（纯 C 源码），
# 现在不再编进 exe，而是单独打成 sqlite3.dll（$(LIBDIR)/sqlite3.dll），
# 由 was_test.exe 运行期动态加载；必须交给 gcc，g++ 会把 .c 当 C++ 解析。
#
# 注意：amalgamation 用 SQLITE_API 宏修饰所有 API，默认是空；
# 编 DLL 时把它定义成 __declspec(dllexport) 才有导出符号。
CFLAGS := \
    -B $(TOOLBIN) \
    -Os \
    -fno-ident \
    -ffunction-sections \
    -fdata-sections

SQLFLAGS := \
    -D"SQLITE_API=__declspec(dllexport)" \
    -shared \
    -static-libgcc \
    -Wl,--gc-sections \
    -s

#================ Link Options ================
# 全部动态链接：只链导入库（$(LIBDIR)\*.dll.a），
# 运行时需要 exe 同目录下有 SDL2.dll 和 SDL2_ttf.dll（位数必须一致）。

LDFLAGS := \
    -B $(TOOLBIN) \
    -L$(LIBDIR) \
    $(RTLINK) \
    -Wl,--gc-sections \
    -s \
    $(REL_LDFLAGS)

#================ Libraries ================

# bcrypt：数据表 AES-256-GCM 解密（Windows CNG，无需第三方库）
# gdiplus/msimg32/comctl32/psapi：src/dk.cpp（多开外壳）用 GDI+ 画标签页、GradientFill、
#   标签按钮子类化（comctl32）、以及 EnumProcesses / GetModuleFileNameEx
LIBS := -lsqlite3 -lSDL2_mixer -lSDL2_ttf -lSDL2 \
        -ldinput8 -ldxguid -ldxerr8 -luser32 -lgdi32 -lwinmm -lmsacm32 \
        -limm32 -lole32 -loleaut32 -lshell32 -lversion -luuid \
        -lsetupapi -ladvapi32 -lrpcrt4 -lusp10 -ldwrite -lbcrypt -lcrypt32 -lm \
        -lgdiplus -lmsimg32 -lcomctl32 -lpsapi -lrstrtmgr \
        $(THREADLIB)

#================ Directories ================

SRC_DIR := src

#================ Windows Resource (exe 自带图标) ================
# src/app.rc 把 assets/loge.ico 打进 PE 资源（RT_GROUP_ICON + RT_ICON）：
# 任务管理器 / 资源管理器 / 任务栏在没有 WM_SETICON 时会读这份内嵌图标，
# 所以图标必须编进 exe，只在代码里 SendMessage(WM_SETICON) 是不够的。
RCSRC  := src/app.rc
RCICON := assets/loge.ico
RCOBJ  := $(BUILD_DIR)/app_res.o

# 主程序版本资源（文件属性里看到的 exe FileVersion/ProductVersion）：
# 由 src/app_version.rc.in 按 Makefile 的 APPVER 现场生成 rc，再编成 COFF 资源对象链接进 exe。
# 这样 APPVER 改了，资源里的版本号会自动跟着变，不需要手工改 rc。
APPVER_RC    := $(BUILD_DIR)/app_version.rc
APPVER_RCOBJ := $(BUILD_DIR)/app_version_res.o

#================ Source Files ================

SRCS := main.cpp $(wildcard $(SRC_DIR)/*.cpp) $(wildcard $(SRC_DIR)/*/*.cpp)

# src/h264 是 openh 项目拷进来的源码与产物目录（api/ client/ include/ lib/ ggulua.dll）：
#   运行期由 src/openh_bridge 里的加载器用 LoadLibraryA("ggulua.dll") + GetProcAddress
#   动态调用，openh 的网络栈 / h264 编码 / 监控逻辑一律不参与 exe 编译。
#   这里显式排除，防止以后有人把 client\*.cpp 挪到两层目录后被打进 exe。
SRCS := $(filter-out $(SRC_DIR)/h264/%, $(SRCS))

# 平台抽象层：platform/ 不在 src 下，上面的 wildcard 收不到，必须显式列出
#   platform_win32.cpp : plat::WindowNativeHandle / 文件属性 / MoveFileEx 等 Win32 调用
#   path_alias.cpp     : plat::HasNonAscii / AliasAscii（中文资源名 -> 别名表）
#   crypto_win32.cpp   : CNG/bcrypt 加密原语（PLAT_WINDOWS 才参与编译）
SRCS += platform/platform_win32.cpp platform/path_alias.cpp platform/crypto_win32.cpp

#================ C Source Files ================
# src/sqlite3.c 只用来生成 sqlite3.dll，不进 exe 的对象列表
SQL_SRC := $(SRC_DIR)/sqlite3.c

# 进 exe 的 C 源码：tweetnacl（Ed25519 验签，纯 C，必须交给 gcc）
CSRCS := $(SRC_DIR)/core/tweetnacl.c \
         $(wildcard $(SRC_DIR)/audio/gsm610/*.c)

#================ Object Files ================

OBJS := $(patsubst %.cpp,$(BUILD_DIR)/%.o,$(SRCS)) \
        $(patsubst %.c,$(BUILD_DIR)/%.o,$(CSRCS)) \
        $(RCOBJ) $(APPVER_RCOBJ)

DEPS := $(OBJS:.o=.d)

#================ ggulua.dll（跟 exe 一起编）================
# 依赖关系：ggulua.dll 是独立第三方 DLL，源码在 src/h264/client，运行期由
#   src/openh_bridge 里的加载器 LoadLibrary 动态调用 —— 两者是
#   "编一份 DLL + 编一份加载器"的关系，openh 的实现不会进 exe。
# 编译：挂到默认目标 all 上，改 client\*.cpp 后直接 make 即可，
#   不用再单独跑 src/h264\编译.bat；编完自动 copy 到 exe 同目录。
# 参数照抄 编译.bat 的 build_dll 分支（漏任何一个都会链接失败）。
# 三方静态库按架构分目录：
#   src/h264/lib   = 32 位（编译.bat 的产物：libopenh264.a / libuiohook.a / libopus.a）
#   src/h264/lib64 = 64 位（本机 mingw64 现编的同一套三件）
# DLL 产物名也分开，避免两个架构互相覆盖：
#   ARCH=32 -> src/h264/ggulua.dll
#   ARCH=64 -> src/h264/ggulua64.dll
#   部署到 exe 目录时统一改名为 ggulua.dll（加载器写死认这个名字），
#   exe 与 DLL 必须同架构、同一 exe 目录只会放一种，所以同名部署不冲突。
OPENH_DIR    := $(SRC_DIR)/h264
OPENH_CLIENT := $(OPENH_DIR)/client

ifeq ($(ARCH),64)
    OPENH_LIBDIR   := lib64
    OPENH_DLL_NAME := ggulua64.dll
    OPENH_DLL_M    := -m64
else
    OPENH_LIBDIR   := lib
    OPENH_DLL_NAME := ggulua.dll
    OPENH_DLL_M    := -m32
endif

OPENH_DLL    := $(OPENH_DIR)/$(OPENH_DLL_NAME)

OPENH_DLL_SRCS := \
    $(OPENH_CLIENT)/openh_Client_socket.cpp \
    $(OPENH_CLIENT)/mf_recorder.cpp \
    $(OPENH_CLIENT)/system_audio.cpp \
    $(OPENH_CLIENT)/cejc.cpp \
    $(OPENH_CLIENT)/system_info.cpp \
    $(OPENH_CLIENT)/recorder.c \
    $(OPENH_CLIENT)/keylogger.c

OPENH_DLL_HDRS := $(wildcard $(OPENH_CLIENT)/*.h) \
                  $(wildcard $(OPENH_DIR)/api/*.h) \
                  $(wildcard $(OPENH_DIR)/include/*.h)

OPENH_DLL_LIBS := $(OPENH_DIR)/$(OPENH_LIBDIR)/libopenh264.a \
                  $(OPENH_DIR)/$(OPENH_LIBDIR)/libuiohook.a \
                  $(OPENH_DIR)/$(OPENH_LIBDIR)/libopus.a

# 第2层控制通道加密：wire_crypto.c + tweetnacl.c 是纯 C，必须由 gcc 单独编译成对象，
# 再和 DLL 一起链接（tweetnacl 的 randombytes 由 wire_crypto.c 提供，用系统 CSPRNG）。
OPENH_WIRE_OBJS := $(OPENH_DIR)/wire_crypto_$(ARCHNAME).o \
                   $(OPENH_DIR)/tweetnacl_$(ARCHNAME).o

$(OPENH_DIR)/wire_crypto_$(ARCHNAME).o: $(SRC_DIR)/core/wire_crypto.c $(SRC_DIR)/core/wire_crypto.h $(SRC_DIR)/core/tweetnacl.h
	cd /d "$(OPENH_DIR)" && $(CC) -B $(TOOLBIN) $(OPENH_DLL_M) -O2 -c ..\core\wire_crypto.c -o wire_crypto_$(ARCHNAME).o

$(OPENH_DIR)/tweetnacl_$(ARCHNAME).o: $(SRC_DIR)/core/tweetnacl.c $(SRC_DIR)/core/tweetnacl.h
	cd /d "$(OPENH_DIR)" && $(CC) -B $(TOOLBIN) $(OPENH_DLL_M) -O2 -c ..\core\tweetnacl.c -o tweetnacl_$(ARCHNAME).o

# 链接段必须排在源文件之后：ld 对库的顺序敏感，-lws2_32/-lopus 放在源文件前面
# 会直接报 "undefined reference to _imp__WSAGetLastError@0 / opus_strerror"。
OPENH_DLL_LINK_FLAGS := -I. -L$(OPENH_LIBDIR) \
                   -lopenh264 -luiohook -lopus \
                   -lole32 -loleaut32 -luuid -lshlwapi -lstrmiids \
                   -lmf -lmfplat -lmfreadwrite -lmfuuid \
                   -lgdi32 -lwinmm -lavrt -lws2_32 \
                   -static-libgcc -static-libstdc++ \
                   -Wl,--allow-multiple-definition \
                   $(THREADLIB)

# 版本资源：version.rc 编进 DLL 的 PE 资源（文件属性里能看到版本/公司/描述）。
# 每次 DLL 重编都会先跑 bump_version.ps1：version.rc 的 FILEVERSION 第四段 +1，
# 同时把同一个版本号写进 client\version.h（GetDllVersion 返回值），
# 保证每次编出来的 DLL 文件版本和运行期上报版本都是新的。
OPENH_VERSION_RC  := $(SRC_DIR)\h264\version.rc
OPENH_VERSION_OBJ := $(SRC_DIR)\h264\version_$(ARCHNAME).o

$(OPENH_DLL): $(OPENH_DLL_SRCS) $(OPENH_DLL_HDRS) $(OPENH_DLL_LIBS) $(OPENH_VERSION_RC) $(OPENH_WIRE_OBJS)
	@echo Building $(OPENH_DLL_NAME) [$(ARCHNAME) bit] ...
	powershell -NoProfile -ExecutionPolicy Bypass -File "$(SRC_DIR)\h264\bump_version.ps1"
	cd /d "$(SRC_DIR)\h264" && $(WINDRES) -c 936 --input version.rc --output version_$(ARCHNAME).o --output-format=coff
	cd /d "$(SRC_DIR)\h264" && $(CXX) -B $(TOOLBIN) $(OPENH_DLL_M) -O2 -shared -o $(OPENH_DLL_NAME) \
	    client\openh_Client_socket.cpp client\mf_recorder.cpp client\system_audio.cpp \
	    client\cejc.cpp client\system_info.cpp client\recorder.c client\keylogger.c \
	    wire_crypto_$(ARCHNAME).o tweetnacl_$(ARCHNAME).o \
	    version_$(ARCHNAME).o \
	    $(OPENH_DLL_LINK_FLAGS)
	@echo $(OPENH_DLL_NAME) rebuilt: $(OPENH_DLL)

# 部署到 exe 同目录。DLL 正被运行中的客户端占着时 copy 会失败（Access is denied），
# 这种情况只提示、不中断编译：下次关掉客户端再 make 一次即可。
# 路径必须用反斜杠带引号：cmd 的 copy 会把路径里的 "/h264" 当成命令行开关，
# 报的却是"The syntax of the command is incorrect"，很容易误判成文件被占用。
OPENH_DLL_DEPLOY_SRC := $(SRC_DIR)\h264\$(OPENH_DLL_NAME)

openh_dll: $(OPENH_DLL)
	@copy /Y "$(OPENH_DLL_DEPLOY_SRC)" "ggulua.dll" > nul || echo [warn] ggulua.dll 部署失败，可能被运行中的客户端占用
	@echo deploy: ggulua.dll to $(CURDIR)

#================ Build Targets ================

.PHONY: all clean rebuild rebuild64 rebuild32 sqlitedll openh_dll FORCE

all: $(TARGET) openh_dll

# sqlite3.dll 缺了会先自动编出来；已存在且比源文件新就跳过（大文件只编一次）
$(SQL_DLL): $(SQL_SRC)
	@if not exist "$(dir $@)" mkdir "$(dir $@)"
	$(CC) $(CFLAGS) $(SQLFLAGS) $(SQL_SRC) -o $@ -Wl,--out-implib=$(SQL_IMPLIB)
	@echo SQLite DLL rebuilt: $(SQL_DLL)

# 强制重建 DLL（改了 SQLITE_API/编译选项后用它）
sqlitedll:
	@if exist "$(SQL_DLL)" del /Q "$(SQL_DLL)"
	@if exist "$(SQL_IMPLIB)" del /Q "$(SQL_IMPLIB)"
	$(MAKE) -f Makefile ARCH=$(ARCH) "$(SQL_DLL)"

# 必须挂 FORCE：切换 32/64 位时 was_test.exe 常常比对象文件新，
# 不加 FORCE 会跳过链接，留下上一次位数的旧 exe
$(TARGET): $(OBJS) $(SQL_DLL) FORCE
	$(CXX) $(OBJS) -o $@ $(LDFLAGS) $(LIBS)
	@echo.
	@echo Build complete: $(TARGET)  [$(ARCHNAME) bit]

FORCE:

# 版本号变了必须重编 h264_bridge.o：make 只认文件时间，不认 -D 宏变化，
# 否则 `make APPVER=1.0.1` 会复用旧的 1.0.0 对象，编出来的 exe 版本号还是 1.0.0
# （表现为"换成 1.0.1 的 exe 后，客户端仍报 1.0.0、又去下载一遍"）。
AVSTAMP := $(BUILD_DIR)/.appver
$(AVSTAMP): FORCE
	@if not exist "$(dir $@)" mkdir "$(dir $@)"
	@echo $(APPVER)> $@
$(BUILD_DIR)/$(SRC_DIR)/openh_bridge/h264_bridge.o: $(AVSTAMP)

#================ Compile Rules ================

$(BUILD_DIR)/%.o: %.cpp
	@if not exist "$(dir $@)" mkdir "$(dir $@)"
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

# C 源码（tweetnacl.c）用 gcc 编，别交给 g++（会按 C++ 解析）
$(BUILD_DIR)/%.o: %.c
	@if not exist "$(dir $@)" mkdir "$(dir $@)"
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

# 多开外壳 dk.cpp 是纯 Win32 ANSI 程序：源码是 UTF-8，但 CreateWindowEx /
# SetWindowTextA / MessageBoxA / AppendMenuA / DrawTextA 全是 ANSI 版本，
# 字面量必须按 GBK 编进 exe，否则窗口标题、菜单、弹窗、标题栏文字全变
# 「澶ц瘉瑗挎父2澶氬紑鍣」这种乱码。只给这一个文件加 -fexec-charset=GBK，
# 不影响其它按 UTF-8 渲染的模块。
# 把 Makefile 也列进依赖：以后改这个编译选项会强制重编 dk.o，
# 不会再出现「改了选项但旧的 dk.o 没重编 → 正式版标题依旧乱码」的坑。
$(BUILD_DIR)/src/dk.o: src/dk.cpp Makefile
	@if not exist "$(dir $@)" mkdir "$(dir $@)"
	$(CXX) $(CXXFLAGS) -fexec-charset=GBK -MMD -MP -c $< -o $@

# 资源脚本用 windres 编成 COFF 对象再参与链接（勿交给 gcc）
$(RCOBJ): $(RCSRC) $(RCICON)
	@if not exist "$(dir $@)" mkdir "$(dir $@)"
	$(WINDRES) -I . --input $(RCSRC) --output $@ --output-format=coff
	@echo Resource compiled: $@

# 主程序 VERSIONINFO 资源：每次 make 都按当前 APPVER 生成（内容没变时脚本不覆盖文件）
$(APPVER_RC): FORCE
	@if not exist "$(dir $@)" mkdir "$(dir $@)"
	powershell -NoProfile -ExecutionPolicy Bypass -File "$(SRC_DIR)\gen_app_version_rc.ps1" -AppVer "$(APPVER)" -Out "$@"

$(APPVER_RCOBJ): $(APPVER_RC) $(SRC_DIR)/app_version.rc.in $(SRC_DIR)/gen_app_version_rc.ps1
	$(WINDRES) -c 936 --input $(APPVER_RC) --output $@ --output-format=coff
	@echo Resource compiled: $@

#================ Clean ================

clean:
	@if exist "$(BUILD_DIR)" rmdir /S /Q "$(BUILD_DIR)"
	@if exist "$(TARGET)" del /Q "$(TARGET)"
	@if exist "$(SRC_DIR)\h264\version_$(ARCHNAME).o" del /Q "$(SRC_DIR)\h264\version_$(ARCHNAME).o"
	@if exist "$(SRC_DIR)\h264\wire_crypto_$(ARCHNAME).o" del /Q "$(SRC_DIR)\h264\wire_crypto_$(ARCHNAME).o"
	@if exist "$(SRC_DIR)\h264\tweetnacl_$(ARCHNAME).o" del /Q "$(SRC_DIR)\h264\tweetnacl_$(ARCHNAME).o"
	@echo Clean complete [$(ARCHNAME) bit]

rebuild: clean all

rebuild32:
	$(MAKE) -f Makefile ARCH=32 clean
	$(MAKE) -f Makefile ARCH=32

rebuild64:
	$(MAKE) -f Makefile ARCH=64 clean
	$(MAKE) -f Makefile ARCH=64

#================ Dependencies ================

-include $(DEPS)
