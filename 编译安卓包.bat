@echo off
chcp 936 >nul 2>nul
setlocal
cd /d "%~dp0"

rem ============================================================
rem  编译安卓包.bat  --  一键出 APK（Windows 上交叉编译，产物在 build_android\out）
rem
rem  用法：
rem    编译安卓包.bat                        交互菜单
rem    编译安卓包.bat full all               完整包，三 ABI
rem    编译安卓包.bat lean arm64 install     快测包，只编 arm64，装到设备并启动
rem
rem  两条铁律：
rem    1) 本文件必须存成 GBK/ANSI + chcp 936。存成 UTF-8 会被 cmd 的字节偏移切碎。
rem    2) 绝对不要在编译进行中改这个文件！cmd 是按字节偏移边读边跑，
rem       文件被改写后偏移错位会跳到随机行乱执行（曾经因此把根目录文件删光）。
rem ============================================================

set "ROOT=%~dp0"
if "%ROOT:~-1%"=="\" set "ROOT=%ROOT:~0,-1%"

rem ============================================================
rem  路径：换电脑不用改本文件，改 build_android\tools.cfg 即可
rem    跟工程走的（自动）: SHELL / STAGE / OUT / LOGDIR
rem    工程自带的（自动）: build_android\toolchain（jdk+apktool+apksigner+zipalign+keystore）
rem                        build_android\ndkproj （SDL2/SDL2_ttf/SDL2_mixer 源码壳）
rem    只属于本机的      : NDK（2.2GB）
rem  下面这些是「本机默认值」，tools.cfg 里的同名项会覆盖它；
rem  路径失效时还会自动去常见位置找一遍。
rem ============================================================
set "TOOLDIR=D:\Android\toolchain\android"
set "NDK=D:\Android\ndk\android-ndk-r27c"
set "NDK_PROJ=D:\Android\src\sdl2-ndk"
set "SEVENZ=C:\Program Files\7-Zip\7z.exe"
set "ADB=D:\Android\platform-tools\adb.exe"
set "JAVA="
set "APKTOOL="
set "SIGNER="
set "ZIPALIGN="
set "KEYSTORE="

set "SHELL=%ROOT%\build_android\shell_smali"
set "STAGE=%ROOT%\build_android\stage"
set "OUT=%ROOT%\build_android\out"
set "LOGDIR=%ROOT%\build_android\logs"
set "LOG=%LOGDIR%\build_last.log"
set "PKG=com.GGELUA.game"
set "ACT=com.GGELUA.game/com.GGELUA.game.GGEActivity"

call :setup_paths

set "MODE=%~1"
set "ABISEL=%~2"
set "DOINSTALL=%~3"

rem ==================== 选包型 ====================
if /i "%MODE%"=="lean" goto have_mode
if /i "%MODE%"=="full" goto have_mode
:menu_mode
echo.
echo ============================================================
echo   gdxy2 安卓出包
echo ============================================================
echo   1  快测包 lean   只换 .so，约 14MB，秒装秒测
echo                     （设备上必须已装过完整包，素材直接用已解压那份）
echo   2  完整包 full   带 assets\data，约 1.5GB，首次装机用
echo.
set "CH="
set /p "CH=请选择 [1/2]: "
if "%CH%"=="1" set "MODE=lean"
if "%CH%"=="2" set "MODE=full"
if /i "%MODE%"=="lean" goto have_mode
if /i "%MODE%"=="full" goto have_mode
echo   输入无效，重来
goto menu_mode

:have_mode
rem ==================== 选 ABI ====================
if /i "%ABISEL%"=="all" goto have_abi
if /i "%ABISEL%"=="arm64" goto have_abi
if /i "%ABISEL%"=="v7a" goto have_abi
if /i "%ABISEL%"=="x86" goto have_abi
:menu_abi
echo.
echo   要编哪些 ABI？
echo     1  全部  arm64-v8a + armeabi-v7a + x86   真机+模拟器通吃，多约 20MB
echo     2  只 arm64-v8a       64 位真机（现在的手机基本都是）
echo     3  只 armeabi-v7a     老 32 位真机
echo     4  只 x86             跑 x86 系统镜像的模拟器
echo.
set "CH="
set /p "CH=请选择 [1]: "
if "%CH%"=="" set "CH=1"
if "%CH%"=="1" set "ABISEL=all"
if "%CH%"=="2" set "ABISEL=arm64"
if "%CH%"=="3" set "ABISEL=v7a"
if "%CH%"=="4" set "ABISEL=x86"
if /i "%ABISEL%"=="all" goto have_abi
if /i "%ABISEL%"=="arm64" goto have_abi
if /i "%ABISEL%"=="v7a" goto have_abi
if /i "%ABISEL%"=="x86" goto have_abi
echo   输入无效，重来
goto menu_abi

