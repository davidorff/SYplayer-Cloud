@echo off
setlocal EnableExtensions
title SYplayer Memory Diagnostics Cleanup
set "APP_DIR=%~dp0"
set "LOCAL_DATA="
if defined LOCALAPPDATA set "LOCAL_DATA=%LOCALAPPDATA%\SYplayer"
set /a REMOVED=0

echo.
echo ============================================================
echo  SYplayer legacy memory-diagnostics cleanup
echo ============================================================
echo.
echo Removes the old GPUView helper, bundled diagnostic documents,
echo and the dedicated Diagnostics data folder only.
echo Settings, playlists, IPC logs, media and player DLLs are kept.
echo Run the new SYplayer 0.2.50 build after this cleanup.
echo.

tasklist /FI "IMAGENAME eq SYplayer.exe" 2>NUL | find /I "SYplayer.exe" >NUL
if not errorlevel 1 (
    echo [STOP] SYplayer is running. Close all SYplayer windows first.
    echo No files were removed.
    pause
    exit /b 2
)

choice /C YN /N /M "Remove old memory-diagnostic files and data? [Y/N] "
if errorlevel 2 (
    echo Cancelled. No files were removed.
    exit /b 0
)

call :DeleteFile "%APP_DIR%tools\SYplayer-GpuViewCapture.ps1"
call :DeleteFile "%APP_DIR%DIAGNOSTICS_0.2.39.md"
call :DeleteFile "%APP_DIR%DIAGNOSTICS_0.2.40.md"
call :DeleteFile "%APP_DIR%DIAGNOSTICS_0.2.41.md"
call :DeleteFile "%APP_DIR%DIAGNOSTICS_0.2.43.md"
call :DeleteFile "%APP_DIR%DIAGNOSTICS_0.2.43_KO.md"
call :DeleteFile "%APP_DIR%DIAGNOSTICS_0.2.43.1.md"
call :DeleteFile "%APP_DIR%DIAGNOSTICS_0.2.43.1_KO.md"
call :DeleteFile "%APP_DIR%DIAGNOSTICS_0.2.43.2.md"
call :DeleteFile "%APP_DIR%DIAGNOSTICS_0.2.43.2_KO.md"
call :DeleteFile "%APP_DIR%DIAGNOSTICS_0.2.43.3.md"
call :DeleteFile "%APP_DIR%DIAGNOSTICS_0.2.43.3_KO.md"
call :DeleteFile "%APP_DIR%MEMORY_DIET_0.2.42.md"
call :DeleteFile "%APP_DIR%MEMORY_OPTIMIZATION_0.2.44_KO.md"
call :DeleteFile "%APP_DIR%MEMORY_OPTIMIZATION_0.2.45_KO.md"
call :DeleteFile "%APP_DIR%MEMORY_OPTIMIZATION_0.2.46_KO.md"
call :DeleteFile "%APP_DIR%MEMORY_OPTIMIZATION_0.2.47_KO.md"
call :DeleteFile "%APP_DIR%MEMORY_OPTIMIZATION_0.2.48_KO.md"

if not defined LOCAL_DATA (
    echo [SKIP] LOCALAPPDATA is unavailable; diagnostic data folder not touched.
) else (
    if exist "%LOCAL_DATA%\Diagnostics\" (
        echo [REMOVE] "%LOCAL_DATA%\Diagnostics"
        rd /S /Q "%LOCAL_DATA%\Diagnostics"
        if exist "%LOCAL_DATA%\Diagnostics\" (
            echo [WARN] Could not completely remove the Diagnostics folder.
        ) else (
            set /a REMOVED+=1
        )
    ) else (
        echo [SKIP] No old Diagnostics data folder found.
    )
)

if exist "%APP_DIR%tools\" (
    dir /A /B "%APP_DIR%tools" 2>NUL | findstr . >NUL
    if errorlevel 1 rd "%APP_DIR%tools" 2>NUL
)

echo.
echo Cleanup finished. Removed entries: %REMOVED%
echo Settings, playlists, IPC logs and media files were left untouched.
echo.
pause
exit /b 0

:DeleteFile
if exist "%~1" (
    echo [REMOVE] "%~1"
    del /F /Q "%~1" >NUL 2>NUL
    if exist "%~1" (
        echo [WARN] Could not remove: "%~1"
    ) else (
        set /a REMOVED+=1
    )
) else (
    echo [SKIP] "%~1"
)
exit /b 0
