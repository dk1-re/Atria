@echo off
setlocal EnableExtensions
pushd "%~dp0" || exit /b 1
if not exist "bin\Atria.exe" (
  echo Run build.cmd or extract the Windows distribution first.
  popd
  exit /b 1
)
set "GALLERY=scenes\next.json"
if not exist "assets\Sponza\Sponza.gltf" set "GALLERY=scenes\studio-next.json"
set "RESULT=captures\performance-%RANDOM%-%RANDOM%"
set "FLAGS=--config %GALLERY% --time 1.25 --path deferred --gbuffer compact --width 1280 --height 720 --draw mdi --no-markers --taa --rt neural --rt-angle 6 --reflections bvh --rt-stride 2 --perf-bench --perf-lite --repeats 120"
call :scene 1 Orbit
if errorlevel 1 goto :fail
call :scene 3 Aurora
if errorlevel 1 goto :fail
if not exist "assets\Sponza\Sponza.gltf" goto :done
call :scene 7 Aurelia
if errorlevel 1 goto :fail
:done
echo Results saved to %RESULT%
start "" "%RESULT%"
popd
exit /b 0
:scene
echo %2 / 720p / fixed
start "" /wait "bin\Atria.exe" %FLAGS% --scene %1 --out "%RESULT%\%2\fixed"
if errorlevel 1 exit /b 1
type "%RESULT%\%2\fixed\summary.csv"
echo %2 / 720p / adaptive
start "" /wait "bin\Atria.exe" %FLAGS% --scene %1 --adaptive --out "%RESULT%\%2\adaptive"
if errorlevel 1 exit /b 1
type "%RESULT%\%2\adaptive\summary.csv"
exit /b 0
:fail
echo Check atria.log under %RESULT%
popd
exit /b 1