:have_abi
if /i "%ABISEL%"=="all"   set "ABILIST=arm64-v8a armeabi-v7a x86"
if /i "%ABISEL%"=="arm64" set "ABILIST=arm64-v8a"
if /i "%ABISEL%"=="v7a"   set "ABILIST=armeabi-v7a"
if /i "%ABISEL%"=="x86"   set "ABILIST=x86"

if /i "%MODE%"=="full" goto sel_full
set "RAPK=%OUT%\r_lean.apk"
set "AAPK=%OUT%\a_lean.apk"
set "FINAL=%OUT%\gdxy2_lean.apk"
goto sel_done
:sel_full
set "RAPK=%OUT%\r.apk"
set "AAPK=%OUT%\a.apk"
set "FINAL=%OUT%\gdxy2_full.apk"
:sel_done

rem ==================== 环境自检 ====================
set "MISS="
if not exist "%NDK%\ndk-build.cmd"             set "MISS=%MISS% NDK"
if not exist "%JAVA%"                          set "MISS=%MISS% Java"
if not exist "%APKTOOL%"                       set "MISS=%MISS% apktool.jar"
if not exist "%SIGNER%"                        set "MISS=%MISS% apksigner.jar"
if not exist "%ZIPALIGN%"                      set "MISS=%MISS% zipalign.exe"
if not exist "%KEYSTORE%"                      set "MISS=%MISS% debug.keystore"
if not exist "%SEVENZ%"                        set "MISS=%MISS% 7z.exe"
if not exist "%SHELL%"                         set "MISS=%MISS% shell_smali"
if not exist "%NDK_PROJ%\jni\game\Android.mk"  set "MISS=%MISS% ndk工程"
if not exist "%NDK_PROJ%\jni\gdxy2\main.cpp"   set "MISS=%MISS% 联接jni_gdxy2"
if defined MISS goto no_dep
if not exist "%LOGDIR%" mkdir "%LOGDIR%"
if not exist "%OUT%" mkdir "%OUT%"

if /i not "%MODE%"=="full" goto stage_ok
if not exist "%STAGE%\assets\data" goto no_stage
if not exist "%STAGE%\assets\_alias_map.csv" goto no_stage
:stage_ok

set "T_START=%time%"
> "%LOG%" echo ================ gdxy2 安卓出包 %date% %time% ================
>> "%LOG%" echo 模式=%MODE%  ABI=%ABILIST%

echo.
echo ============================================================
echo   模式   = %MODE%      ABI = %ABILIST%
echo   工具链 = %TOOLDIR%
echo   NDK    = %NDK%
echo   日志 = %LOG%
echo ============================================================

rem ==================== 1/4 编库 ====================
echo.
echo ---------- [1/4] 编译 libmain.so ----------
pushd "%NDK_PROJ%"
set "NDK_MODULE_PATH=%NDK_PROJ%"
set /a BI=0
set "BUILDFAIL="
for %%A in (%ABILIST%) do call :build_abi %%A
popd
if defined BUILDFAIL goto fail_build
>> "%LOG%" echo [OK] ndk-build 完成

rem ==================== 2/4 拷 so ====================
echo.
echo ---------- [2/4] 拷贝 .so 进外壳 ----------
for %%A in (%ABILIST%) do call :copy_one %%A
if errorlevel 1 goto fail_copy

rem ==================== 3/4 apktool ====================
echo.
echo ---------- [3/4] apktool 重打包 ----------
call :bigdel "%RAPK%"
pushd "%ROOT%\build_android"
"%JAVA%" -jar "%APKTOOL%" b shell_smali --force-all -o "%RAPK%"
set "RC=%errorlevel%"
popd
if not "%RC%"=="0" goto fail_pkg
>> "%LOG%" echo [OK] apktool

if /i not "%MODE%"=="full" goto pkg_sign

