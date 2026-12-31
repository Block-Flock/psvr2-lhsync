# Copyright 2026, Block-Flock and contributors
# SPDX-License-Identifier: BSL-1.0
. "$PSScriptRoot\common.ps1"
if (Test-SteamVRRunning) { Stop-With 'SteamVR is running. Close it and try again.' }
$steamvr = Get-SteamVR
if ($steamvr) { & (Join-Path $steamvr 'bin\win64\vrpathreg.exe') removedriver $InstallDir }
if (Test-Path -LiteralPath $InstallDir) { Remove-Item -Recurse -Force -LiteralPath $InstallDir }
$scripts = Join-Path $AppDir 'scripts'
if (Test-Path -LiteralPath $scripts) { Remove-Item -Recurse -Force -LiteralPath $scripts }
if (Test-Path -LiteralPath $Shortcut) { Remove-Item -Force -LiteralPath $Shortcut }
Write-Host ''
Write-Host 'Removed.' -ForegroundColor Green
Write-Host "Logs and recordings are still in $DataDir"
Write-Host 'Delete that folder too if nobody needs them any more.'
