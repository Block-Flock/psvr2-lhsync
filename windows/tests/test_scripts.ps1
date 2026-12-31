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
$env:VRPATHREG_CALLS = "$root\vrpathreg-calls.txt"
$failed = 0
function Check($ok, $what) {
    if ($ok) { Write-Host "ok: $what" } else { Write-Host "FAILED: $what"; $script:failed++ }
}
# The way the window does it.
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

    # The window, and pictures of it to look at.
    $pictures = Join-Path $here 'pictures'
    New-Item -ItemType Directory -Force $pictures | Out-Null
    function Window-Is($name, $status, $want, [string[]]$more) {
        if ($null -ne $status) { [IO.File]::WriteAllText("$data\status.txt", ($status -join "`r`n") + "`r`n") }
        Run app (@('-Picture', "$pictures\$name.png") + $more)
        Check ($code -eq 0 -and $text -match "(?m)^title: $want" -and (Test-Path "$pictures\$name.png")) "window: $name"
    }
    $lines = 'psvr2-lhsync v9.9.9 123456789', '', '[ok]   Sony''s driver found: driver_playstation_vr2.dll through WinUSB',
        '[ok]   Headset sends its motion', '[ok]   Headset tracks itself', '[ok]   Headset''s cameras report lights',
        '[ok]   Camera calibration known', '[ok]   SteamVR''s space understood (move your head about, slowly)',
        '[ok]   Base stations: 2 (2 or more needed)', '[ok]   Lighthouse controllers and trackers: 2'
    $open = '[..]   Aligned (look around the room, at every base station)'
    Remove-Item -Force "$data\status.txt", "$data\realign" -ErrorAction SilentlyContinue
    Window-Is 'ready' $null 'Ready for SteamVR'
    Window-Is 'starting' ($lines[0..3] + ($lines[4..9] -replace '\[ok\]', '[..]') + $open) 'Getting ready'
    Window-Is 'searching' ($lines + $open) 'Lining up\.\.\.'
    Window-Is 'restart' (@($lines[0], '', '[!!]   Close SteamVR and start it again once, a setting was changed') + $lines[2..9]) 'Restart SteamVR once'
    Window-Is 'stopped' (@('SteamVR is not running. This is how it was before it stopped:', '') + $lines + '[ok]   ALIGNED') 'Ready for SteamVR' @('-Press', 'main')
    Check (-not (Test-Path "$data\realign")) 'no realigning without SteamVR'
    Window-Is 'aligned' ($lines + '[ok]   ALIGNED') 'Lined up' @('-Press', 'main')
    Check ($text -match 'PS VR2 driver found' -and $text -match 'Headset recognized' -and
        $text -match 'Base stations: 2 \(at least 2 needed\)' -and $text -notmatch 'calibration|space') 'in plain words'
    Check (Test-Path "$data\realign") 'the button asks to line up again'

    # Logs with the button.
    Remove-Item "$root\out\*.zip"
    Window-Is 'logs' $null 'Logs saved' @('-Press', 'logs', '-LogsTo', "$root\out")
    Check (@(Get-ChildItem "$root\out\*.zip").Count -eq 1) 'the button saves logs'

    # An update: another DLL in the package than the installed one.
    Add-Content -LiteralPath "$dir\bin\win64\driver_psvr2_lhsync.dll" 'older'
    Window-Is 'update' $null 'There is an update'
    Window-Is 'updated' $null 'Installed' @('-Press', 'main')
    $same = (Get-FileHash "$dir\bin\win64\driver_psvr2_lhsync.dll").Hash -eq (Get-FileHash "$Package\psvr2_lhsync\bin\win64\driver_psvr2_lhsync.dll").Hash
    Check $same 'the button updates'

    # The one in the Start menu runs from where it was installed.
    $link = (New-Object -ComObject WScript.Shell).CreateShortcut((Join-Path ([Environment]::GetFolderPath('Programs')) 'PSVR2 LHsync.lnk'))
    Check ($link.Arguments -match [regex]::Escape("$root\Local\Programs\psvr2-lhsync\scripts\app.ps1")) 'it is in the Start menu'
    $output = & powershell -NoProfile -ExecutionPolicy Bypass -File "$root\Local\Programs\psvr2-lhsync\scripts\app.ps1" -Picture "$pictures\removed.png" -Press remove 2>&1 | Out-String
    Write-Host $output
    Check ($output -match '(?m)^title: Removed') 'window: uninstall'
    Check (-not (Test-Path $dir) -and -not (Test-Path "$root\Local\Programs\psvr2-lhsync\scripts") -and (Test-Path $data)) 'the button uninstalls'
    Check (-not (Test-Path $link.FullName)) 'also from the Start menu'
    Check ((Get-Content "$root\vrpathreg-calls.txt" -Tail 1) -eq "removedriver|$dir") 'SteamVR was told that, too'

    # And from nothing, as new people do.
    Window-Is 'new' $null 'Not installed yet'
    Window-Is 'installed' $null 'Installed' @('-Press', 'main')
    Check (Test-Path "$dir\bin\win64\driver_psvr2_lhsync.dll") 'the button installs'

    # What a double click runs.
    Copy-Item "$Package\PSVR2 LHsync.bat" "$root\out\"
    $output = 'x' | & cmd /c "`"$root\out\PSVR2 LHsync.bat`"" 2>&1 | Out-String
    Check ($output -match 'Unpack the whole zip') 'a double click inside of the zip is explained'

    Run uninstall
    Check ($code -eq 0 -and -not (Test-Path $dir) -and (Test-Path $data)) 'uninstall'
    Check ((Get-Content "$root\vrpathreg-calls.txt" -Tail 1) -eq "removedriver|$dir") 'SteamVR was told that, too'
} finally {
    Pop-Location
    $env:LOCALAPPDATA = $old
    Remove-Item -Recurse -Force $root -ErrorAction SilentlyContinue
}
exit $failed
