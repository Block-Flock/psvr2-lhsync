# Copyright 2026, Block-Flock and contributors
# SPDX-License-Identifier: BSL-1.0
. "$PSScriptRoot\common.ps1"
$from = Join-Path (Split-Path $PSScriptRoot) 'psvr2_lhsync'
if (-not (Test-Path -LiteralPath (Join-Path $from 'bin\win64\driver_psvr2_lhsync.dll'))) {
    Stop-With 'Files are missing. Unpack the whole zip first, then open "PSVR2 LHsync" in the unpacked folder.'
}
if ($from -eq $InstallDir) { Stop-With 'This is the installed one already.' }
$steamvr = Get-SteamVR
if (-not $steamvr) { Stop-With 'SteamVR was not found. Install it, start it once, and try again.' }
if (Test-SteamVRRunning) { Stop-With 'SteamVR is running. Close it and try again.' }

if (Test-Path -LiteralPath $InstallDir) { Remove-Item -Recurse -Force -LiteralPath $InstallDir }
New-Item -ItemType Directory -Force -Path (Split-Path $InstallDir) | Out-Null
Copy-Item -Recurse -LiteralPath $from -Destination $InstallDir
& (Join-Path $steamvr 'bin\win64\vrpathreg.exe') adddriver $InstallDir
if ($LASTEXITCODE -ne 0) { Stop-With "SteamVR's vrpathreg didn't accept the driver (code $LASTEXITCODE)." }

# The window, and a way to it from the Start menu.
$scripts = Join-Path $AppDir 'scripts'
if (Test-Path -LiteralPath $scripts) { Remove-Item -Recurse -Force -LiteralPath $scripts }
Copy-Item -Recurse -LiteralPath $PSScriptRoot -Destination $scripts
try {
    $link = (New-Object -ComObject WScript.Shell).CreateShortcut($Shortcut)
    $link.TargetPath = Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe'
    $link.Arguments = "-NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File `"$scripts\app.ps1`""
    $link.WorkingDirectory = $env:USERPROFILE
    $link.WindowStyle = 7
    $link.IconLocation = Join-Path $scripts 'app.ico'
    $link.Description = 'Lines base stations up with a PS VR2'
    $link.Save()
} catch { Write-Host "NOTE: no Start menu entry: $($_.Exception.Message)" }

# SteamVR only loads the headset's driver otherwise.
$multiple = $false
foreach ($config in @((Get-VrPaths).config) | Where-Object { $_ }) {
    $file = Join-Path $config 'steamvr.vrsettings'
    try { if (Enable-MultipleDrivers $file) { $multiple = $true } } catch { Write-Host "$file`: $($_.Exception.Message)" }
}

Write-Host ''
Write-Host 'Installed.' -ForegroundColor Green
if (-not $multiple) {
    Write-Host 'NOTE: could not change a SteamVR setting. Start SteamVR once, close it, and install again.' -ForegroundColor Yellow
}
if (-not (Get-DriverDirs | Where-Object { $_ -match 'playstation|PSVR|SteamVR_Plug-In' })) {
    Write-Host "NOTE: Sony's PS VR2 driver was not found. Install the PlayStation VR2 App from Steam." -ForegroundColor Yellow
}
Show-OtherTools
Write-Host 'Now start SteamVR.'
