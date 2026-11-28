@echo off
rem ============================================================
rem  TypeLens installer launcher
rem  Double-click to install for the current user (no admin).
rem  Optional switches: -AutoStart  -DesktopShortcut  -Quiet
rem ============================================================
setlocal
powershell.exe -NoProfile -ExecutionPolicy Bypass -File "%~dp0install.ps1" %*
set "RC=%ERRORLEVEL%"
if not "%RC%"=="0" (
    echo.
    echo [ERROR] Installation failed with exit code %RC%.
    pause
)
endlocal & exit /b %RC%