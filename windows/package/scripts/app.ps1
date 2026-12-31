# Copyright 2026, Block-Flock and contributors
# SPDX-License-Identifier: BSL-1.0
# The window: installs, shows how it is going, lines up again, saves logs and uninstalls.
# For tests: -Press presses a button and waits, -Picture saves what the window looks like and ends.
param([string]$Picture = '', [string]$Press = '', [string]$LogsTo = '')
. "$PSScriptRoot\common.ps1"
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
[Windows.Forms.Application]::EnableVisualStyles()

$name = 'PSVR2 LHsync'
$statusFile = Join-Path $DataDir 'status.txt'
$askFile = Join-Path $DataDir 'realign'
$package = Join-Path (Split-Path $PSScriptRoot) 'psvr2_lhsync'
$fromPackage = $package -ne $InstallDir # Else this is the installed one.
$dll = 'bin\win64\driver_psvr2_lhsync.dll'

$back = [Drawing.Color]::FromArgb(24, 26, 32)
$panel = [Drawing.Color]::FromArgb(36, 39, 48)
$text = [Drawing.Color]::FromArgb(235, 237, 242)
$dim = [Drawing.Color]::FromArgb(160, 166, 180)
$green = [Drawing.Color]::FromArgb(88, 204, 128)
$amber = [Drawing.Color]::FromArgb(245, 184, 76)
$red = [Drawing.Color]::FromArgb(240, 100, 95)
$grey = [Drawing.Color]::FromArgb(120, 126, 140)
$blue = [Drawing.Color]::FromArgb(70, 110, 230)

$script:askedAt = [DateTime]::MinValue
$script:job = $null     # The script that runs, if any.
$script:message = $null # What to show about the last one.
$script:have = ''       # no, old or yes: whether it is installed.

function New-Label($x, $y, $w, $h, $size, $color, $style = 'Regular') {
    $l = New-Object Windows.Forms.Label
    $l.SetBounds($x, $y, $w, $h)
    $l.Font = New-Object Drawing.Font('Segoe UI', $size, [Drawing.FontStyle]$style)
    $l.ForeColor = $color
    $l.UseMnemonic = $false
    $l
}

function New-Button($x, $w, $caption, $color) {
    $b = New-Object Windows.Forms.Button
    $b.SetBounds($x, 404, $w, 40)
    $b.Text = $caption
    $b.Font = New-Object Drawing.Font('Segoe UI', 10.5, [Drawing.FontStyle]::Bold)
    $b.FlatStyle = 'Flat'
    $b.FlatAppearance.BorderSize = 0
    $b.BackColor = $color
    $b.ForeColor = [Drawing.Color]::White
    $b.TabStop = $false
    # Windows writes on disabled buttons in black, which can't be read here.
    $b.Add_Paint({
        param($sender, $e)
        if ($sender.Enabled) { return }
        $e.Graphics.Clear($sender.BackColor)
        [Windows.Forms.TextRenderer]::DrawText($e.Graphics, $sender.Text, $sender.Font, $sender.ClientRectangle, $grey,
            [Windows.Forms.TextFormatFlags]'HorizontalCenter, VerticalCenter')
    })
    $b
}

$form = New-Object Windows.Forms.Form
$form.Text = $name
$form.AutoScaleDimensions = New-Object Drawing.SizeF(96, 96)
$form.AutoScaleMode = 'Dpi'
$form.ClientSize = New-Object Drawing.Size(480, 500)
$form.FormBorderStyle = 'FixedSingle'
$form.MaximizeBox = $false
$form.StartPosition = 'CenterScreen'
$form.BackColor = $back
try { $form.Icon = New-Object Drawing.Icon((Join-Path $PSScriptRoot 'app.ico')) } catch { }