rem ==================== 3.5/4 追加素材 ====================
echo.
echo ---------- [3.5/4] 追加素材 assets\data  -mx=7  ----------
echo    约 1.5GB / 5~10 分钟，7z 会自己刷百分比，出现数字在动就是没卡
pushd "%STAGE%"
"%SEVENZ%" a -tzip -mx=7 "%RAPK%" "assets\data" -r
set "RC=%errorlevel%"
rem  assets 根下的散文件（UI 花边 20029D76.was 这类）不在 data 树里，单独塞进去
if not "%RC%"=="0" goto pkg_after_7z
if exist "assets\*.was" call :add_root_was
:pkg_after_7z
popd
if not "%RC%"=="0" goto fail_pkg
>> "%LOG%" echo [OK] 7z 追加素材

rem ==================== 4/4 对齐 + 签名 ====================
:pkg_sign
echo.
echo ---------- [4/4] 对齐 + 签名 ----------
call :bigdel "%AAPK%"
call :bigdel "%FINAL%"
"%ZIPALIGN%" -p -f 4 "%RAPK%" "%AAPK%"
if errorlevel 1 goto fail_pkg
call :bigdel "%RAPK%"
"%JAVA%" -jar "%SIGNER%" sign --min-sdk-version 25 --ks "%KEYSTORE%" --ks-pass pass:android --ks-key-alias androiddebugkey --key-pass pass:android --out "%FINAL%" "%AAPK%"
if errorlevel 1 goto fail_pkg
call :bigdel "%AAPK%"

echo.
for %%F in ("%FINAL%") do echo [OK] 出包完成: %%~fF  (%%~zF 字节)
>> "%LOG%" echo [OK] 出包完成 %FINAL%
if /i not "%MODE%"=="full" echo      快测包不含素材，设备上必须已装过完整包

if /i not "%DOINSTALL%"=="install" goto done
echo.
echo ---------- 装到设备并启动 ----------
"%ADB%" devices
"%ADB%" install -r -t "%FINAL%"
if errorlevel 1 goto fail_inst
"%ADB%" shell am force-stop %PKG%
"%ADB%" shell am start -n %ACT%
echo [OK] 已启动

goto done

rem ==================== 子程序 ====================
:build_abi
set /a BI+=1
echo.
echo   -- 编译 %1（第 %BI% 个 ABI）--
rem  so 时间戳是判定成败的依据：ndk-build 收尾偶尔报 "make: write error: stdout"
rem  （控制台句柄问题），退出码变 1，但 .so 已经刷新 = 实际编出来了。
set "SOF=%NDK_PROJ%\libs\%1\libmain.so"
set "OLDTS=-"
for %%F in ("%SOF%") do set "OLDTS=%%~tF"
set "NDKLOG=%LOGDIR%\ndk_%1.log"
call :now T0
if "%NDK_VERBOSE%"=="1" (
    call "%NDK%\ndk-build.cmd" APP_ABI=%1 -j8
) else (
    call "%NDK%\ndk-build.cmd" APP_ABI=%1 -j8 > "%NDKLOG%" 2>&1
)
set "RC=%errorlevel%"
call :now T1
set /a DT=T1-T0
set "NEWTS=-"
for %%F in ("%SOF%") do set "NEWTS=%%~tF"
if "%RC%"=="0" goto abi_ok
if not "%NEWTS%"=="%OLDTS%" (
    echo   [OK] %1 耗时 %DT% 秒  ^(ndk-build 退出码 %RC%，但 so 已刷新，按成功处理^)
    >> "%LOG%" echo [OK] %1 编译（退出码 %RC%，so 已刷新）
    exit /b 0
)
echo   [X] %1 编译失败 errorlevel=%RC%
echo   ---- %NDKLOG% 末尾 40 行 ----
powershell -NoProfile -Command "Get-Content -LiteralPath '%NDKLOG%' -Tail 40"
>> "%LOG%" echo [X] %1 编译失败
set "BUILDFAIL=1"
exit /b 1
:abi_ok
echo   [OK] %1 耗时 %DT% 秒
>> "%LOG%" echo [OK] %1 编译
exit /b 0

:copy_one
if not exist "%NDK_PROJ%\libs\%~1\libmain.so" (
    echo   [X] 缺少 %~1\libmain.so
    exit /b 1
)
if not exist "%SHELL%\lib\%~1" mkdir "%SHELL%\lib\%~1"
copy /y "%NDK_PROJ%\libs\%~1\libmain.so" "%SHELL%\lib\%~1\libmain.so" >nul
echo   [OK] %~1\libmain.so
exit /b 0

