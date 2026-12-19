@echo off
rem Builds both plugins, runs the unit tests and writes the release zips to dist\.
rem Needs Visual Studio 2022 (Build Tools is enough).
setlocal
cd /d "%~dp0"
if not defined VSCMD_VER call "%ProgramFiles(x86)%\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
if not defined VSCMD_VER call "%ProgramFiles%\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
if not defined VSCMD_VER ( echo Visual Studio 2022 not found & exit /b 1 )

if not exist build mkdir build
set CL_COMMON=/nologo /utf-8 /O2 /std:c++20 /EHsc /MT /W4 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I..\include

pushd build
cl %CL_COMMON% /LD ..\AutoIndicators\AutoIndicators.cpp user32.lib psapi.lib /link /OUT:AutoIndicators.asi /INCREMENTAL:NO || goto :fail
cl %CL_COMMON% /LD ..\RadioVolume\RadioVolume.cpp user32.lib psapi.lib /link /OUT:RadioVolume.asi /INCREMENTAL:NO || goto :fail
cl %CL_COMMON% /I..\AutoIndicators ..\AutoIndicators\test.cpp user32.lib psapi.lib /Fe:test_autoindicators.exe || goto :fail
cl %CL_COMMON% /I..\RadioVolume ..\RadioVolume\test.cpp user32.lib psapi.lib /Fe:test_radiovolume.exe || goto :fail
.\test_autoindicators.exe || goto :fail
.\test_radiovolume.exe || goto :fail
popd

powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0package.ps1" || exit /b 1
echo.
echo Done: see dist\
exit /b 0

:fail
popd
echo BUILD OR TESTS FAILED
exit /b 1
