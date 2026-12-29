@echo off
setlocal EnableExtensions
pushd "%~dp0" || exit /b 1
if not exist "bin\Atria.exe" (
  echo Run build.cmd or extract the Windows distribution first.
  popd
  exit /b 1
)
start "" "bin\Atria.exe" --path deferred --gbuffer compact --width 1280 --height 720 --config scenes\harbor.json --draw hiz --visibility-map --taa
popd