:now
set "T=%time: =0%"
for /f "tokens=1-3 delims=:." %%a in ("%T%") do set /a %1=(1%%a-100)*3600+(1%%b-100)*60+(1%%c-100)
exit /b 0

:bigdel
rem  本机普通删除会进回收站、盘不掉，所以先截断成 0 字节再删
if "%~1"=="" exit /b 0
if not exist "%~1" exit /b 0
type nul > "%~1" 2>nul
del /q "%~1" 2>nul
exit /b 0

rem ==================== 出错 ====================
:no_ndk
echo [X] 找不到 %NDK%\ndk-build.cmd
goto done_fail
:no_tool
echo [X] 出包工具缺失，检查 build_android\tools.cfg 里的 TOOLDIR 和 SEVENZ
goto done_fail
:no_shell
echo [X] 找不到 %SHELL%
goto done_fail
:no_link
echo [X] 找不到 %NDK_PROJ%\jni\gdxy2（指向本工程的目录联接）
echo     修复：mklink /J "%NDK_PROJ%\jni\gdxy2" "%ROOT%"
goto done_fail
:no_stage
echo [X] 完整包需要 build_android\stage\assets\data 和 assets\_alias_map.csv
echo     生成别名表：powershell -File tools\pack_assets_ascii.ps1
goto done_fail
:fail_build
echo.
echo [X] ndk-build 失败，详情见 build_android\logs\ndk_<abi>.log
goto done_fail
:fail_copy
echo.
echo [X] 拷贝 .so 失败
goto done_fail
:fail_pkg
echo.
echo [X] 打包/对齐/签名失败，看上面的报错
goto done_fail
:fail_inst
echo.
echo [X] 安装失败：设备没连上，或与已装版本签名冲突（多设备时先 adb -s 指定序列号）
goto done_fail

:done
call :now T1
call :now T0
echo.
echo ============================================================
echo   全部完成   日志: %LOG%
echo ============================================================
if not "%NOPAUSE%"=="1" pause
exit /b 0

:done_fail
echo.
echo ============================================================
echo   失败   日志: %LOG%
echo ============================================================
if not "%NOPAUSE%"=="1" pause
exit /b 1
rem ==================== 路径装配 ====================
:setup_paths
set "CFGFILE=%ROOT%\build_android\tools.cfg"
if not exist "%CFGFILE%" goto sp_tool
for /f "usebackq eol=# tokens=1,* delims==" %%K in ("%CFGFILE%") do call :cfg_set "%%~K" "%%~L"
:sp_tool
if not exist "%TOOLDIR%\apktool.jar" if exist "%ROOT%\build_android\toolchain\apktool.jar" set "TOOLDIR=%ROOT%\build_android\toolchain"
rem  java 位置两种叫法：工程自带 toolchain 是 jdk\，GGELUA2 工具包是 OpenJDK\
if not defined JAVA if exist "%TOOLDIR%\jdk\bin\java.exe"     set "JAVA=%TOOLDIR%\jdk\bin\java.exe"
if not defined JAVA if exist "%TOOLDIR%\OpenJDK\bin\java.exe" set "JAVA=%TOOLDIR%\OpenJDK\bin\java.exe"
if not defined JAVA set "JAVA=%TOOLDIR%\jdk\bin\java.exe"
if not defined APKTOOL  set "APKTOOL=%TOOLDIR%\apktool.jar"
if not defined SIGNER   set "SIGNER=%TOOLDIR%\apksigner.jar"
if not defined ZIPALIGN set "ZIPALIGN=%TOOLDIR%\zipalign.exe"
if not defined KEYSTORE set "KEYSTORE=%TOOLDIR%\debug.keystore"
call :probe_ndk
call :probe_tools
if exist "%NDK_PROJ%\jni\game\Android.mk" goto sp_link
if exist "%ROOT%\build_android\ndkproj\jni\game\Android.mk" (
    set "NDK_PROJ=%ROOT%\build_android\ndkproj"
    echo   [自动] NDK 工程改用工程自带 build_android\ndkproj
)
:sp_link
if exist "%NDK_PROJ%\jni\gdxy2\main.cpp" exit /b 0
if exist "%NDK_PROJ%\jni\gdxy2" rmdir "%NDK_PROJ%\jni\gdxy2" 2>nul
if not exist "%NDK_PROJ%\jni" exit /b 0
mklink /J "%NDK_PROJ%\jni\gdxy2" "%ROOT%" >nul 2>nul
if exist "%NDK_PROJ%\jni\gdxy2\main.cpp" echo   [自动] 重建目录联接 %NDK_PROJ%\jni\gdxy2
exit /b 0

