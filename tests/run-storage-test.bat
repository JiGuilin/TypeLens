@echo off
setlocal enabledelayedexpansion

rem ============================================================
rem  Statistics storage regression tests
rem  Compiles tests\stats_storage_test.cpp together with stats.cpp
rem  and runs the resulting console test. Used by CI and locally.
rem ============================================================

for %%i in ("%~dp0..") do set "ROOT=%%~fi"

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
    echo [ERROR] vswhere.exe not found.
    exit /b 1
)

set "VSDIR="
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (
    echo [ERROR] No Visual Studio C++ toolset found.
    exit /b 1
)

call "%VSDIR%\VC\Auxiliary\Build\vcvars32.bat" >nul
if errorlevel 1 (
    echo [ERROR] vcvars32.bat failed.
    exit /b 1
)

set "OUT=%TEMP%\typelens-stats-test-build"
if not exist "%OUT%" mkdir "%OUT%"

pushd "%OUT%"
cl /nologo /EHsc /W3 /DUNICODE /D_UNICODE /I"%ROOT%" "%ROOT%\tests\stats_storage_test.cpp" "%ROOT%\stats.cpp" /Fe:storage-test.exe user32.lib
if errorlevel 1 (
    echo [ERROR] Test build failed.
    popd
    exit /b 1
)

storage-test.exe
set "RC=%ERRORLEVEL%"
popd

if not "%RC%"=="0" (
    echo [ERROR] Storage tests failed.
    exit /b %RC%
)
echo [OK] Storage tests passed.
exit /b 0