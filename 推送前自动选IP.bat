@echo off
chcp 65001 >nul
title Push gdxy2 to GitHub (auto pick IP)
cd /d "%~dp0"

echo.
echo   ===========================================
echo    推送前自动选 IP，然后 git push
echo   ===========================================
echo.

powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0push_github.ps1" -RepoDir "%~dp0." -Branch main

echo.
pause