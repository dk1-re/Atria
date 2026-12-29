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
start "" "bin\Atria.exe" --config "%GALLERY%" --path deferred --gbuffer compact --width 960 --height 540 --aa fxaa
popd
