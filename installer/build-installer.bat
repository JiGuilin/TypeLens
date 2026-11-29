@echo off
rem ============================================================
rem  Build the TypeLens setup package with Inno Setup.
rem
rem  Requires: Inno Setup 6 or 7
rem            https://jrsoftware.org/isdl.php
rem  Usage   : build-installer.bat [ISCC.exe path]
rem            Set the ISCC environment variable to use a specific compiler.
rem  Output  : ..\Release\TypeLens-Setup-<version>.exe
rem ============================================================
setlocal enabledelayedexpansion
cd /d "%~dp0"

set "ISCC_OVERRIDE=%ISCC%"
set "ISCC="

rem 1) explicit compiler path passed as argument
if not "%~1"=="" if exist "%~1" set "ISCC=%~1"

rem 2) ISCC environment variable
if not defined ISCC if defined ISCC_OVERRIDE if exist "%ISCC_OVERRIDE%" set "ISCC=%ISCC_OVERRIDE%"

rem 3) common install locations (prefer the newest version)
if not defined ISCC (
    call :try "%ProgramFiles(x86)%\Inno Setup 7\ISCC.exe"
    call :try "%ProgramFiles%\Inno Setup 7\ISCC.exe"
    call :try "%LOCALAPPDATA%\Programs\Inno Setup 7\ISCC.exe"
)
if not defined ISCC (
    call :try "%ProgramFiles(x86)%\Inno Setup 6\ISCC.exe"
    call :try "%ProgramFiles%\Inno Setup 6\ISCC.exe"
    call :try "%LOCALAPPDATA%\Programs\Inno Setup 6\ISCC.exe"
)

rem 4) uninstall registry entries
if not defined ISCC (
    for %%h in (HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall
                HKLM\SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall) do (
        call :try_reg "%%h\Inno Setup 7_is1"
        call :try_reg "%%h\Inno Setup 6_is1"
    )
)

if not defined ISCC (
    echo [ERROR] Inno Setup was not found.
    echo         Install it from https://jrsoftware.org/isdl.php
    echo         or pass the compiler path: build-installer.bat "C:\Inno Setup 7\ISCC.exe"
    exit /b 1
)

if not exist "..\Release\typelens.exe" (
    echo [ERROR] ..\Release\typelens.exe not found. Run build.bat first.
    exit /b 1
)

echo Compiler   : "%ISCC%"
echo.
"%ISCC%" /Qp typelens.iss
if errorlevel 1 (
    echo.
    echo [ERROR] Installer build failed.
    exit /b 1
)

echo.
set "APPVER=unknown"
for /f "usebackq delims=" %%v in (`powershell -NoProfile -Command "(Get-Item '..\Release\typelens.exe').VersionInfo.FileVersion"`) do set "APPVER=%%v"
echo [OK] Installer created:
echo      "%~dp0..\Release\TypeLens-Setup-!APPVER!.exe"
endlocal
exit /b 0

:try
if defined ISCC goto :eof
if exist "%~1" set "ISCC=%~1"
goto :eof

:try_reg
if defined ISCC goto :eof
for /f "usebackq tokens=2,*" %%a in (`reg query "%~1" /v InstallLocation 2^>nul ^| findstr /i InstallLocation`) do (
    call :try "%%b\ISCC.exe"
)
goto :eof