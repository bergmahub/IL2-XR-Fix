# Builds the player-facing release zip from an existing Release build:
#   dist\IL2-XR-Fix-<version>\...  and  dist\IL2-XR-Fix-<version>.zip  (+ .sha256)
# Usage (after building, see docs/DEVELOPING.md):
#   powershell -ExecutionPolicy Bypass -File scripts\Package-Release.ps1 [-Version 1.0.0]
param([string]$Version)

$ErrorActionPreference = 'Stop'
$Root = Resolve-Path (Join-Path $PSScriptRoot '..')
$LayerName = 'XR_APILAYER_NOVENDOR_il2_xr_fix'
$Bin = Join-Path $Root 'bin\Release'

if (-not $Version) {
    $m = Select-String -Path (Join-Path $Root 'layer\layer.h') -Pattern 'VersionString = "([^"]+)"'
    if (-not $m) { throw 'Could not read VersionString from layer\layer.h; pass -Version.' }
    $Version = $m.Matches[0].Groups[1].Value
}

foreach ($f in "$LayerName.dll", "$LayerName.json") {
    if (-not (Test-Path (Join-Path $Bin $f))) { throw "Missing $Bin\$f. Build the Release configuration first." }
}

$Name = "IL2-XR-Fix-$Version"
$Dist = Join-Path $Root 'dist'
$Stage = Join-Path $Dist $Name
$Zip = Join-Path $Dist "$Name.zip"
if (Test-Path $Stage) { Remove-Item -Recurse -Force $Stage }
if (Test-Path $Zip) { Remove-Item -Force $Zip }
New-Item -ItemType Directory -Force -Path $Stage | Out-Null

Copy-Item (Join-Path $Bin "$LayerName.dll"), (Join-Path $Bin "$LayerName.json") $Stage
# Release defaults (fov_mode=A, light logging) -- not the developer's bin\Release\settings.ini.
Copy-Item (Join-Path $Root 'packaging\*') $Stage
Copy-Item (Join-Path $Root 'LICENSE'), (Join-Path $Root 'THIRD_PARTY') $Stage

Compress-Archive -Path (Join-Path $Stage '*') -DestinationPath $Zip
$hash = (Get-FileHash -Algorithm SHA256 $Zip).Hash.ToLower()
"$hash  $Name.zip" | Set-Content -Encoding ascii (Join-Path $Dist "$Name.zip.sha256")

Write-Host "Created $Zip"
Write-Host "SHA256  $hash"
Get-ChildItem $Stage | Select-Object Name, Length | Format-Table -AutoSize | Out-String | Write-Host
