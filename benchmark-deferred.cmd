@echo off
setlocal EnableExtensions
pushd "%~dp0" || exit /b 1
if not exist "bin\Atria.exe" goto :fail
echo 720p - 5 modes, 4 cameras, 3 light counts, two interleaved rounds...
start "" /wait "bin\Atria.exe" --deferred-bench --width 1280 --height 720 --repeats 20 --out captures\deferred\720
if errorlevel 1 goto :fail
type "captures\deferred\720\atria.log"
echo 1080p - same settings, single sample and FXAA...
start "" /wait "bin\Atria.exe" --deferred-bench --width 1920 --height 1080 --repeats 20 --out captures\deferred\1080
if errorlevel 1 goto :fail
type "captures\deferred\1080\atria.log"
popd
exit /b 0
:fail
echo Check the latest atria.log in captures\deferred\720 or 1080, or run build.cmd.
popd
exit /b 1
