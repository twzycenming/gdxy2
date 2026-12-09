@echo off
chcp 936 >nul
setlocal enabledelayedexpansion
title 打包 iOS（未签名 ipa）

rem ===========================================================================
rem  打包iOS.bat —— Windows 端的 iOS 后处理
rem
rem  说明：iOS 的二进制必须在 macOS + Xcode 上编（Windows 没有 Apple 工具链）。
rem        这个脚本负责 Windows 这边能做的两步：
rem          1) 把 assets 镜像进 gdxy2.app（Mac 上编出来的 .app 拷回来之后）
rem          2) 把 .app 打成未签名 ipa，交给爱思助手等工具签名安装
rem
rem  流程：
rem    Mac 上跑 ios/build_ios.sh -> 得到 gdxy2.app（或已含资源的 ipa）
rem    把 gdxy2.app 整个目录拷到 ios\build-ios\Release-iphoneos\ 下
rem    回 Windows 双击本脚本
rem ===========================================================================

set "ROOT=%~dp0"
if "%ROOT:~-1%"=="\" set "ROOT=%ROOT:~0,-1%"
set "IOS=%ROOT%\ios"
set "APP=%IOS%\build-ios\Release-iphoneos\gdxy2.app"
set "ASSETS=%ROOT%\assets"
set "OUT=%IOS%\gdxy2_unsigned.ipa"
set "STAGE=%IOS%\_ipa"
set "SEVENZ=C:\Program Files\7-Zip\7z.exe"

echo ===========================================
echo   打包 iOS（未签名 ipa）
echo ===========================================
echo    .app  : %APP%
echo   assets : %ASSETS%
echo    输出  : %OUT%
echo ===========================================
echo.

if not exist "%APP%\Info.plist" (
  echo [错误] 没找到 %APP%\Info.plist
  echo.
  echo iOS 的 .app 只能在 macOS + Xcode 上编出来，步骤：
  echo   1. 把整个 D:\c++\gdxy2 拷到 Mac
  echo   2. 在 Mac 上执行：chmod +x ios/build_ios.sh ^&^& ./ios/build_ios.sh
  echo   3. 把 Mac 上生成的 ios\build-ios\Release-iphoneos\gdxy2.app 整个目录拷回
  echo      本机 %IOS%\build-ios\Release-iphoneos\ 下
  echo   4. 再双击本脚本
  echo.
  echo 详细说明见 ios\iOS构建说明.md
  echo.
  pause
  exit /b 1
)

if not exist "%SEVENZ%" (
  echo [错误] 找不到 7-Zip：%SEVENZ%
  pause
  exit /b 1
)

echo [1/4] 清理 .app 里旧的 assets
if exist "%APP%\assets" rd /s /q "%APP%\assets"
if exist "%APP%\assets" (
  echo [警告] 旧 assets 删不掉（可能被杀软占用），继续会叠加，建议手动删
)

echo.
echo [2/4] 镜像 assets 进 .app（约 2GB，几分钟）
if not exist "%ASSETS%" (
  echo [错误] 找不到资源目录 %ASSETS%
  pause
  exit /b 1
)
robocopy "%ASSETS%" "%APP%\assets" /E /NFL /NDL /NJH /NJS /NP /R:1 /W:1 >nul
if errorlevel 8 (
  echo [错误] robocopy 失败，退出码 %errorlevel%
  pause
  exit /b 1
)

echo.
echo [2.5/4] 检查资源路径里的非 ASCII 文件名
powershell -NoProfile -ExecutionPolicy Bypass -Command "$b=@(Get-ChildItem -LiteralPath '%ASSETS%' -Recurse -Force -ErrorAction SilentlyContinue | Where-Object { $_.Name -match '[^\x00-\x7F]' }); if($b.Count -gt 0){ Write-Host ('    [警告] ' + $b.Count + ' 个名字含非 ASCII 字符，前 20 个：'); $b | Select-Object -First 20 | ForEach-Object { '      ' + $_.FullName.Substring('%ASSETS%'.Length) } } else { Write-Host '    OK：全部是 ASCII 文件名' }"
echo.
echo [3/4] 清理签名残留
if exist "%APP%\_CodeSignature" rd /s /q "%APP%\_CodeSignature"
if exist "%APP%\embedded.mobileprovision" del /q "%APP%\embedded.mobileprovision"

echo.
echo [4/4] 打 ipa
if exist "%STAGE%" rd /s /q "%STAGE%"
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
  echo [错误] 7z 打包失败
  pause
  exit /b 1
)
rd /s /q "%STAGE%" 2>nul

echo.
echo ===========================================
for %%F in ("%OUT%") do echo   完成: %%~nxF  %%~zF 字节
echo   路径: %OUT%
echo.
echo   下一步：用爱思助手「导入 ipa」后自签安装。
echo   免费证书 7 天过期，重签直接对同一个 ipa 签，不用重新打包。
echo ===========================================
echo.
pause