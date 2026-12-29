@echo off
setlocal EnableExtensions
pushd "%~dp0" || exit /b 1
if not exist "bin\AtriaVk.exe" goto :fail
"bin\AtriaVk.exe" --width 1280 --height 720 --wide --frames 96 --out "captures\vulkan"
if errorlevel 1 goto :fail
echo Vulkan comparison saved to captures\vulkan
popd
exit /b 0
:fail
echo Vulkan test failed. Check the driver and the output above.
popd
exit /b 1
