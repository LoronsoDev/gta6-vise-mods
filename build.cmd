@echo off
rem Builds the plugins, runs the unit tests and writes the release zips to dist\.
rem Needs Visual Studio 2022 or newer with the C++ tools (Build Tools is enough, any edition).
setlocal
cd /d "%~dp0"
if defined VSCMD_VER goto :have_vs
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" ( echo Visual Studio not found: vswhere.exe is missing & exit /b 1 )
set "VSDIR="
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR ( echo Visual Studio with the C++ tools not found & exit /b 1 )
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
if not defined VSCMD_VER ( echo vcvars64.bat failed & exit /b 1 )
:have_vs

if not exist build mkdir build
set CL_COMMON=/nologo /utf-8 /O2 /std:c++20 /EHsc /MT /W4 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I..\include

pushd build
cl %CL_COMMON% /LD ..\AutoIndicators\AutoIndicators.cpp user32.lib psapi.lib /link /OUT:AutoIndicators.asi /INCREMENTAL:NO || goto :fail
cl %CL_COMMON% /LD ..\RadioVolume\RadioVolume.cpp user32.lib psapi.lib /link /OUT:RadioVolume.asi /INCREMENTAL:NO || goto :fail
cl %CL_COMMON% /LD ..\RealisticDamage\RealisticDamage.cpp user32.lib psapi.lib /link /OUT:RealisticDamage.asi /INCREMENTAL:NO || goto :fail
cl %CL_COMMON% /LD ..\ImmersiveLights\ImmersiveLights.cpp user32.lib /link /OUT:ImmersiveLights.asi /INCREMENTAL:NO || goto :fail
cl %CL_COMMON% /I..\AutoIndicators ..\AutoIndicators\test.cpp user32.lib psapi.lib /Fe:test_autoindicators.exe || goto :fail
cl %CL_COMMON% /I..\RadioVolume ..\RadioVolume\test.cpp user32.lib psapi.lib /Fe:test_radiovolume.exe || goto :fail
cl %CL_COMMON% /I..\RealisticDamage ..\RealisticDamage\test.cpp user32.lib psapi.lib /Fe:test_realisticdamage.exe || goto :fail
cl %CL_COMMON% /I..\ImmersiveLights ..\ImmersiveLights\test.cpp user32.lib /Fe:test_immersivelights.exe || goto :fail
.\test_autoindicators.exe || goto :fail
.\test_radiovolume.exe || goto :fail
.\test_realisticdamage.exe || goto :fail
.\test_immersivelights.exe || goto :fail
popd

powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0package.ps1" || exit /b 1
echo.
echo Done: see dist\
exit /b 0

:fail
popd
echo BUILD OR TESTS FAILED
exit /b 1
