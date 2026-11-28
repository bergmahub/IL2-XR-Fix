# IL2-XR-Fix uninstaller: removes the HKCU registration(s) of the layer and the installed files.
# The log folder (%LOCALAPPDATA%\XR_APILAYER_NOVENDOR_il2_xr_fix) is left in place; delete it by hand if you like.
$ErrorActionPreference = 'Stop'

$LayerName = 'XR_APILAYER_NOVENDOR_il2_xr_fix'
$Key = 'HKCU:\Software\Khronos\OpenXR\1\ApiLayers\Implicit'
$Dest = Join-Path $env:LOCALAPPDATA 'Programs\IL2-XR-Fix'

Write-Host 'IL2-XR-Fix uninstaller'
Write-Host ''

if (Get-Process -Name 'Il-2' -ErrorAction SilentlyContinue) {
    throw 'IL-2 is running. Close the game, then run Uninstall.bat again.'
}

$removed = 0
if (Test-Path $Key) {
    foreach ($p in (Get-ItemProperty -Path $Key).PSObject.Properties) {
        if ($p.Name -like "*\$LayerName.json") {
            Remove-ItemProperty -Path $Key -Name $p.Name
            Write-Host "Unregistered: $($p.Name)"
            $removed++
        }
    }
}
if ($removed -eq 0) { Write-Host 'No registration found.' }

if (Test-Path $Dest) {
    Get-ChildItem -Path $Dest -Force | Remove-Item -Recurse -Force -ErrorAction SilentlyContinue
    try {
        Remove-Item -Path $Dest -Force -ErrorAction Stop
        Write-Host "Removed: $Dest"
    } catch {
        # e.g. an Explorer window or a console is still inside the folder; the layer is already unregistered.
        $left = @(Get-ChildItem -Path $Dest -Force -ErrorAction SilentlyContinue).Count
        Write-Host "Removed the files, but the folder is in use and was left behind ($left item(s) remain): $Dest"
        Write-Host 'You can delete it by hand later; the layer is already unregistered.'
    }
}

Write-Host ''
Write-Host 'IL2-XR-Fix is uninstalled. IL-2 will run without it from the next launch.'
Write-Host "Logs (if any) are still in $env:LOCALAPPDATA\$LayerName"
