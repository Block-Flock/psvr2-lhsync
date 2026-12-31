# Copyright 2026, Block-Flock and contributors
# SPDX-License-Identifier: BSL-1.0
$ErrorActionPreference = 'Stop'
$DataDir = Join-Path $env:LOCALAPPDATA 'psvr2-lhsync'
$AppDir = Join-Path $env:LOCALAPPDATA 'Programs\psvr2-lhsync'
$InstallDir = Join-Path $AppDir 'psvr2_lhsync'
$Shortcut = Join-Path ([Environment]::GetFolderPath('Programs')) 'PSVR2 LHsync.lnk'

function Stop-With($text) {
    Write-Host ''
    Write-Host $text -ForegroundColor Red
    exit 1
}

function Get-VrPaths {
    $file = Join-Path $env:LOCALAPPDATA 'openvr\openvrpaths.vrpath'
    if (-not (Test-Path -LiteralPath $file)) { return $null }
    Get-Content -Raw -Encoding UTF8 -LiteralPath $file | ConvertFrom-Json
}

function Get-SteamVR {
    $paths = Get-VrPaths
    if ($paths) {
        foreach ($dir in @($paths.runtime)) {
            if ($dir -and (Test-Path -LiteralPath (Join-Path $dir 'bin\win64\vrpathreg.exe'))) { return $dir }
        }
    }
    return $null
}

function Test-SteamVRRunning {
    [bool](Get-Process -Name vrserver, vrmonitor -ErrorAction SilentlyContinue)
}

# Every driver folder SteamVR knows about.
function Get-DriverDirs {
    $dirs = @()
    $steamvr = Get-SteamVR
    if ($steamvr) {
        $dirs += Get-ChildItem -Directory -LiteralPath (Join-Path $steamvr 'drivers') -ErrorAction SilentlyContinue |
            ForEach-Object { $_.FullName }
    }
    $paths = Get-VrPaths
    if ($paths) { $dirs += @($paths.external_drivers) | Where-Object { $_ } }
    $dirs
}

function Show-OtherTools {
    foreach ($dir in Get-DriverDirs) {
        if ((Split-Path -Leaf $dir) -match 'spacecal|spacesync|questlhsync') {
            Write-Host "NOTE: found $(Split-Path -Leaf $dir). It moves the same devices, so turn it off: SteamVR > Settings > Startup / Shutdown > Manage Add-ons" -ForegroundColor Yellow
        }
    }
}

# Turns activateMultipleDrivers on in a steamvr.vrsettings, and leaves the rest as it is. Returns whether it is on.
function Enable-MultipleDrivers($file) {
    if (-not (Test-Path -LiteralPath $file)) { return $false }
    $text = [IO.File]::ReadAllText($file)
    $settings = $text | ConvertFrom-Json
    if ($settings.steamvr.activateMultipleDrivers -eq $true) { return $true }
    $key = '"activateMultipleDrivers"\s*:\s*(false|0)'
    $section = '"steamvr"\s*:\s*\{'
    if ($text -match $key) {
        $new = ([regex]$key).Replace($text, '"activateMultipleDrivers" : true', 1)
    } elseif ($text -match $section) {
        $comma = if (@($settings.steamvr.PSObject.Properties).Count -gt 0) { ',' } else { '' }
        $new = ([regex]$section).Replace($text, "`$0`r`n      `"activateMultipleDrivers`" : true$comma", 1)
    } else {
        $comma = if (@($settings.PSObject.Properties).Count -gt 0) { ',' } else { '' }
        $new = ([regex]'\{').Replace($text, "{`r`n   `"steamvr`" : {`r`n      `"activateMultipleDrivers`" : true`r`n   }$comma", 1)
    }
    if (($new | ConvertFrom-Json).steamvr.activateMultipleDrivers -ne $true) { return $false }
    Copy-Item -Force -LiteralPath $file -Destination "$file.before-psvr2-lhsync"
    [IO.File]::WriteAllText($file, $new) # UTF-8 without a mark, as SteamVR has it.
    return $true
}
