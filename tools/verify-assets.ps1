# Verify resources, dependencies, GLSL, Vulkan sources and both trained networks offline.
param([switch]$Studio)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$records=Import-Csv -LiteralPath (Join-Path $PSScriptRoot 'assets.csv')
if ($Studio) {
    $records=@($records | Where-Object { -not $_.path.StartsWith('assets/Sponza/') })
}
$bad=0
foreach($record in $records) {
    $path=Join-Path $root $record.path
    if (-not (Test-Path -LiteralPath $path -PathType Leaf) -or
        (Get-FileHash -Algorithm SHA256 -LiteralPath $path).Hash -ne $record.sha256) {
        Write-Warning ("Missing or modified: "+$record.path)
        $bad++
    }
}
if ($bad -gt 0) {throw "Failed checks: $bad"}
Write-Output ("PASS "+$records.Count+" files")
