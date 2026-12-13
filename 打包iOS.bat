@echo off
chcp 936 >nul
setlocal EnableExtensions DisableDelayedExpansion
title 打包 iOS 未签名 ipa

rem ===========================================================================
rem  打包iOS.bat -- Windows 侧给 iOS 补资源、打未签名 ipa
rem
rem  为什么要在 Windows 上跑这一步：
rem    iOS 的二进制必须在 macOS + Xcode 上编（Windows 没有 Apple 工具链）。
rem    所以流程是：
rem      1) GitHub Actions 编出 gdxy2.app（Actions 产物里的 build-ios\Release-iphoneos\gdxy2.app）
rem         解包后放进 ios\build-ios\Release-iphoneos\ 覆盖同名文件即可
rem      2) 本脚本把 assets 和 data\tables 复制进 gdxy2.app
rem      3) 打成未签名 ipa，最后用 Sideloadly 自签装真机
rem
rem  排除清单（与安卓端保持一致）：
rem    resource.npk / resource_1.npk  只有 SceneAni 图集用，缺了会自动关闭该功能
rem    scene_ani_export               大量游戏未调用的素材
rem
rem  data\tables 必须进包：地图名、地图音乐、地图 NPC、装备/物品表全在里面。
rem  这些表是全局对象，在 main() 之前就构造，只认 <包>/data/tables，
rem  漏了就会出现"地图名空白 / 进地图没音乐 / 固定 NPC 全都不见"。
rem
rem  注意：本文件是 GBK(cp936) 编码，用记事本另存时务必选 ANSI，否则中文会乱码。
rem ===========================================================================

set "ROOT=%~dp0"
if "%ROOT:~-1%"=="\" set "ROOT=%ROOT:~0,-1%"
set "IOS=%ROOT%\ios"
set "APP=%IOS%\build-ios\Release-iphoneos\gdxy2.app"
set "ASSETS=%ROOT%\assets"
set "TABLES=%ROOT%\data\tables"
set "OUT=%IOS%\gdxy2_unsigned.ipa"
set "STAGE=%IOS%\_ipa"
set "SEVENZ=C:\Program Files\7-Zip\7z.exe"

set "XFILE1=%ASSETS%\resource.npk"
set "XFILE2=%ASSETS%\resource_1.npk"
set "XDIR1=%ASSETS%\scene_ani_export"

echo ===========================================
echo   打包 iOS（未签名 ipa）
echo ===========================================
echo   .app   : %APP%
echo   assets : %ASSETS%
echo   tables : %TABLES%
echo   输出   : %OUT%
echo ===========================================
echo.

if not exist "%APP%\Info.plist" (
  echo [错误] 没找到 %APP%\Info.plist
  echo.
  echo iOS 的 .app 只能在 macOS + Xcode 上编出来，先把 GitHub Actions 的产物解包放进来：
  echo   ios\gdxy2-ios.zip  --解包--^>  build-ios\Release-iphoneos\gdxy2.app
  echo   把里面的 gdxy2、Info.plist、PkgInfo 和图标覆盖到这个目录
  echo.
  pause
  exit /b 1
)

if not exist "%SEVENZ%" (
  echo [错误] 找不到 7-Zip：%SEVENZ%
  pause
  exit /b 1
)

if not exist "%ASSETS%\" (
  echo [错误] 找不到资源目录 %ASSETS%
  pause
  exit /b 1
)

echo [1/5] 清理 .app 里的旧资源
if exist "%APP%\assets\" (
  rd /s /q "%APP%\assets"
  if exist "%APP%\assets\" (
    echo [错误] 旧 assets 删不掉，可能被资源管理器或杀毒占用，关掉后重试
    pause
    exit /b 1
  )
)

echo.
echo [2/5] 复制 assets 进 .app（约 2GB，需要几分钟）
robocopy "%ASSETS%" "%APP%\assets" /E /NFL /NDL /NJH /NJS /NP /R:1 /W:1 /XF "%XFILE1%" "%XFILE2%" /XD "%XDIR1%" >nul
if errorlevel 8 (
  echo [错误] robocopy 复制 assets 失败，退出码 %errorlevel%
  pause
  exit /b 1
)

echo.
echo [3/5] 复制 data\tables 进 .app（地图名 / 地图音乐 / 地图 NPC 靠它）
if not exist "%TABLES%\" (
  echo [错误] 找不到 %TABLES%
  echo        没有这张表，真机上会出现地图名空白、进地图无音乐、固定 NPC 不显示
  pause
  exit /b 1
)
if not exist "%APP%\data\tables\" mkdir "%APP%\data\tables" >nul 2>nul
robocopy "%TABLES%" "%APP%\data\tables" /E /NFL /NDL /NJH /NJS /NP /R:1 /W:1 >nul
if errorlevel 8 (
  echo [错误] 复制 data\tables 失败，退出码 %errorlevel%
  pause
  exit /b 1
)

echo.
echo [4/5] 清理签名残留
if exist "%APP%\_CodeSignature\" rd /s /q "%APP%\_CodeSignature"
if exist "%APP%\embedded.mobileprovision" del /q "%APP%\embedded.mobileprovision"

echo.
echo [5/5] 打 ipa
if exist "%STAGE%\" rd /s /q "%STAGE%"
mkdir "%STAGE%\Payload"
robocopy "%APP%" "%STAGE%\Payload\gdxy2.app" /E /NFL /NDL /NJH /NJS /NP /R:1 /W:1 >nul
if errorlevel 8 (
  echo [错误] 复制 .app 到 Payload 失败
  pause
  exit /b 1
)
if exist "%OUT%" del /q "%OUT%"
"%SEVENZ%" a -tzip -mx=1 -mcu=on "%OUT%" "%STAGE%\Payload" >nul
if errorlevel 1 (
  echo [错误] 7z 压缩失败
  pause
  exit /b 1
)
rd /s /q "%STAGE%" 2>nul

echo.
echo ===========================================
for %%F in ("%OUT%") do echo   产物: %%~nxF   %%~zF 字节
echo   路径: %OUT%
echo.
echo   下一步：用 Sideloadly 选中这个 ipa 自签安装到真机
echo   证书 7 天有效，过期直接对同一个 ipa 重签即可，不必重新打包
echo ===========================================
echo.
pause