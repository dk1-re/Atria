@echo off
setlocal EnableExtensions
pushd "%~dp0" || exit /b 1
if not exist "bin\Atria.exe" goto :fail
echo 720p - 6 modes, 2 cameras, 2 light counts, two interleaved rounds...
start "" /wait "bin\Atria.exe" --combined-bench --width 1280 --height 720 --repeats 12 --out captures\combined\720
if errorlevel 1 goto :fail
type "captures\combined\720\atria.log"
echo 1080p - same settings, single sample and FXAA...
start "" /wait "bin\Atria.exe" --combined-bench --width 1920 --height 1080 --repeats 12 --out captures\combined\1080
if errorlevel 1 goto :fail
type "captures\combined\1080\atria.log"
popd
exit /b 0
:fail
echo Check the latest atria.log in captures\combined\720 or 1080, or run build.cmd.
popd
exit /b 1
