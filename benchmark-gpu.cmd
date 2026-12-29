@echo off
setlocal EnableExtensions
pushd "%~dp0" || exit /b 1
if not exist "bin\Atria.exe" goto :failure
echo Running GPU correctness and timing tests. The results stay on this computer.
start "" /wait "bin\Atria.exe" --gpu-check --out captures\submission\tests
if errorlevel 1 goto :failure
start "" /wait "bin\Atria.exe" --gpu-bench --width 1280 --height 720 --repeats 24 --out captures\submission\720
if errorlevel 1 goto :failure
start "" /wait "bin\Atria.exe" --gpu-bench --width 1920 --height 1080 --repeats 24 --out captures\submission\1080
if errorlevel 1 goto :failure
echo See submission.csv, submission-samples.csv and PNG images in captures\submission\720 and 1080.
popd
exit /b 0
:failure
echo Check captures\submission for the latest atria.log. Build the application first if needed.
popd
exit /b 1
