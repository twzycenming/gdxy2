@echo off
chcp 936 >nul 2>nul
setlocal
cd /d "%~dp0"

rem ============================================================
rem  编译正式版.bat  ——  发出去给别人玩的版本
rem    * 产物：was_test_rel.exe（build_rel 目录，32 位）
rem    * 没有控制台黑框（链接成 Windows GUI 子系统）
rem    * 不生成 debug.txt / debug.txt.raw / scene_ani_cal.log /
rem      dk_tabs.log
rem    * 双击就行；想编 64 位：命令行执行  编译正式版.bat 64
rem    * 发给别人前：把 was_test_rel.exe 改名成 was_test.exe
rem      （多开外壳是按 was_test.exe 这个名字起子进程的）
rem ============================================================

if /i "%~1"=="64" goto ARCH64

set "ARCH=32"
set "TC=D:\msys64\mingw32\bin"
set "DLLSRC=libs"
set "MAKEARG=RELEASE=1"
goto BUILD

:ARCH64
set "ARCH=64"
set "TC=D:\msys64\mingw64\bin"
set "DLLSRC=libs64"
set "MAKEARG=ARCH=64 RELEASE=1"

:BUILD
if not exist "%TC%\mingw32-make.exe" (
    echo [错误] 找不到 %TC%\mingw32-make.exe
    echo        请确认 MSYS2 装在 D:\msys64
    pause
    exit /b 1
)

echo [1/3] 编译正式版 %ARCH% 位（无控制台、不写日志）...
set "PATH=%TC%;%PATH%"
"%TC%\mingw32-make.exe" %MAKEARG%
if errorlevel 1 goto FAIL

echo.
echo [2/3] 检查 was_test_rel.exe ...
"%TC%\objdump.exe" -f was_test_rel.exe | findstr /i "pei-i386 pei-x86-64" >nul
if errorlevel 1 (
    echo [错误] was_test_rel.exe 没有生成
    goto FAIL
)

echo.
echo [3/3] 复制同位数 DLL 到本目录 ...
copy /Y "%DLLSRC%\SDL2.dll"       "SDL2.dll"       >nul
copy /Y "%DLLSRC%\SDL2_ttf.dll"   "SDL2_ttf.dll"   >nul
copy /Y "%DLLSRC%\SDL2_mixer.dll" "SDL2_mixer.dll" >nul
copy /Y "%DLLSRC%\sqlite3.dll"    "sqlite3.dll"    >nul
if exist "libwinpthread-1.dll" del /Q "libwinpthread-1.dll"

echo.
echo ================================================================
echo   正式版编译成功：was_test_rel.exe  [%ARCH% 位]
echo   无控制台窗口，不生成 debug.txt / scene_ani_cal.log / dk_tabs.log
echo.
echo   发包时把 was_test_rel.exe 改名成 was_test.exe 即可
echo ================================================================
pause
exit /b 0

:FAIL
echo.
echo ================================================================
echo   编译失败，请看上面的报错信息
echo ================================================================
pause
exit /b 1