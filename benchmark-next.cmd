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
set "FLAGS=--config %GALLERY% --width 1280 --height 720 --time 1.25 --no-markers --path deferred --gbuffer compact"
set "ROOT=captures\3.0"
echo Running the six 3.0 frame presets, static and moving...
start "" /wait "bin\Atria.exe" %FLAGS% --frame-bench --repeats 48 --out "%ROOT%\frames"
if errorlevel 1 goto :fail
echo Comparing mirror modes...
start "" /wait "bin\Atria.exe" %FLAGS% --draw mdi --mirror-bench --repeats 32 --out "%ROOT%\mirrors"
if errorlevel 1 goto :fail
echo Comparing noisy and filtered sun visibility with a 128-spp reference...
start "" /wait "bin\Atria.exe" %FLAGS% --draw mdi --rt-bench --rt-angle 7 --rt-stride 2 --rt-reference 128 --repeats 24 --out "%ROOT%\rays"
if errorlevel 1 goto :fail
echo Comparing upscalers in Harbor...
start "" /wait "bin\Atria.exe" %FLAGS% --draw mdi --scene 4 --sr-bench --repeats 32 --out "%ROOT%\sr"
if errorlevel 1 goto :fail
echo Comparing camera motion in Harbor...
start "" /wait "bin\Atria.exe" %FLAGS% --scene 4 --motion-lab --repeats 24 --out "%ROOT%\motion"
if errorlevel 1 goto :fail
echo Results saved to %ROOT%. Run run-vulkan.cmd separately for the Vulkan comparison.
popd
exit /b 0
:fail
echo Check atria.log under %ROOT% for details.
popd
exit /b 1
