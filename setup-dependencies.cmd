@echo off
setlocal DisableDelayedExpansion
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\setup-dependencies.ps1" %*
set "rc=%errorlevel%"
if not "%rc%"=="0" if "%~1"=="" if not defined CI pause
exit /b %rc%