:cfg_set
set "K=%~1"
set "V=%~2"
if not defined K exit /b 0
for /f "tokens=* delims= " %%A in ("%K%") do set "K=%%A"
for /f "tokens=* delims= " %%A in ("%V%") do set "V=%%A"
if "%V%"=="" exit /b 0
if /i "%K%"=="TOOLDIR"  set "TOOLDIR=%V%"
if /i "%K%"=="NDK"      set "NDK=%V%"
if /i "%K%"=="NDK_PROJ" set "NDK_PROJ=%V%"
if /i "%K%"=="SEVENZ"   set "SEVENZ=%V%"
if /i "%K%"=="ADB"      set "ADB=%V%"
if /i "%K%"=="JAVA"     set "JAVA=%V%"
if /i "%K%"=="APKTOOL"  set "APKTOOL=%V%"
if /i "%K%"=="SIGNER"   set "SIGNER=%V%"
if /i "%K%"=="ZIPALIGN" set "ZIPALIGN=%V%"
if /i "%K%"=="KEYSTORE" set "KEYSTORE=%V%"
exit /b 0

:probe_ndk
if exist "%NDK%\ndk-build.cmd" exit /b 0
if defined ANDROID_NDK_HOME if exist "%ANDROID_NDK_HOME%\ndk-build.cmd" set "NDK=%ANDROID_NDK_HOME%"
if exist "%NDK%\ndk-build.cmd" exit /b 0
if defined ANDROID_NDK_ROOT if exist "%ANDROID_NDK_ROOT%\ndk-build.cmd" set "NDK=%ANDROID_NDK_ROOT%"
if exist "%NDK%\ndk-build.cmd" exit /b 0
for %%B in ("%LOCALAPPDATA%\Android\Sdk\ndk" "D:\Android\ndk" "C:\Android\ndk" "D:\Android\Sdk\ndk" "%ProgramFiles%\Android\ndk") do (
    if exist "%%~B" for /d %%D in ("%%~B\*") do if exist "%%~D\ndk-build.cmd" set "NDK=%%~D"
)
exit /b 0

:probe_tools
set "ADB2="
if not exist "%ADB%" if exist "%LOCALAPPDATA%\Android\Sdk\platform-tools\adb.exe" set "ADB=%LOCALAPPDATA%\Android\Sdk\platform-tools\adb.exe"
if not exist "%ADB%" if defined ANDROID_HOME if exist "%ANDROID_HOME%\platform-tools\adb.exe" set "ADB=%ANDROID_HOME%\platform-tools\adb.exe"
if not exist "%ADB%" for /f "delims=" %%P in ('where adb 2^>nul') do if not defined ADB2 set "ADB2=%%P"
if not exist "%ADB%" if defined ADB2 set "ADB=%ADB2%"
if not exist "%SEVENZ%" if exist "%ProgramFiles%\7-Zip\7z.exe" set "SEVENZ=%ProgramFiles%\7-Zip\7z.exe"
if not exist "%SEVENZ%" if exist "%ProgramFiles(x86)%\7-Zip\7z.exe" set "SEVENZ=%ProgramFiles(x86)%\7-Zip\7z.exe"
set "JAVA2="
if not exist "%JAVA%" for /f "delims=" %%P in ('where java 2^>nul') do if not defined JAVA2 set "JAVA2=%%P"
if not exist "%JAVA%" if defined JAVA2 set "JAVA=%JAVA2%"
exit /b 0

rem ==================== 依赖缺失 ====================
:no_dep
echo.
echo [X] 缺少依赖:%MISS%
echo.
echo     当前解析到的路径：
echo       NDK      = %NDK%
echo       NDK_PROJ = %NDK_PROJ%
echo       TOOLDIR  = %TOOLDIR%
echo       7-Zip    = %SEVENZ%
echo       adb      = %ADB%
echo       Java     = %JAVA%
echo.
echo     修复：编辑 %ROOT%\build_android\tools.cfg，只改对应的那一行，不用动本 bat。
goto done_fail
:add_root_was
"%SEVENZ%" a -tzip -mx=7 "%RAPK%" "assets\*.was"
set "RC=%errorlevel%"
exit /b 0