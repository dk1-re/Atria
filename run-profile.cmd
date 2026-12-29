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
start "" "bin\Atria.exe" --config "%GALLERY%" --path deferred --gbuffer compact --width 1280 --height 720 --draw mdi --no-markers --taa --rt neural --rt-angle 6 --reflections bvh --rt-stride 2 --adaptive --profile
popd
