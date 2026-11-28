# IL2-XR-Fix installer: copies the layer to %LOCALAPPDATA%\Programs\IL2-XR-Fix and registers it as an implicit
# OpenXR API layer for the current Windows user only (HKCU). No admin rights needed. Safe to re-run (upgrade).
$ErrorActionPreference = 'Stop'

$LayerName = 'XR_APILAYER_NOVENDOR_il2_xr_fix'
$Key = 'HKCU:\Software\Khronos\OpenXR\1\ApiLayers\Implicit'
$Src = $PSScriptRoot
$Dest = Join-Path $env:LOCALAPPDATA 'Programs\IL2-XR-Fix'
$Json = Join-Path $Dest "$LayerName.json"

Write-Host 'IL2-XR-Fix installer'
Write-Host ''

foreach ($f in "$LayerName.dll", "$LayerName.json", 'settings.ini') {
    if (-not (Test-Path (Join-Path $Src $f))) {
        throw "'$f' is missing next to Install.ps1. Unzip the whole release zip first, then run Install.bat from the unzipped folder."
    }
}
if (Get-Process -Name 'Il-2' -ErrorAction SilentlyContinue) {
    throw 'IL-2 is running. Close the game, then run Install.bat again.'
}

New-Item -ItemType Directory -Force -Path $Dest | Out-Null
$files = "$LayerName.dll", "$LayerName.json", 'Install.bat', 'Install.ps1', 'Uninstall.bat', 'Uninstall.ps1', 'README.txt', 'LICENSE', 'THIRD_PARTY'
if ($Src -ne $Dest) {
    foreach ($f in $files) {
        $p = Join-Path $Src $f
        if (Test-Path $p) { Copy-Item -Path $p -Destination $Dest -Force }
    }
    # Keep the user's settings on upgrade.
    if (Test-Path (Join-Path $Dest 'settings.ini')) {
        Write-Host 'Kept your existing settings.ini.'
    } else {
        Copy-Item -Path (Join-Path $Src 'settings.ini') -Destination $Dest
    }
}
# Files from a downloaded zip carry the "from the internet" mark; clear it on the installed copies.
Get-ChildItem -Path $Dest -File | Unblock-File

if (-not (Test-Path $Key)) { New-Item -Path $Key -Force | Out-Null }
foreach ($p in (Get-ItemProperty -Path $Key).PSObject.Properties) {
    if ($p.Name -like "*\$LayerName.json" -and $p.Name -ne $Json) {
        Remove-ItemProperty -Path $Key -Name $p.Name
        Write-Host "Removed an older registration: $($p.Name)"
    }
}
# OpenXR loader convention: DWORD 0 = enabled.
New-ItemProperty -Path $Key -Name $Json -PropertyType DWord -Value 0 -Force | Out-Null

Write-Host ''
Write-Host "Installed to: $Dest"
Write-Host "Registered:   $Key"
Write-Host ''
Write-Host 'Reminder: IL-2 must run through OpenComposite (its openvr_api.dll in IL-2\bin\game, see README.txt step 1).'
Write-Host 'Start IL-2 in VR as usual. To check it is active, open:'
Write-Host "  $env:LOCALAPPDATA\$LayerName\${LayerName}_Il-2.log"
Write-Host "and look for 'fov_mode=equal_vertical reshapes the FOV given to the app'."
Write-Host "To remove: run Uninstall.bat (also in $Dest)."
