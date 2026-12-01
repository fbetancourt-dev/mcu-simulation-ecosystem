@echo off
setlocal

set "SCRIPT_DIR=%~dp0"
cd /d "%SCRIPT_DIR%"

echo ========================================================
echo   Launching STR710 GTD 1.5 Display ^& Keypad on Renode
echo ========================================================

if exist "%SCRIPT_DIR%usb_drive\" (
    where python >nul 2>nul
    if %ERRORLEVEL% equ 0 (
        python "%SCRIPT_DIR%tools\folder_to_usb.py" "%SCRIPT_DIR%usb_drive" "%SCRIPT_DIR%usb.img"
    ) else (
        where py >nul 2>nul
        if %ERRORLEVEL% equ 0 (
            py -3 "%SCRIPT_DIR%tools\folder_to_usb.py" "%SCRIPT_DIR%usb_drive" "%SCRIPT_DIR%usb.img"
        )
    )
)

where python >nul 2>nul
if %ERRORLEVEL% equ 0 (
    start "GTD Panel" python "%SCRIPT_DIR%gtd_panel.py"
) else (
    where py >nul 2>nul
    if %ERRORLEVEL% equ 0 (
        start "GTD Panel" py -3 "%SCRIPT_DIR%gtd_panel.py"
    )
)

where renode >nul 2>nul
if %ERRORLEVEL% equ 0 (
    renode -e "i @str710_gtd.resc; start"
    goto :eof
)

if exist "%USERPROFILE%\renode_portable\bin\renode.exe" (
    "%USERPROFILE%\renode_portable\bin\renode.exe" -e "i @str710_gtd.resc; start"
    goto :eof
)

if exist "C:\renode_portable\bin\renode.exe" (
    "C:\renode_portable\bin\renode.exe" -e "i @str710_gtd.resc; start"
    goto :eof
)

echo.
echo [ERROR] 'renode' was not found in PATH nor in portable folders.
echo Please extract Renode Portable (v1.17.0 or v1.17.1) for Windows and add bin to PATH.
echo.
pause
