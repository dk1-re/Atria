@echo off
setlocal EnableExtensions
pushd "%~dp0" || exit /b 1
if not exist "bin\Atria.exe" goto :fail
echo Running GPU benchmark with 5 light counts and 31 samples per path...
start "" /wait "bin\Atria.exe" --benchmark --width 1280 --height 720 --repeats 31 --out captures\bench
if errorlevel 1 goto :fail
type "captures\bench\atria.log"
echo See captures\bench\benchmark.csv and samples.csv
popd
exit /b 0
:fail
echo No benchmark results. Check captures\bench\atria.log or run build.cmd.
popd
exit /b 1
