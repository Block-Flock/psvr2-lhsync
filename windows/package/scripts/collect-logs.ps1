# Copyright 2026, Block-Flock and contributors
# SPDX-License-Identifier: BSL-1.0
# Puts everything needed to find out what went wrong into one zip on the desktop. Sends nothing anywhere.
param([string]$Out = [Environment]::GetFolderPath('Desktop'))
. "$PSScriptRoot\common.ps1"
if (Test-SteamVRRunning) { Stop-With 'SteamVR is running. Close it first, so that the logs are complete, and try again.' }

$name = 'psvr2-lhsync-logs-' + (Get-Date -Format 'yyyyMMdd-HHmmss')
$tmp = Join-Path ([IO.Path]::GetTempPath()) $name
New-Item -ItemType Directory -Force -Path $tmp | Out-Null

# Takes names out of text.
function Hide-Names([string]$text) {
    foreach ($word in @($env:USERNAME, $env:COMPUTERNAME) | Where-Object { $_ -and $_.Length -ge 3 }) {
        $text = $text -replace [regex]::Escape($word), '<name>'
    }
    $text = $text -replace '(?i)([\\/]Users[\\/])[^\\/"\r\n]+', '$1<name>'
    $text = $text -replace '\b7656\d{13}\b', '<steam id>' -replace '\[U:1:\d+\]', '<steam id>'
    $text -replace '\bLHR-[0-9A-Fa-f]{8}\b', 'LHR-<serial>'
}

# The end of a text file, without names.
function Copy-Text($from, $to, [long]$most = 8MB) {
    if (-not (Test-Path -LiteralPath $from)) { return }
    $stream = [IO.File]::Open($from, 'Open', 'Read', 'ReadWrite')
    try {
        if ($stream.Length -gt $most) { [void]$stream.Seek(-$most, 'End') }
        $text = (New-Object IO.StreamReader($stream, [Text.Encoding]::UTF8)).ReadToEnd()
    } finally { $stream.Close() }
    [IO.File]::WriteAllText((Join-Path $tmp $to), (Hide-Names $text))
}

function Try-Get([scriptblock]$what) {
    try { & $what } catch { "failed: $($_.Exception.Message)" }
}

Write-Host 'Collecting...'
if (-not (Test-Path -LiteralPath $DataDir)) {
    Write-Host 'The add-on never ran, there are no logs of its own. Collecting the rest.' -ForegroundColor Yellow
} else {
    foreach ($file in 'psvr2-lhsync.log', 'psvr2-lhsync.old.log', 'status.txt') {
        Copy-Text (Join-Path $DataDir $file) $file
    }
    foreach ($kind in 'recording-*.txt', 'steamvr-*.txt') {
        Get-ChildItem -Path (Join-Path $DataDir 'recordings') -Filter $kind -ErrorAction SilentlyContinue |
            Sort-Object Name -Descending | Select-Object -First 2 | Copy-Item -Destination $tmp
    }
    $state = Join-Path $DataDir 'state'
    if (Test-Path -LiteralPath $state) { Copy-Item -Recurse -LiteralPath $state -Destination $tmp }
}

$paths = Get-VrPaths
$steamvr = Get-SteamVR
if ($paths) {
    foreach ($log in @($paths.log) | Where-Object { $_ }) {
        foreach ($file in 'vrserver.txt', 'vrserver.previous.txt') {
            Copy-Text (Join-Path $log $file) $file
        }
    }
}

$info = New-Object Collections.Generic.List[string]
$info.Add("Windows: $(Try-Get { $o = Get-CimInstance Win32_OperatingSystem; $o.Caption + ' ' + $o.Version })")
$info.Add("CPU: $(Try-Get { (Get-CimInstance Win32_Processor | Select-Object -First 1).Name })")
foreach ($gpu in @(Try-Get { Get-CimInstance Win32_VideoController | ForEach-Object { $_.Name + ', driver ' + $_.DriverVersion } })) {
    $info.Add("GPU: $gpu")
}
$info.Add("Code page: $([Text.Encoding]::Default.CodePage)")
$info.Add("SteamVR: $(if ($steamvr) { Try-Get { (Get-Content -LiteralPath (Join-Path $steamvr 'bin\version.txt') -TotalCount 1) } } else { 'not found' })")
$info.Add("Add-on installed: $(Test-Path -LiteralPath $InstallDir)")
$info.Add('')
$info.Add('SteamVR drivers:')
foreach ($dir in Get-DriverDirs) {
    $info.Add("  $dir")
    if ($dir -match 'lighthouse|playstation|SteamVR_Plug-In|PSVR|lhsync') {
        Get-ChildItem -Path (Join-Path $dir 'bin\win64') -Filter '*.dll' -ErrorAction SilentlyContinue | ForEach-Object {
            $hash = (Get-FileHash -Algorithm SHA256 -LiteralPath $_.FullName).Hash.Substring(0, 16)
            $info.Add("      $($_.Name)  $($_.Length) bytes  version $($_.VersionInfo.FileVersion)  sha256 $hash")
        }
    }
}
$info.Add('')
$info.Add('SteamVR settings:')
foreach ($config in @(if ($paths) { $paths.config }) | Where-Object { $_ }) {
    $file = Join-Path $config 'steamvr.vrsettings'
    if (-not (Test-Path -LiteralPath $file)) { continue }
    Try-Get {
        $settings = Get-Content -Raw -Encoding UTF8 -LiteralPath $file | ConvertFrom-Json
        $info.Add("  activateMultipleDrivers: $($settings.steamvr.activateMultipleDrivers)")
        foreach ($section in $settings.PSObject.Properties | Where-Object { $_.Name -like 'driver_*' }) {
            foreach ($key in 'enable', 'blocked_by_safe_mode') {
                if ($null -ne $section.Value.$key) { $info.Add("  $($section.Name) $key`: $($section.Value.$key)") }
            }
        }
    } | ForEach-Object { $info.Add("  $_") }
}
[IO.File]::WriteAllText((Join-Path $tmp 'system.txt'), (Hide-Names ($info -join "`r`n")))

$zip = Join-Path $Out "$name.zip"
Add-Type -AssemblyName System.IO.Compression.FileSystem
[IO.Compression.ZipFile]::CreateFromDirectory($tmp, $zip)
Remove-Item -Recurse -Force -LiteralPath $tmp
Write-Host ''
Write-Host ("Done: {0} ({1:n1} MB)" -f $zip, ((Get-Item -LiteralPath $zip).Length / 1MB)) -ForegroundColor Green
Write-Host 'Nothing was sent. Please send this file privately to whoever asked you to test.'
