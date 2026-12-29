@echo off
setlocal EnableExtensions
pushd "%~dp0" || exit /b 1
if not exist "bin\Atria.exe" goto :fail
start "" /wait "bin\Atria.exe" --msaa-check --out captures\msaa\checks
if errorlevel 1 goto :fail
echo 720p - 4x MSAA, 7 modes, two interleaved rounds...
start "" /wait "bin\Atria.exe" --msaa-bench --width 1280 --height 720 --repeats 21 --out captures\msaa\720
if errorlevel 1 goto :fail
type "captures\msaa\720\atria.log"
echo 1080p - same settings, 4x MSAA, no FXAA...
start "" /wait "bin\Atria.exe" --msaa-bench --width 1920 --height 1080 --repeats 21 --out captures\msaa\1080
if errorlevel 1 goto :fail
type "captures\msaa\1080\atria.log"
popd
exit /b 0
:fail
echo Check the latest atria.log in captures\msaa\720 or 1080, or run build.cmd.
popd
exit /b 1
