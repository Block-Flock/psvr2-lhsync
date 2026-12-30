# Copyright 2026, Block-Flock and contributors
# SPDX-License-Identifier: BSL-1.0
$ErrorActionPreference = 'Stop'
$DataDir = Join-Path $env:LOCALAPPDATA 'psvr2-lhsync'
$InstallDir = Join-Path $env:LOCALAPPDATA 'Programs\psvr2-lhsync\psvr2_lhsync'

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
            Write-Host "NOTE: found $(Split-Path -Leaf $dir). It moves the same devices, so turn it off for the test:" -ForegroundColor Yellow
            Write-Host '      SteamVR > Settings > Startup / Shutdown > Manage Add-ons' -ForegroundColor Yellow
        }
    }
}
