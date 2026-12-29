@echo off
setlocal EnableExtensions
pushd "%~dp0" || exit /b 1
if not exist "bin\Atria.exe" goto :fail
echo Comparing forward, two tiled grids and clustered lighting at 1280 x 720...
start "" /wait "bin\Atria.exe" --paths-bench --width 1280 --height 720 --repeats 20 --out captures\paths-bench
if errorlevel 1 goto :fail
type "captures\paths-bench\atria.log"
popd
exit /b 0
:fail
echo See captures\paths-bench\atria.log or run build.cmd.
popd
exit /b 1
