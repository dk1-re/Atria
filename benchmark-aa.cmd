@echo off
setlocal
pushd "%~dp0" || exit /b 1
for %%S in (720 1080) do call :measure %%S || goto :fail
popd
exit /b 0
:measure
set "W=1280"
if "%~1"=="1080" set "W=1920"
set "SCENE=--scene 1"
if not exist "assets\Sponza\Sponza.gltf" set "SCENE=--config scenes\studio.json --scene 3"
start "" /wait "bin\Atria.exe" %SCENE% --width %W% --height %1 --time 1.25 --no-markers --path deferred --gbuffer compact --aa-bench --repeats 32 --out "captures\aa\%1"
exit /b %ERRORLEVEL%
:fail
popd
exit /b 1
