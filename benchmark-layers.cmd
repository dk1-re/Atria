@echo off
setlocal EnableExtensions
pushd "%~dp0" || exit /b 1
if not exist "bin\Atria.exe" goto :fail
echo Comparing 4 views, 3 light counts and 2 depth policies...
echo Recording 2 runs of 60 samples per policy. The window stays hidden.
start "" /wait "bin\Atria.exe" --layer-bench --width 1280 --height 720 --first-slice 1 --repeats 60 --out captures\layer-bench
if errorlevel 1 goto :fail
type "captures\layer-bench\atria.log"
echo See captures\layer-bench\layers.csv, layer-samples.csv, coverage.csv and layers-checks.csv
popd
exit /b 0
:fail
echo Check captures\layer-bench\atria.log or run build.cmd.
popd
exit /b 1
