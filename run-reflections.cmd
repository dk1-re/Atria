@echo off
setlocal
pushd "%~dp0" || exit /b 1
start "" "bin\Atria.exe" --config scenes\aurora.json --path deferred --gbuffer compact --reflections hybrid --taa
popd
