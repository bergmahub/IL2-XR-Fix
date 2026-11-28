# On/off switch: flips the HKCU registry DWORD (0 = on, 1 = off) without unregistering.
# The OpenXR loader then skips the layer entirely when off.
#   powershell -ExecutionPolicy Bypass -File scripts\Set-LayerEnabled.ps1 -On
#   powershell -ExecutionPolicy Bypass -File scripts\Set-LayerEnabled.ps1 -Off
#   powershell -ExecutionPolicy Bypass -File scripts\Set-LayerEnabled.ps1          (show status)
param([switch]$On, [switch]$Off)

$ErrorActionPreference = 'Stop'
$LayerName = 'XR_APILAYER_NOVENDOR_il2_xr_fix'
$Key = 'HKCU:\Software\Khronos\OpenXR\1\ApiLayers\Implicit'

$entries = @()
if (Test-Path $Key) {
    $entries = (Get-ItemProperty -Path $Key).PSObject.Properties | Where-Object { $_.Name -like "*\$LayerName.json" }
}
if (-not $entries) { Write-Host 'Layer is not registered. Run scripts\Register-Layer.ps1 first.'; return }

foreach ($e in $entries) {
    if ($On) { Set-ItemProperty -Path $Key -Name $e.Name -Value 0 -Type DWord }
    elseif ($Off) { Set-ItemProperty -Path $Key -Name $e.Name -Value 1 -Type DWord }
    $v = (Get-ItemProperty -Path $Key -Name $e.Name).($e.Name)
    Write-Host ("{0}: {1}" -f $(if ($v -eq 0) { 'ON ' } else { 'OFF' }), $e.Name)
}
