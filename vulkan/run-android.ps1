<#
.SYNOPSIS
Build the headless Atria Vulkan comparison with an installed Android NDK.
.EXAMPLE
.\run-android.ps1 -Ndk 'D:\Android\Sdk\ndk\27.2.12479018'
.EXAMPLE
.\run-android.ps1 -Run -Serial DEVICE_SERIAL -Width 1280 -Height 720 -Frames 96 -Wide
#>
[CmdletBinding()]
param(
    [string]$Ndk = $env:ANDROID_NDK_HOME,
    [string]$CMake = 'cmake',
    [string]$Ninja = 'ninja',
    [string]$Adb = 'adb',
    [ValidatePattern('^[A-Za-z0-9._:-]+$')][string]$Serial,
    [ValidateRange(96,4096)][int]$Width = 1280,
    [ValidateRange(64,4096)][int]$Height = 720,
    [ValidateRange(2,4096)][int]$Frames = 96,
    [switch]$Wide,
    [switch]$Run
)
$ErrorActionPreference = 'Stop'
if ($Width*$Height -gt 9000000) { throw 'Choose at most 9 million pixels.' }
if (-not $Ndk) { $Ndk = $env:ANDROID_NDK_ROOT }
if (-not $Ndk) { throw 'Set ANDROID_NDK_HOME or specify -Ndk.' }
$toolchain = Join-Path $Ndk 'build/cmake/android.toolchain.cmake'
if (-not (Test-Path -LiteralPath $toolchain -PathType Leaf)) { throw "Missing $toolchain" }
$toolchain = (Resolve-Path -LiteralPath $toolchain).Path
$source = $PSScriptRoot
$root = Split-Path -Parent $source
$build = Join-Path $root 'build/android-arm64'
function Invoke-AtriaProgram {
    param([string]$Executable, [string[]]$Arguments)
    & $Executable @Arguments
    if ($LASTEXITCODE -ne 0) { throw "Command failed ($LASTEXITCODE) $Executable" }
}
$generator = (Get-Command -Name $Ninja -CommandType Application -ErrorAction Stop | Select-Object -First 1).Source
Invoke-AtriaProgram $CMake @('-S',$source,'-B',$build,'-G','Ninja',
    "-DCMAKE_TOOLCHAIN_FILE=$toolchain", "-DCMAKE_MAKE_PROGRAM=$generator",
    '-DCMAKE_BUILD_TYPE=Release','-DANDROID_ABI=arm64-v8a','-DANDROID_PLATFORM=android-26',
    '-DANDROID_STL=c++_static')
Invoke-AtriaProgram $CMake @('--build',$build,'--target','AtriaVk','--parallel','4')
$binary = Join-Path $build 'AtriaVk'
if (-not (Test-Path -LiteralPath $binary -PathType Leaf)) { throw 'Missing arm64 executable.' }
if (-not $Run) { Write-Output "Built $binary. Pass -Run to measure a connected device."; return }
$targetArgs = @()
if ($Serial) { $targetArgs = @('-s',$Serial) }
function Invoke-AtriaDevice {
    param([string[]]$Arguments)
    Invoke-AtriaProgram $Adb ($targetArgs+$Arguments)
}
Invoke-AtriaDevice @('get-state')
$uid = [guid]::NewGuid().ToString('N')
$remote = "/data/local/tmp/atria-$uid"
$destination = Join-Path $root "captures/android-$uid"
New-Item -ItemType Directory -Path $destination -Force | Out-Null
Invoke-AtriaDevice @('shell','mkdir',$remote)
Write-Output "Device output directory $remote"
Invoke-AtriaDevice @('push',$binary,"$remote/AtriaVk")
Invoke-AtriaDevice @('shell','chmod','700',"$remote/AtriaVk")
$runArgs = @('shell',"$remote/AtriaVk",'--out',"$remote/results",'--width',"$Width",
             '--height',"$Height",'--frames',"$Frames")
if ($Wide) { $runArgs += '--wide' }
Invoke-AtriaDevice $runArgs
Invoke-AtriaDevice @('pull',"$remote/results/.",$destination)
$report = Join-Path $destination 'subpasses.csv'
$rows = @(Import-Csv -LiteralPath $report)
$expected = if ($Wide) { 4 } else { 2 }
if ($rows.Count -ne $expected) { throw "Incomplete device report in $destination" }
# Delete only known files from the unique directory created by this run, after
# a successful pull. Unexpected files and failed runs remain for inspection.
$files = @('subpasses.csv','samples.csv','device.txt','rgba8-split.png','rgba8-subpasses.png')
if ($Wide) { $files += @('rgba16f-split.png','rgba16f-subpasses.png') }
foreach ($file in $files) {
    if ((Get-Item -LiteralPath (Join-Path $destination $file)).Length -eq 0) { throw "Empty $file" }
}
foreach ($file in $files) { Invoke-AtriaDevice @('shell','rm',"$remote/results/$file") }
Invoke-AtriaDevice @('shell','rm',"$remote/AtriaVk")
Invoke-AtriaDevice @('shell','rmdir',"$remote/results",$remote)
Write-Output "Device reports and image pairs saved in $destination"
