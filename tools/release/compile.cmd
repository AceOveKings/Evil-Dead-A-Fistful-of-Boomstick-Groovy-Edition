@echo off
setlocal EnableExtensions DisableDelayedExpansion
cd /d "%~dp0..\.."
if /i "%VSCMD_ARG_TGT_ARCH%"=="x64" goto ready
set "vswhere=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%vswhere%" goto missing
set "vsroot="
for /f "usebackq delims=" %%i in (`"%vswhere%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 Microsoft.VisualStudio.Component.VC.CMake.Project -property installationPath`) do set "vsroot=%%i"
if not defined vsroot goto missing
call "%vsroot%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 -no_logo
if errorlevel 1 exit /b 1
:ready
where cl.exe >nul 2>&1 || goto missing
where cmake.exe >nul 2>&1 || goto missing
where ninja.exe >nul 2>&1 || goto missing
if /i "%~1"=="--check" exit /b 0
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release "-DPython3_EXECUTABLE:FILEPATH=%~1" "-DFFMPEG_EXECUTABLE:FILEPATH=%~2" "-DXBOXRECOMP_DIR:PATH=%CD%\third_party\xboxrecomp" -DEVIL_DEAD_ICALL_FEEDBACK=OFF -DEVIL_DEAD_PLAYTEST=OFF
if errorlevel 1 exit /b 1
cmake --build build --target evil_dead_recomp --parallel 4
exit /b %errorlevel%
:missing
echo Install Visual Studio 2022 or newer with Desktop development with C++, CMake tools and a Windows SDK.
exit /b 1
