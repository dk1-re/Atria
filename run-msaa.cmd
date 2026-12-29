@echo off
setlocal EnableExtensions
pushd "%~dp0" || exit /b 1
if not exist "bin\Atria.exe" (
  echo Please run build.cmd before starting Atria.
  popd
  exit /b 1
)
set "scene=--scene 2 --lights 128"
if not exist "assets\Sponza\Sponza.gltf" set "scene=--scene 3"
start "" "bin\Atria.exe" %scene% --width 1280 --height 720 --path deferred --samples 4 --gbuffer compact --msaa-lighting adaptive --time 1.25 --no-markers
set "code=%errorlevel%"
popd
exit /b %code%
