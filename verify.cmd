@echo off
setlocal EnableExtensions
pushd "%~dp0" || exit /b 1
if not exist "bin\Atria.exe" goto :fail
start "" /wait "bin\Atria.exe" --budget-check --out captures\budget
if errorlevel 1 goto :fail
start "" /wait "bin\Atria.exe" --config scenes\studio-next.json --scene 1 --memory-check --out captures\storage
if errorlevel 1 goto :fail
start "" /wait "bin\Atria.exe" --config scenes\studio-next.json --scene 1 --width 391 --height 219 --no-markers --draw mdi --path deferred --gbuffer compact --taa --rt neural --rt-angle 6 --reflections bvh --rt-stride 2 --adaptive --perf-bench --repeats 16 --out captures\perf
if errorlevel 1 goto :fail
start "" /wait "bin\Atria.exe" --config scenes\studio-next.json --scene 1 --rt-check --out captures\raycheck
if errorlevel 1 goto :fail
start "" /wait "bin\Atria.exe" --config scenes\studio-next.json --scene 3 --path deferred --gbuffer compact --sr-check --out captures\srcheck
if errorlevel 1 goto :fail
start "" /wait "bin\Atria.exe" --config scenes\studio-next.json --scene 1 --frame-bench --width 391 --height 219 --repeats 4 --time 1.25 --out captures\presets
if errorlevel 1 goto :fail
start "" /wait "bin\Atria.exe" --test-math --out captures\projection
if errorlevel 1 goto :fail
start "" /wait "bin\Atria.exe" --owner-check --out captures\ownership
if errorlevel 1 goto :fail
start "" /wait "bin\Atria.exe" --config scenes\studio.json --scene 2 --path deferred --gbuffer quality --width 389 --height 223 --validate --out captures\studio_quality
if errorlevel 1 goto :fail
start "" /wait "bin\Atria.exe" --config scenes\studio.json --scene 3 --path deferred --gbuffer compact --pruning compact --width 389 --height 223 --validate --out captures\studio_packed
if errorlevel 1 goto :fail
start "" /wait "bin\Atria.exe" --gpu-check --out captures\submission
if errorlevel 1 goto :fail
start "" /wait "bin\Atria.exe" --sun-check --out captures\sun
if errorlevel 1 goto :fail
start "" /wait "bin\Atria.exe" --reflection-check --out captures\reflections
if errorlevel 1 goto :fail
start "" /wait "bin\Atria.exe" --temporal-check --out captures\temporal
if errorlevel 1 goto :fail
start "" /wait "bin\Atria.exe" --msaa-check --out captures\msaa
if errorlevel 1 goto :fail
start "" /wait "bin\Atria.exe" --config scenes\studio.json --scene 2 --path deferred --gbuffer quality --samples 4 --msaa-lighting full --width 389 --height 223 --validate --out captures\studio_msaa_full
if errorlevel 1 goto :fail
start "" /wait "bin\Atria.exe" --config scenes\studio.json --scene 3 --path deferred --gbuffer compact --samples 4 --msaa-lighting adaptive --pruning compact --width 389 --height 223 --validate --out captures\studio_msaa_adaptive
if errorlevel 1 goto :fail
if not exist "assets\Sponza\Sponza.gltf" goto :studio
start "" /wait "bin\Atria.exe" --deferred-check --out captures\deferred-check
if errorlevel 1 goto :fail
start "" /wait "bin\Atria.exe" --test-scenes --out captures\scene_files
if errorlevel 1 goto :fail
start "" /wait "bin\Atria.exe" --tune-check --out captures\tuning
if errorlevel 1 goto :fail
start "" /wait "bin\Atria.exe" --paths-check --out captures\paths
if errorlevel 1 goto :fail
start "" /wait "bin\Atria.exe" --layer-check --out captures\layers
if errorlevel 1 goto :fail
start "" /wait "bin\Atria.exe" --shadow-check --out captures\shadows
if errorlevel 1 goto :fail
start "" /wait "bin\Atria.exe" --instances --out captures\instances
if errorlevel 1 goto :fail
start "" /wait "bin\Atria.exe" --config scenes\duet.json --validate --out captures\single
if errorlevel 1 goto :fail
start "" /wait "bin\Atria.exe" --validate --out captures\checks
if errorlevel 1 goto :fail
start "" /wait "bin\Atria.exe" --stability --out captures\stability
if errorlevel 1 goto :fail
start "" /wait "bin\Atria.exe" --ui-test --out captures\controls
if errorlevel 1 goto :fail
echo Validation passed. See the result folders under captures.
goto :success
:studio
start "" /wait "bin\Atria.exe" --config scenes\studio-duet.json --validate --out captures\single
if errorlevel 1 goto :fail
echo Studio validation passed. See the result folders under captures.
:success
popd
exit /b 0
:fail
echo Validation failed. Check atria.log in the relevant captures subfolder or run build.cmd.
popd
exit /b 1
