@echo off
setlocal EnableExtensions EnableDelayedExpansion
set "APP_DIR=%~dp0"
pushd "%APP_DIR%"
reg query "HKLM\SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x64" /v Installed 2>nul | findstr /i "0x1" >nul
if errorlevel 1 (
    if not exist "%APP_DIR%vc_redist.x64.exe" (
        echo Microsoft Visual C++ x64 Runtime is missing and the installer was not found.
        pause
        popd
        exit /b 1
    )
    echo Installing Microsoft Visual C++ 2015-2022 x64 Runtime...
    "%APP_DIR%vc_redist.x64.exe" /install /quiet /norestart
    set "INSTALL_RC=!ERRORLEVEL!"
    if not "!INSTALL_RC!"=="0" if not "!INSTALL_RC!"=="3010" if not "!INSTALL_RC!"=="1638" (
        echo VC++ runtime installation failed. Exit code: !INSTALL_RC!
        pause
        popd
        exit /b !INSTALL_RC!
    )
)
if not exist "%APP_DIR%SYplayer.exe" (
    echo SYplayer.exe was not found in: %APP_DIR%
    pause
    popd
    exit /b 2
)
echo Starting SYplayer...
powershell.exe -NoProfile -ExecutionPolicy Bypass -Command "$p=Start-Process -FilePath (Join-Path $env:APP_DIR 'SYplayer.exe') -WorkingDirectory $env:APP_DIR -PassThru; if ($p.WaitForExit(5000)) { Write-Host ('SYplayer exited during startup. Exit code: ' + $p.ExitCode); exit 1 }"
if errorlevel 1 (
    echo SYplayer did not remain running during startup. Keep this window open and send a photo of this message.
    pause
    popd
    exit /b 1
)
popd
exit /b 0
