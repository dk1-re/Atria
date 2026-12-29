@echo off
setlocal
pushd "%~dp0" || exit /b 1
set "SCENE=--scene 1"
if not exist "assets\Sponza\Sponza.gltf" set "SCENE=--config scenes\aurora.json"
start "" "bin\Atria.exe" %SCENE% --path deferred --gbuffer compact --taa --sun-shadow pcss --contact
popd