$light = New-Label 18 14 36 40 20 $grey
$light.Text = [string][char]0x25CF
$title = New-Label 56 18 410 38 17 $text 'Bold'
$hint = New-Label 24 60 436 62 10 $dim
$list = New-Object Windows.Forms.Panel
$list.SetBounds(20, 126, 440, 264)
$list.BackColor = $panel
$rows = @()
for ($i = 0; $i -lt 9; $i++) {
    $mark = New-Label 12 (7 + 28 * $i) 26 26 11 $grey 'Bold'
    $what = New-Label 40 (8 + 28 * $i) 392 26 10 $text
    $what.AutoEllipsis = $true
    $list.Controls.AddRange(@($mark, $what))
    $rows += , @($mark, $what)
}
$main = New-Button 20 160 'Realign' $blue
$logs = New-Button 190 130 'Save logs' $panel
$remove = New-Button 330 130 'Uninstall' $panel
$note = New-Label 20 452 440 20 9 $dim
$version = New-Label 20 476 440 18 8 $grey
$form.Controls.AddRange(@($light, $title, $hint, $list, $main, $logs, $remove, $note, $version))

function Find-Installed {
    $there = Join-Path $InstallDir $dll
    $script:have = 'yes'
    if (-not (Test-Path -LiteralPath $there)) {
        $script:have = 'no'
    } elseif ($fromPackage -and (Test-Path -LiteralPath (Join-Path $package $dll)) -and
        (Get-FileHash -LiteralPath $there).Hash -ne (Get-FileHash -LiteralPath (Join-Path $package $dll)).Hash) {
        $script:have = 'old'
    }
}

function Set-Head($color, $big, $small) {
    $light.ForeColor = $color
    $title.Text = $big
    $hint.Text = $small
}

function Update-Window {
    $raw = ''
    $old = $true
    if (Test-Path -LiteralPath $statusFile) {
        # The add-on may be replacing it right now, then the next round shows it.
        try {
            $raw = [IO.File]::ReadAllText($statusFile)
            $old = ((Get-Date) - (Get-Item -LiteralPath $statusFile).LastWriteTime).TotalSeconds -gt 10
        } catch { return }
    }
    $installed = $script:have -ne 'no'
    $running = [bool]($installed -and $raw -and -not $old -and $raw -notmatch 'not running')
    $steps = @()
    if ($installed) { $steps = @([regex]::Matches($raw, '(?m)^\[(ok|\.\.|!!)\]\s+(.+?)\s*$')) }
    $asked = ((Get-Date) - $script:askedAt).TotalSeconds -lt 3
    $busy = $null -ne $script:job

    $caption = if ($script:have -eq 'no') { 'Install' } elseif ($script:have -eq 'old') { 'Update' } else { 'Realign' }
    $main.Text = $caption
    $main.Enabled = -not $busy -and ($caption -ne 'Realign' -or ($running -and -not $asked))
    $main.BackColor = if ($main.Enabled) { $blue } else { $panel }
    $form.ActiveControl = $null # So that no key presses a button by accident.
    $logs.Enabled = -not $busy
    $remove.Enabled = -not $busy -and $installed
    $note.Text = if ($caption -eq 'Realign') { 'Hands off? Realign forgets the alignment and finds it again.' } else { '' }

    if ($script:message -and (Get-Date) -gt $script:message.Until) { $script:message = $null }
    if ($busy) {
        Set-Head $amber $script:job.Doing 'One moment...'
    } elseif ($script:message) {
        Set-Head $script:message.Color $script:message.Title $script:message.Hint
    } elseif ($script:have -eq 'no') {
        Set-Head $grey 'Not installed yet' 'Close SteamVR if it is open, then press Install.'
    } elseif ($script:have -eq 'old') {
        Set-Head $amber 'There is an update' 'Another version is installed. Close SteamVR if it is open, then press Update.'
    } elseif (-not $running) {
        $more = if ($raw) { ' Below is how it was the last time.' } else { '' }
        Set-Head $grey 'Ready for SteamVR' "Turn on your headset, base stations and controllers, then start SteamVR.$more"
    } elseif ($raw -match '(?m)^\[!!\]') {
        Set-Head $amber 'Restart SteamVR once' 'A setting was changed, and SteamVR only looks at it when it starts.'
    } elseif ($raw -match '(?m)^\[ok\]\s+ALIGNED') {
        Set-Head $green 'Lined up' 'Your controllers and trackers are where they should be. It keeps correcting while you play.'
    } elseif (@($steps | Where-Object { $_.Groups[1].Value -eq '..' }).Count -le 1) {
        Set-Head $amber 'Lining up...' 'Look around slowly at every base station, and move your hands. This can take a few minutes.'
    } else {
        Set-Head $amber 'Getting ready...' 'Put the headset on, look around, and turn on your base stations and controllers.'
    }

    if ($steps.Count -eq 0) {
        $steps = @()
        $guide = 'Close SteamVR, then press Install', 'Turn off Space Calibrator, if you use it',
            'Turn on the headset, base stations and controllers', 'Start SteamVR and put the headset on',
            'Look around slowly at every base station', 'Your controllers jump to your hands. Have fun!'
        for ($i = 0; $i -lt $rows.Count; $i++) {
            $mark, $what = $rows[$i]
            $mark.Text = if ($i -lt $guide.Count) { "$($i + 1)" } else { '' }
            $what.Text = if ($i -lt $guide.Count) { $guide[$i] } else { '' }
            $done = $installed -and $i -eq 0
            if ($done) { $mark.Text = [string][char]0x2713 }
            $mark.ForeColor = if ($done) { $green } else { $grey }
            $what.ForeColor = $text
        }
    } else {
        for ($i = 0; $i -lt $rows.Count; $i++) {
            $mark, $what = $rows[$i]
            $mark.Text = ''
            $what.Text = ''
            if ($i -ge $steps.Count) { continue }
            $ok = $steps[$i].Groups[1].Value -eq 'ok'
            $mark.Text = [string]$(if ($ok) { [char]0x2713 } else { [char]0x2022 })
            $mark.ForeColor = if (-not $running) { $grey } elseif ($ok) { $green } else { $amber }
            $what.Text = Get-Plain $steps[$i].Groups[2].Value
            $what.ForeColor = if ($running) { $text } else { $dim }
        }
    }
    $version.Text = if ($installed) { [regex]::Match($raw, '(?m)^psvr2-lhsync .+?(?=\s*$)').Value } else { '' }
}

