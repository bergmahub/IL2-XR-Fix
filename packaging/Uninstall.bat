@echo off
rem One line on purpose: this .bat may delete itself. It first leaves its own folder (so the folder can be removed),
rem and ends with "(goto)", which stops cmd without reading the (possibly deleted) file again.
cd /d "%TEMP%" & powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0Uninstall.ps1" & echo. & pause & (goto) 2>nul
