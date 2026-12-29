@echo off
setlocal EnableExtensions
pushd "%~dp0" || exit /b 1
if not exist "bin\Atria.exe" goto :fail
echo Comparing four clustered variants and three diagnostics at 1280 x 720...
start "" /wait "bin\Atria.exe" --tune-bench --width 1280 --height 720 --repeats 24 --out captures\tune-bench
if errorlevel 1 goto :fail
type "captures\tune-bench\atria.log"
popd
exit /b 0
:fail
echo See captures\tune-bench\atria.log or run build.cmd.
popd
exit /b 1
