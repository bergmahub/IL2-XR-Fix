# Removes every HKCU registration of the IL2-XR-Fix layer (any build folder). Leaves the files on disk.
#   powershell -ExecutionPolicy Bypass -File scripts\Unregister-Layer.ps1
$ErrorActionPreference = 'Stop'
$LayerName = 'XR_APILAYER_NOVENDOR_il2_xr_fix'
$Key = 'HKCU:\Software\Khronos\OpenXR\1\ApiLayers\Implicit'

if (-not (Test-Path $Key)) { Write-Host 'Nothing registered.'; return }
$removed = 0
foreach ($p in (Get-ItemProperty -Path $Key).PSObject.Properties) {
    if ($p.Name -like "*\$LayerName.json") {
        Remove-ItemProperty -Path $Key -Name $p.Name
        Write-Host "Removed: $($p.Name)"
        $removed++
    }
}
if ($removed -eq 0) { Write-Host 'Nothing registered.' }
