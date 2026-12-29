@echo off
setlocal EnableExtensions
pushd "%~dp0" || exit /b 1
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "VSROOT="
if not exist "%VSWHERE%" goto :tools
for /f "usebackq tokens=*" %%I in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSROOT=%%I"
if not defined VSROOT goto :tools
set "VSLANG=1033"
set "VSCMD_SKIP_SENDTELEMETRY=1"
call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul || goto :tools
set "CMAKE_VS=%VSROOT%\Common7\IDE\CommonExtensions\Microsoft\CMake"
set "PATH=%CMAKE_VS%\CMake\bin;%CMAKE_VS%\Ninja;%PATH%"
if not defined ATRIA_BUILD set "ATRIA_BUILD=%CD%\build"
cmake -S . -B "%ATRIA_BUILD%" -G Ninja -DCMAKE_BUILD_TYPE=Release || goto :fail
cmake --build "%ATRIA_BUILD%" --parallel 6 || goto :fail
if /i "%~1"=="compile" goto :end
ctest --test-dir "%ATRIA_BUILD%" --output-on-failure || goto :fail
if not exist bin mkdir bin
copy /y "%ATRIA_BUILD%\bin\Atria.exe" "bin\Atria.exe" >nul || goto :fail
copy /y "%ATRIA_BUILD%\bin\AtriaVk.exe" "bin\AtriaVk.exe" >nul || goto :fail
echo Atria ready: bin\Atria.exe and bin\AtriaVk.exe
:end
popd
exit /b 0
:tools
echo Install Visual Studio C++ desktop tools, Windows SDK, CMake and Ninja.
:fail
popd
exit /b 1
