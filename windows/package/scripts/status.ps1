# Copyright 2026, Block-Flock and contributors
# SPDX-License-Identifier: BSL-1.0
# A window that shows how the add-on is doing, with a button to line up again.
# For tests: -Picture saves what it looks like and ends, -Press presses the button first.
param([string]$Picture = '', [switch]$Press)
. "$PSScriptRoot\common.ps1"
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
[Windows.Forms.Application]::EnableVisualStyles()

$statusFile = Join-Path $DataDir 'status.txt'
$askFile = Join-Path $DataDir 'realign'
$back = [Drawing.Color]::FromArgb(24, 26, 32)
$panel = [Drawing.Color]::FromArgb(36, 39, 48)
$text = [Drawing.Color]::FromArgb(235, 237, 242)
$dim = [Drawing.Color]::FromArgb(150, 156, 170)
$green = [Drawing.Color]::FromArgb(88, 204, 128)
$amber = [Drawing.Color]::FromArgb(245, 184, 76)
$grey = [Drawing.Color]::FromArgb(120, 126, 140)
$script:askedAt = [DateTime]::MinValue

function New-Label($x, $y, $w, $h, $size, $color, $style = 'Regular') {
    $l = New-Object Windows.Forms.Label
    $l.SetBounds($x, $y, $w, $h)
    $l.Font = New-Object Drawing.Font('Segoe UI', $size, [Drawing.FontStyle]$style)
    $l.ForeColor = $color
    $l.UseMnemonic = $false
    $l
}

$form = New-Object Windows.Forms.Form
$form.Text = 'psvr2-lhsync'
$form.AutoScaleDimensions = New-Object Drawing.SizeF(96, 96)
$form.AutoScaleMode = 'Dpi'
$form.ClientSize = New-Object Drawing.Size(480, 470)
$form.FormBorderStyle = 'FixedSingle'
$form.MaximizeBox = $false
$form.StartPosition = 'CenterScreen'
$form.BackColor = $back

$light = New-Label 20 16 34 40 20 $grey
$light.Text = [string][char]0x25CF
$title = New-Label 56 18 410 38 17 $text 'Bold'
$hint = New-Label 24 60 436 44 10 $dim
$list = New-Object Windows.Forms.Panel
$list.SetBounds(20, 112, 440, 272)
$list.BackColor = $panel
$rows = @()
for ($i = 0; $i -lt 9; $i++) {
    $mark = New-Label 12 (10 + 28 * $i) 26 26 11 $grey 'Bold'
    $what = New-Label 40 (11 + 28 * $i) 392 26 10 $text
    $what.AutoEllipsis = $true
    $list.Controls.AddRange(@($mark, $what))
    $rows += , @($mark, $what)
}
$button = New-Object Windows.Forms.Button
$button.SetBounds(20, 400, 150, 38)
$button.Text = 'Realign'
$button.Font = New-Object Drawing.Font('Segoe UI', 11, [Drawing.FontStyle]::Bold)
$button.FlatStyle = 'Flat'
$button.FlatAppearance.BorderSize = 0
$button.BackColor = [Drawing.Color]::FromArgb(70, 110, 230)
$button.ForeColor = [Drawing.Color]::White
$note = New-Label 184 398 276 44 9 $dim
$note.Text = 'Hands off? This forgets the alignment and finds it again. Look around at every base station.'
$version = New-Label 20 446 440 18 8 $grey
$form.Controls.AddRange(@($light, $title, $hint, $list, $button, $note, $version))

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
    $running = $raw -and -not $old -and $raw -notmatch 'not running'
    $steps = @([regex]::Matches($raw, '(?m)^\[(ok|\.\.|!!)\]\s+(.+?)\s*$'))
    $asked = ((Get-Date) - $script:askedAt).TotalSeconds -lt 3
    $button.Enabled = [bool]($running -and -not $asked)
    if (-not $running) {
        $light.ForeColor = $grey
        $title.Text = 'SteamVR is not running'
        $hint.Text = if ($raw) { 'Start SteamVR with the headset on. Below is how it was the last time.' }
                     else { 'Nothing yet. Start SteamVR with the headset on.' }
    } elseif ($raw -match '(?m)^\[!!\]') {
        $light.ForeColor = $amber
        $title.Text = 'Restart SteamVR once'
        $hint.Text = 'A setting was changed, and SteamVR only looks at it when it starts.'
    } elseif ($raw -match '(?m)^\[ok\]\s+ALIGNED') {
        $light.ForeColor = $green
        $title.Text = 'Lined up'
        $hint.Text = 'Your controllers and trackers are where they should be. It keeps correcting while you play.'
    } else {
        $light.ForeColor = $amber
        $open = @($steps | Where-Object { $_.Groups[1].Value -eq '..' })
        if ($open.Count -le 1) {
            $title.Text = 'Lining up...'
            $hint.Text = 'Look around slowly at every base station, and move your hands. This can take a few minutes.'
        } else {
            $title.Text = 'Getting ready...'
            $hint.Text = 'Put the headset on, and turn on your base stations and controllers.'
        }
    }
    for ($i = 0; $i -lt $rows.Count; $i++) {
        $mark, $what = $rows[$i]
        $mark.Text = ''
        $what.Text = ''
        if ($i -ge $steps.Count) { continue }
        $ok = $steps[$i].Groups[1].Value -eq 'ok'
        $mark.Text = [string]$(if ($ok) { [char]0x2713 } else { [char]0x2022 })
        $mark.ForeColor = if (-not $running) { $grey } elseif ($ok) { $green } else { $amber }
        $what.Text = $steps[$i].Groups[2].Value -replace '^ALIGNED$', 'Lined up' -replace '^Aligned \(', 'Lined up ('
        $what.ForeColor = if ($running) { $text } else { $dim }
    }
    $version.Text = [regex]::Match($raw, '(?m)^psvr2-lhsync .+?(?=\s*$)').Value
}

$button.Add_Click({
    try {
        [IO.File]::WriteAllText($askFile, 'x')
        $script:askedAt = Get-Date
        $button.Enabled = $false
    } catch { $hint.Text = "That didn't work: $($_.Exception.Message)" }
})

Update-Window
if ($Picture) {
    $form.Show()
    Update-Window
    if ($Press) { $button.PerformClick() }
    $form.Refresh()
    [Windows.Forms.Application]::DoEvents()
    $bitmap = New-Object Drawing.Bitmap($form.Width, $form.Height)
    $form.DrawToBitmap($bitmap, (New-Object Drawing.Rectangle(0, 0, $form.Width, $form.Height)))
    $bitmap.Save($Picture, [Drawing.Imaging.ImageFormat]::Png)
    Write-Host "$($title.Text) | $($hint.Text) | $(@($rows | ForEach-Object { $_[0].Text + $_[1].Text }) -join ' | ')"
    $form.Close()
    exit 0
}
$timer = New-Object Windows.Forms.Timer
$timer.Interval = 500
$timer.Add_Tick({ try { Update-Window } catch { } })
$timer.Start()
[void]$form.ShowDialog()
