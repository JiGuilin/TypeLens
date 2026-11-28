@echo off
rem ============================================================
rem  Build the TypeLens setup package with Inno Setup 6.
rem
rem  Requires: Inno Setup 6  (https://jrsoftware.org/isdl.php)
rem  Usage   : build-installer.bat
rem  Output  : ..\Release\TypeLens-Setup-3.0.0.exe
rem ============================================================
setlocal enabledelayedexpansion
cd /d "%~dp0"

if defined ISCC set "ISCC_ENV=%ISCC%"
set "ISCC="
call :try "%ProgramFiles(x86)%\Inno Setup 6\ISCC.exe"
call :try "%ProgramFiles%\Inno Setup 6\ISCC.exe"
call :try "%LOCALAPPDATA%\Programs\Inno Setup 6\ISCC.exe"
if defined ISCC goto :found

for /f "usebackq tokens=2,*" %%a in (`reg query "HKLM\SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall\Inno Setup 6_is1" /v InstallLocation 2^>nul ^| findstr /i "InstallLocation"`) do (
    call :try "%%b\ISCC.exe"
)
for /f "usebackq tokens=2,*" %%a in (`reg query "HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\Inno Setup 6_is1" /v InstallLocation 2^>nul ^| findstr /i "InstallLocation"`) do (
    call :try "%%b\ISCC.exe"
)

:found
if not defined ISCC if defined ISCC_ENV (
    if exist "%ISCC_ENV%" set "ISCC=%ISCC_ENV%"
)
if not defined ISCC (
    echo [ERROR] Inno Setup 6 was not found.
    echo         Download it from https://jrsoftware.org/isdl.php
    echo         or set the ISCC environment variable to the compiler path.
    exit /b 1
)

if not exist "..\Release\typelens.exe" (
    echo [ERROR] ..\Release\typelens.exe not found. Run build.bat first.
    exit /b 1
)

echo ISCC : "%ISCC%"
echo.
"%ISCC%" /Qp typelens.iss %*
if errorlevel 1 (
    echo.
    echo [ERROR] Installer build failed.
    exit /b 1
)

echo.
echo [OK] Installer created:
echo      "%~dp0..\Release\TypeLens-Setup-3.0.0.exe"
endlocal
exit /b 0

:try
if defined ISCC goto :eof
if exist "%~1" set "ISCC=%~1"
goto :eof