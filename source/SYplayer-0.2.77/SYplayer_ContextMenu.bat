@echo off
setlocal
set "PS_SCRIPT=%~dp0SYplayer_ContextMenu.ps1"
set "POWERSHELL=%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe"

if not exist "%PS_SCRIPT%" (
    echo PowerShell script not found:
    echo "%PS_SCRIPT%"
    pause
    endlocal
    exit /b 1
)

if not exist "%POWERSHELL%" set "POWERSHELL=powershell.exe"

"%POWERSHELL%" -NoLogo -NoProfile -ExecutionPolicy Bypass -File "%PS_SCRIPT%" -Action Menu
set "EXIT_CODE=%ERRORLEVEL%"

if not "%EXIT_CODE%"=="0" (
    echo Context-menu setup failed. PowerShell exit code: %EXIT_CODE%
    pause
)

endlocal & exit /b %EXIT_CODE%
