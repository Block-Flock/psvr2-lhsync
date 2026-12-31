# Copyright 2026, Block-Flock and contributors
# SPDX-License-Identifier: BSL-1.0
# Runs the scripts of the package with a made up SteamVR. test_scripts.ps1 <package folder> <fake vrpathreg.exe>
param([string]$Package, [string]$VrPathReg)
$ErrorActionPreference = 'Stop'
$Package = (Resolve-Path $Package).Path
$VrPathReg = (Resolve-Path $VrPathReg).Path
$root = Join-Path ([IO.Path]::GetTempPath()) "lhsync scripts $PID"
$old = $env:LOCALAPPDATA
$env:LOCALAPPDATA = "$root\Local"
$failed = 0
function Check($ok, $what) {
    if ($ok) { Write-Host "ok: $what" } else { Write-Host "FAILED: $what"; $script:failed++ }
}
# The way the .bat files do it.
function Run($script, [string[]]$more) {
    $output = & powershell -NoProfile -ExecutionPolicy Bypass -File "$Package\scripts\$script.ps1" @more 2>&1 | Out-String
    Write-Host $output
    $script:text = $output
    $script:code = $LASTEXITCODE
}
New-Item -ItemType Directory -Force "$root\Local\openvr", "$root\out" | Out-Null
$here = (Get-Location).Path
Push-Location $root
try {
    Run install
    Check ($code -eq 1 -and $text -match 'SteamVR was not found') 'install without SteamVR says so'

    New-Item -ItemType Directory -Force "$root\SteamVR\bin\win64", "$root\SteamVR\drivers\lighthouse\bin\win64",
        "$root\SteamVR\drivers\01spacecalibrator", "$root\logs", "$root\config" | Out-Null
    Copy-Item $VrPathReg "$root\SteamVR\bin\win64\vrpathreg.exe"
    Copy-Item $VrPathReg "$root\SteamVR\drivers\lighthouse\bin\win64\driver_lighthouse.dll"
    '2.9.9' | Set-Content "$root\SteamVR\bin\version.txt"
    @{ runtime = @("$root\SteamVR"); log = @("$root\logs"); config = @("$root\config"); external_drivers = $null } |
        ConvertTo-Json | Set-Content -Encoding UTF8 "$root\Local\openvr\openvrpaths.vrpath"
    "opened C:\Users\Some Body\x for $env:USERNAME, LHR-12345678, LHB-1234ABCD, 76561190000000000" |
        Set-Content "$root\logs\vrserver.txt"
    '{"steamvr": {"activateMultipleDrivers": false}, "driver_psvr2_lhsync": {"blocked_by_safe_mode": true}}' |
        Set-Content "$root\config\steamvr.vrsettings"

    # The setting, in all the ways the file may look.
    . "$Package\scripts\common.ps1"
    $texts = '{}', '{"steamvr": {}}', '{ "a": {"b": 1} }', '{"steamvr" : { "x" : 1, "activateMultipleDrivers" : false }, "k": 2}',
        "{`r`n   `"steamvr`" : {`r`n      `"installID`" : `"1`"`r`n   },`r`n   `"other`" : { `"y`" : 5 }`r`n}"
    foreach ($text in $texts) {
        [IO.File]::WriteAllText("$root\s.vrsettings", $text)
        $on = Enable-MultipleDrivers "$root\s.vrsettings"
        $before = $text | ConvertFrom-Json
        $after = [IO.File]::ReadAllText("$root\s.vrsettings") | ConvertFrom-Json
        $kept = "$($after.a.b) $($after.k) $($after.steamvr.x) $($after.steamvr.installID) $($after.other.y)" -eq
            "$($before.a.b) $($before.k) $($before.steamvr.x) $($before.steamvr.installID) $($before.other.y)"
        Check ($on -and $after.steamvr.activateMultipleDrivers -eq $true -and $kept) "more than one driver: $text"
    }
    [IO.File]::WriteAllText("$root\s.vrsettings", 'not json')
    $on = try { Enable-MultipleDrivers "$root\s.vrsettings" } catch { $false }
    Check (-not $on -and [IO.File]::ReadAllText("$root\s.vrsettings") -eq 'not json') 'a broken file is left alone'

    Run install
    $dir = "$root\Local\Programs\psvr2-lhsync\psvr2_lhsync"
    Check ($code -eq 0) 'install'
    Check (Test-Path "$dir\bin\win64\driver_psvr2_lhsync.dll") 'the add-on is in its place'
    Check (Test-Path "$dir\driver.vrdrivermanifest") 'and its manifest'
    Check ((Get-Content "$root\vrpathreg-calls.txt" -Tail 1) -eq "adddriver|$dir") 'SteamVR was told'
    Check ($text -match 'spacecalibrator') 'Space Calibrator is pointed out'
    Run install
    Check ($code -eq 0 -and -not (Test-Path "$dir\psvr2_lhsync")) 'install again'

    Run collect-logs @('-Out', "$root\out")
    Check ($code -eq 0 -and @(Get-ChildItem "$root\out\*.zip").Count -eq 1) 'logs without a run'
    Remove-Item "$root\out\*.zip"

    $data = "$root\Local\psvr2-lhsync"
    New-Item -ItemType Directory -Force "$data\recordings", "$data\state" | Out-Null
    'log' | Set-Content "$data\psvr2-lhsync.log"
    'x' | Set-Content "$data\state\calibration.bin"
    1..3 | ForEach-Object { "r$_" | Set-Content "$data\recordings\recording-2026010$_-000000.txt" }
    Run collect-logs @('-Out', "$root\out")
    Check ($code -eq 0) 'logs after a run'
    Expand-Archive (Get-ChildItem "$root\out\*.zip")[0].FullName "$root\unpacked"
    $names = Get-ChildItem -Recurse -File "$root\unpacked" | ForEach-Object { $_.Name }
    foreach ($want in 'psvr2-lhsync.log', 'vrserver.txt', 'system.txt', 'calibration.bin', 'recording-20260103-000000.txt') {
        Check ($names -contains $want) "the zip has $want"
    }
    Check (-not ($names -contains 'recording-20260101-000000.txt')) 'but no old recordings'
    $log = Get-Content -Raw "$root\unpacked\vrserver.txt"
    Write-Host $log
    Check ($log -notmatch 'Some Body|12345678|76561190' -and $log -notmatch [regex]::Escape($env:USERNAME)) 'names are taken out'
    Check ($log -match 'LHB-1234ABCD') 'but not those of base stations'
    $system = Get-Content -Raw "$root\unpacked\system.txt"
    Write-Host $system
    Check ($system -match 'SteamVR: 2.9.9' -and $system -match 'driver_lighthouse.dll' -and
        $system -match 'activateMultipleDrivers: True' -and $system -match 'blocked_by_safe_mode: True') 'system.txt is complete'

    # The status window, and pictures of it to look at.
    $pictures = Join-Path $here 'pictures'
    New-Item -ItemType Directory -Force $pictures | Out-Null
    function Status-Is($name, $status, $want, [string[]]$more) {
        if ($null -ne $status) { [IO.File]::WriteAllText("$data\status.txt", ($status -join "`r`n") + "`r`n") }
        Run status (@('-Picture', "$pictures\$name.png") + $more)
        Check ($code -eq 0 -and $text -match $want -and (Test-Path "$pictures\$name.png")) "status window: $name"
    }
    $lines = 'psvr2-lhsync v9.9.9 123456789', '', '[ok]   Sony''s driver found: driver_playstation_vr2.dll through WinUSB',
        '[ok]   Headset sends its motion', '[ok]   Headset tracks itself', '[ok]   Headset''s cameras report lights',
        '[ok]   Camera calibration known', '[ok]   SteamVR''s space understood (move your head about, slowly)',
        '[ok]   Base stations: 2 (2 or more needed)', '[ok]   Lighthouse controllers and trackers: 2'
    Remove-Item -Force "$data\status.txt", "$data\realign" -ErrorAction SilentlyContinue
    Status-Is 'nothing' $null 'SteamVR is not running \| Nothing yet'
    Status-Is 'starting' ($lines[0..3] + ($lines[4..9] -replace 'ok', '..') + '[..]   Aligned (look around the room, at every base station)') 'Getting ready'
    Status-Is 'searching' ($lines + '[..]   Aligned (look around the room, at every base station)') 'Lining up\.\.\.'
    Status-Is 'restart' (@($lines[0], '', '[!!]   Close SteamVR and start it again once, a setting was changed') + $lines[2..9]) 'Restart SteamVR once'
    Status-Is 'stopped' (@('SteamVR is not running. This is how it was before it stopped:', '') + $lines + '[ok]   ALIGNED') 'SteamVR is not running \| Start SteamVR' @('-Press')
    Check (-not (Test-Path "$data\realign")) 'no realigning without SteamVR'
    Status-Is 'aligned' ($lines + '[ok]   ALIGNED') '^\s*Lined up \|' @('-Press')
    Check (Test-Path "$data\realign") 'the button asks to line up again'

    Run uninstall
    Check ($code -eq 0 -and -not (Test-Path $dir) -and (Test-Path $data)) 'uninstall'
    Check ((Get-Content "$root\vrpathreg-calls.txt" -Tail 1) -eq "removedriver|$dir") 'SteamVR was told that, too'
} finally {
    Pop-Location
    $env:LOCALAPPDATA = $old
    Remove-Item -Recurse -Force $root -ErrorAction SilentlyContinue
}
exit $failed
