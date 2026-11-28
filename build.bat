@echo off
setlocal enabledelayedexpansion

rem ============================================================
rem  KeyCastOW build script
rem  Usage: build.bat [Release|Debug]   (default: Release)
rem  Requires Visual Studio 2015+ or Visual Studio Build Tools.
rem ============================================================

cd /d "%~dp0"

set "CONFIG=%~1"
if "%CONFIG%"=="" set "CONFIG=Release"

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
    echo [ERROR] vswhere.exe not found.
    echo         Please install Visual Studio or Visual Studio Build Tools.
    exit /b 1
)

set "VSDIR="
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.Component.MSBuild -property installationPath`) do set "VSDIR=%%i"

if not defined VSDIR (
    echo [ERROR] No Visual Studio installation with MSBuild was found.
    exit /b 1
)

set "MSBUILD=%VSDIR%\MSBuild\Current\Bin\MSBuild.exe"
if not exist "%MSBUILD%" set "MSBUILD=%VSDIR%\MSBuild\15.0\Bin\MSBuild.exe"
if not exist "%MSBUILD%" (
    echo [ERROR] MSBuild.exe not found under "%VSDIR%".
    exit /b 1
)

rem Detect the installed MSVC toolset and map it to a PlatformToolset.
rem The project defaults to v120 (VS2013); newer toolsets work fine too.
set "TOOLSET=v143"
if exist "%VSDIR%\VC\Auxiliary\Build\Microsoft.VCToolsVersion.default.txt" (
    set /p VCVER=<"%VSDIR%\VC\Auxiliary\Build\Microsoft.VCToolsVersion.default.txt"
    for /f "tokens=1,2 delims=." %%a in ("!VCVER!") do (
        if "%%a"=="14" (
            if "%%b"=="0" set "TOOLSET=v140"
            if "%%b"=="1" set "TOOLSET=v141"
            if "%%b"=="2" set "TOOLSET=v142"
        )
    )
)

echo MSBuild      : "%MSBUILD%"
echo Configuration: %CONFIG%
echo Platform     : Win32
echo Toolset      : %TOOLSET%
echo.

"%MSBUILD%" keycastow.vcxproj /nologo /m /p:Configuration=%CONFIG% /p:Platform=Win32 /p:PlatformToolset=%TOOLSET%
if errorlevel 1 (
    echo.
    echo [ERROR] Build failed.
    endlocal
    exit /b 1
)

if exist "%~dp0sound" (
    xcopy /E /I /Y "%~dp0sound" "%~dp0%CONFIG%\sound" >nul
)

echo.
echo [OK] Build succeeded: "%~dp0%CONFIG%\keycastow.exe"
endlocal
exit /b 0
