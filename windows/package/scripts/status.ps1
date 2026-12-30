# Copyright 2026, Block-Flock and contributors
# SPDX-License-Identifier: BSL-1.0
. "$PSScriptRoot\common.ps1"
$file = Join-Path $DataDir 'status.txt'
while ($true) {
    $text = 'Nothing yet. Start SteamVR with the headset on.'
    if (Test-Path -LiteralPath $file) {
        try { $text = Get-Content -Raw -LiteralPath $file } catch { }
        if (((Get-Date) - (Get-Item -LiteralPath $file).LastWriteTime).TotalSeconds -gt 10 -and $text -notmatch 'not running') {
            $text += "`r`n(This is old. SteamVR isn't running, or the add-on isn't loaded.)"
        }
    }
    Clear-Host
    Write-Host $text
    Write-Host ''
    Write-Host 'Close this window when you are done.'
    Start-Sleep 1
}