# The add-on's words for the log, in plain ones.
function Get-Plain($words) {
    switch -Regex ($words) {
        '^Sony' { return 'PS VR2 driver found' }
        '^Headset sends' { return 'Headset is on' }
        '^Headset tracks' { return 'Headset is tracking' }
        '^Headset.s cameras' { return 'Headset cameras are working' }
        '^Camera calibration' { return 'Headset recognized' }
        '^SteamVR.s space' { return 'Matched up with SteamVR (move your head around)' }
        '^Base stations: (\d+)' { return "Base stations: $($Matches[1]) (at least 2 needed)" }
        '^Lighthouse controllers and trackers: (\d+)' { return "Controllers and trackers: $($Matches[1])" }
        '^ALIGNED$' { return 'Lined up' }
        '^Aligned \(' { return 'Lined up (look around at every base station)' }
    }
    return $words
}

# Runs one of the other scripts without a window of its own.
function Start-Script($script, $doing, $done, [string]$more = '') {
    $out = Join-Path ([IO.Path]::GetTempPath()) "psvr2-lhsync-$PID-$script.txt"
    $script:message = $null
    $process = Start-Process powershell -PassThru -WindowStyle Hidden -WorkingDirectory ([IO.Path]::GetTempPath()) `
        -RedirectStandardOutput $out -RedirectStandardError "$out.errors" `
        -ArgumentList "-NoProfile -ExecutionPolicy Bypass -File `"$PSScriptRoot\$script.ps1`" $more"
    $null = $process.Handle # Else the exit code gets lost.
    $script:job = @{ Script = $script; Process = $process; Out = $out; Doing = $doing; Done = $done }
    Update-Window
}

# Shows how the script went, once it is through.
function Step-Job {
    if (-not $script:job -or -not $script:job.Process.HasExited) { return }
    $job = $script:job
    $job.Process.WaitForExit()
    $said = @()
    foreach ($file in $job.Out, "$($job.Out).errors") {
        if (Test-Path -LiteralPath $file) {
            $said += @([IO.File]::ReadAllLines($file) | ForEach-Object { $_.Trim() } | Where-Object { $_ })
            Remove-Item -Force -LiteralPath $file -ErrorAction SilentlyContinue
        }
    }
    $code = $job.Process.ExitCode
    $script:job = $null
    Find-Installed
    if ($code -ne 0) {
        $why = if ($said.Count -gt 0) { ($said | Select-Object -First 3) -join ' ' } else { "Error $code." }
        $script:message = @{ Color = $red; Title = "That didn't work"; Hint = $why; Until = (Get-Date).AddMinutes(2) }
    } else {
        $script:message = @{ Color = $green; Title = $job.Done[0]; Hint = $job.Done[1]; Until = (Get-Date).AddMinutes(1) }
        if ($job.Script -eq 'collect-logs' -and -not $Picture) {
            $zip = $said | Where-Object { $_ -match '^Done: (.+\.zip) \(' } | ForEach-Object { $Matches[1] } | Select-Object -Last 1
            if ($zip) { Start-Process explorer.exe "/select,`"$zip`"" }
        }
        $notes = @($said | Where-Object { $_ -match '^NOTE: ' } | ForEach-Object { $_ -replace '^NOTE: ', '' })
        if ($notes.Count -gt 0 -and -not $Picture) {
            [void][Windows.Forms.MessageBox]::Show($form, ($notes -join "`r`n`r`n"), $name, 'OK', 'Information')
        }
    }
    Update-Window
    if ($job.Script -eq 'uninstall' -and $code -eq 0 -and -not $fromPackage -and -not $Picture) {
        [void][Windows.Forms.MessageBox]::Show($form, 'Removed. Bye!', $name, 'OK', 'Information')
        $form.Close()
    }
}

