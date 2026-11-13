@echo off
REM ==============================================================================
REM MCU Simulation Ecosystem - Windows Batch Wrapper
REM ==============================================================================
setlocal EnableDelayedExpansion

set SCRIPT_DIR=%~dp0
set PS_SCRIPT=%SCRIPT_DIR%build_simulators.ps1

where powershell.exe >nul 2>nul
if %ERRORLEVEL% neq 0 (
    echo [ERROR] PowerShell is required to run this build script.
    exit /b 1
)

powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%PS_SCRIPT%" %*
exit /b %ERRORLEVEL%
