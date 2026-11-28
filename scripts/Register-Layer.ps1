# Registers the IL2-XR-Fix OpenXR API layer as an implicit layer for the CURRENT USER only (HKCU).
# No admin rights needed. Nothing is written to HKLM or to the game folder.
#   powershell -ExecutionPolicy Bypass -File scripts\Register-Layer.ps1 [-Config Release|Debug]
param([ValidateSet('Release', 'Debug')][string]$Config = 'Release')

$ErrorActionPreference = 'Stop'
$LayerName = 'XR_APILAYER_NOVENDOR_il2_xr_fix'
$Key = 'HKCU:\Software\Khronos\OpenXR\1\ApiLayers\Implicit'
$Json = (Resolve-Path (Join-Path $PSScriptRoot "..\bin\$Config\$LayerName.json")).Path

if (-not (Test-Path (Join-Path (Split-Path $Json) "$LayerName.dll"))) {
    throw "DLL not found next to $Json. Build first (see docs/DEVELOPING.md)."
}
if (-not (Test-Path $Key)) { New-Item -Path $Key -Force | Out-Null }

# Remove stale registrations of this layer from other build folders (e.g. Debug vs Release).
$props = Get-ItemProperty -Path $Key
foreach ($p in $props.PSObject.Properties) {
    if ($p.Name -like "*\$LayerName.json" -and $p.Name -ne $Json) {
        Remove-ItemProperty -Path $Key -Name $p.Name
        Write-Host "Removed stale registration: $($p.Name)"
    }
}

# Per the OpenXR loader spec: DWORD 0 = enabled, non-zero = disabled.
New-ItemProperty -Path $Key -Name $Json -PropertyType DWord -Value 0 -Force | Out-Null
Write-Host "Registered (enabled): $Json"
Write-Host "Registry key: $Key"
Write-Host "Disable without unregistering: scripts\Set-LayerEnabled.ps1 -Off   |   Remove: scripts\Unregister-Layer.ps1"
