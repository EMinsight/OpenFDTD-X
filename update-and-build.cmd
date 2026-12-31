@echo off
setlocal DisableDelayedExpansion
@powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\update-and-build.windows.ps1" -Clone -Batch %*
set "rc=%errorlevel%"
if "%~1"=="" if not defined CI pause
exit /b %rc%