$main.Add_Click({
    if ($main.Text -ne 'Realign') {
        Start-Script 'install' 'Installing...' @('Installed',
            'Now start SteamVR with the headset on. You find this window in the Start menu, as "PSVR2 LHsync".')
        return
    }
    try {
        [IO.File]::WriteAllText($askFile, 'x')
        $script:askedAt = Get-Date
        $main.Enabled = $false
    } catch {
        $script:message = @{ Color = $red; Title = "That didn't work"; Hint = $_.Exception.Message; Until = (Get-Date).AddMinutes(1) }
    }
})
$logs.Add_Click({
    $more = if ($LogsTo) { "-Out `"$LogsTo`"" } else { '' }
    Start-Script 'collect-logs' 'Saving logs...' @('Logs saved',
        'There is a new zip on your desktop. Nothing was sent. Send it privately to whoever helps you, like in a Discord message.') $more
})
$remove.Add_Click({
    if (-not $Picture) {
        $sure = [Windows.Forms.MessageBox]::Show($form, 'Remove PSVR2 LHsync from SteamVR?', $name, 'YesNo', 'Question')
        if ($sure -ne 'Yes') { return }
    }
    Start-Script 'uninstall' 'Removing...' @('Removed', 'SteamVR is as it was before.')
})

Find-Installed
Update-Window
if ($Picture) {
    $form.Show()
    [Windows.Forms.Application]::DoEvents()
    $button = @{ main = $main; logs = $logs; remove = $remove }[$Press]
    if ($button) { $button.PerformClick() }
    $until = (Get-Date).AddSeconds(90)
    while ($script:job -and (Get-Date) -lt $until) {
        [Windows.Forms.Application]::DoEvents()
        Start-Sleep -Milliseconds 100
        Step-Job
    }
    Update-Window
    $form.Refresh()
    [Windows.Forms.Application]::DoEvents()
    $bitmap = New-Object Drawing.Bitmap($form.Width, $form.Height)
    $form.DrawToBitmap($bitmap, (New-Object Drawing.Rectangle(0, 0, $form.Width, $form.Height)))
    $bitmap.Save($Picture, [Drawing.Imaging.ImageFormat]::Png)
    Write-Host "title: $($title.Text)"
    Write-Host "hint: $($hint.Text)"
    Write-Host "button: $($main.Text) $($main.Enabled)"
    foreach ($r in $rows) { if ($r[1].Text) { Write-Host "row: $($r[0].Text) $($r[1].Text)" } }
    $form.Close()
    exit 0
}
$timer = New-Object Windows.Forms.Timer
$timer.Interval = 500
$timer.Add_Tick({
    # Message boxes let the timer go on.
    if ($script:inTick) { return }
    $script:inTick = $true
    try { Step-Job; Update-Window } catch { } finally { $script:inTick = $false }
})
$timer.Start()
[void]$form.ShowDialog()
