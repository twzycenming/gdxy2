@echo off
chcp 936 >nul
setlocal EnableExtensions DisableDelayedExpansion
title iOS IPA 打包工具
rem 本批处理使用 GBK 编码，适用于中文 Windows CMD。
set "ROOT=%~dp0"
if "%ROOT:~-1%"=="\" set "ROOT=%ROOT:~0,-1%"
set "IOS=%ROOT%\ios"
set "APP=%IOS%\build-ios\Release-iphoneos\gdxy2.app"
set "ASSETS=%ROOT%\assets"
set "OUT=%IOS%\gdxy2_unsigned.ipa"
set "STAGE=%IOS%\_ipa"
set "SEVENZ=C:\Program Files\7-Zip\7z.exe"
echo ==========================================
echo iOS IPA 打包工具 - 原位更新进度
echo ==========================================
echo 应用目录： "%APP%"
echo 资源目录： "%ASSETS%"
echo 输出文件： "%OUT%"
if not exist "%APP%\Info.plist" (echo [错误] 找不到应用配置文件 Info.plist & goto :fail)
if not exist "%ASSETS%\" (echo [错误] 找不到原始 assets 资源目录 & goto :fail)
if not exist "%SEVENZ%" (echo [错误] 找不到 7-Zip 软件 & goto :fail)
if not exist "%IOS%\" (echo [错误] 找不到 ios 目录 & goto :fail)
echo.
echo [1/5] 检查并清理应用内的旧资源...
if exist "%APP%\assets\" (
  rd /s /q "%APP%\assets"
  if exist "%APP%\assets\" (echo [错误] 无法删除应用内的旧资源 & goto :fail)
)
echo.
echo [2/5] 正在复制游戏资源（原位更新文件名）...
powershell -NoProfile -ExecutionPolicy Bypass -Command "$ErrorActionPreference='Stop'; $last=''; $tick=[DateTime]::MinValue; & robocopy '%ASSETS%' '%APP%\assets' /E /R:1 /W:1 /NP /NJH /NJS /NDL /NS /NC | ForEach-Object { $name=($_ -as [string]).Trim(); if($name){$last=$name; if(((Get-Date)-$tick).TotalMilliseconds -ge 150){Write-Progress -Activity '正在复制游戏资源' -Status ($last.Substring(0,[Math]::Min(90,$last.Length))); $tick=Get-Date}} }; $rc=$LASTEXITCODE; Write-Progress -Activity '正在复制游戏资源' -Completed; exit $rc"
if errorlevel 8 (echo [错误] 游戏资源复制失败 & goto :fail)
echo.
echo [3/5] 检查并清理旧签名文件...
if exist "%APP%\_CodeSignature\" rd /s /q "%APP%\_CodeSignature"
if exist "%APP%\_CodeSignature\" (echo [错误] 无法删除旧签名目录 & goto :fail)
if exist "%APP%\embedded.mobileprovision" del /q "%APP%\embedded.mobileprovision"
if exist "%APP%\embedded.mobileprovision" (echo [错误] 无法删除旧描述文件 & goto :fail)
echo.
echo [4/5] 准备 IPA 临时目录...
if exist "%STAGE%\" rd /s /q "%STAGE%"
if exist "%STAGE%\" (echo [错误] 无法删除上次的临时目录 & goto :fail)
mkdir "%STAGE%\Payload" || goto :fail
echo 正在复制应用到 Payload（原位更新文件名）...
powershell -NoProfile -ExecutionPolicy Bypass -Command "$ErrorActionPreference='Stop'; $last=''; $tick=[DateTime]::MinValue; & robocopy '%APP%' '%STAGE%\Payload\gdxy2.app' /E /R:1 /W:1 /NP /NJH /NJS /NDL /NS /NC | ForEach-Object { $name=($_ -as [string]).Trim(); if($name){$last=$name; if(((Get-Date)-$tick).TotalMilliseconds -ge 150){Write-Progress -Activity '正在复制应用文件' -Status ($last.Substring(0,[Math]::Min(90,$last.Length))); $tick=Get-Date}} }; $rc=$LASTEXITCODE; Write-Progress -Activity '正在复制应用文件' -Completed; exit $rc"
if errorlevel 8 (echo [错误] 应用复制失败 & goto :fail)
echo.
echo [5/5] 正在使用 7-Zip 生成 IPA（显示压缩进度）...
rem 压缩失败时保留上一次成功生成的 IPA。
set "NEWOUT=%IOS%\gdxy2_unsigned_new.ipa"
if exist "%NEWOUT%" del /q "%NEWOUT%"
if exist "%NEWOUT%" (echo [错误] 无法删除旧的临时 IPA & goto :fail)
pushd "%STAGE%" || goto :fail
"%SEVENZ%" a -tzip -mx=1 -mcu=on -bsp1 "%NEWOUT%" "Payload"
set "ZIPRC=%errorlevel%"
popd
if not "%ZIPRC%"=="0" (echo [错误] 7-Zip 压缩失败，错误码： %ZIPRC% & goto :fail)
"%SEVENZ%" t "%NEWOUT%" >nul
if errorlevel 1 (echo [错误] IPA 压缩包完整性检查失败 & goto :fail)
if exist "%OUT%" del /q "%OUT%"
if exist "%OUT%" (echo [错误] 无法替换上次生成的 IPA & goto :fail)
move /y "%NEWOUT%" "%OUT%" >nul
if errorlevel 1 (echo [错误] 无法将新 IPA 移动到输出位置 & goto :fail)
echo.
echo [清理] 正在删除 IPA 临时目录...
if exist "%STAGE%\" rd /s /q "%STAGE%"
if exist "%STAGE%\" (echo [警告] 临时目录未能完全删除： "%STAGE%") else (echo [完成] IPA 临时目录已删除。)
echo [清理] 正在删除应用内的资源副本，释放硬盘空间...
if exist "%APP%\assets\" rd /s /q "%APP%\assets"
if exist "%APP%\assets\" (echo [警告] 应用内资源副本仍然存在： "%APP%\assets") else (echo [完成] 应用内资源副本已删除。)
echo.
echo ==========================================
for %%F in ("%OUT%") do echo [打包成功] %%~nxF - %%~zF bytes
echo "%OUT%"
echo 项目根目录的原始 assets 资源未被修改。
echo ==========================================
pause
exit /b 0
:fail
echo.
echo [打包失败] 打包未完成，原始 assets 资源未被删除。
echo 注意：应用内资源副本或临时目录可能残留，可检查后清理。
pause
exit /b 1
