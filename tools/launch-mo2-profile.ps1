[CmdletBinding()]
param(
    # MO2 instance folder (the one holding ModOrganizer.exe and ModOrganizer.ini).
    [Parameter(Mandatory = $true)]
    [string]$Mo2Root,
    # MO2 profile to launch SKSE in, e.g. the Grid test profile for -Only tooltip-grid.
    [Parameter(Mandatory = $true)]
    [string]$ProfileName,
    [string]$Shortcut = "moshortcut://:SKSE",
    [int]$StartTimeoutSec = 120,
    [int]$RunTimeoutSec = 2700
)

# Launching MO2 with -p makes it remember that profile as selected_profile in ModOrganizer.ini, so the next
# ordinary MO2 start would open the test profile. This script launches the game in the given profile, waits for
# the game and MO2 to exit, and then puts the previously selected profile back (decision 446, 2026-12-09).
$ErrorActionPreference = 'Stop'
$exe = Join-Path $Mo2Root 'ModOrganizer.exe'
$ini = Join-Path $Mo2Root 'ModOrganizer.ini'
$profileDir = Join-Path (Join-Path $Mo2Root 'profiles') $ProfileName
foreach ($path in $exe, $ini) {
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Not found: $path" }
}
if (-not (Test-Path -LiteralPath $profileDir -PathType Container)) { throw "No such MO2 profile: $ProfileName" }
if (Get-Process SkyrimSE, ModOrganizer -ErrorAction SilentlyContinue) {
    throw "Close Skyrim and MO2 first: MO2 must start fresh in the requested profile."
}

$pattern = '^selected_profile=.*$'
$original = (Get-Content -LiteralPath $ini -Encoding utf8 | Where-Object { $_ -match $pattern } | Select-Object -First 1)
if (-not $original) { throw "selected_profile not found in $ini" }

function Restore-SelectedProfile {
    $bytes = [IO.File]::ReadAllBytes($ini)
    $bom = $bytes.Length -ge 3 -and $bytes[0] -eq 0xEF -and $bytes[1] -eq 0xBB -and $bytes[2] -eq 0xBF
    $text = [IO.File]::ReadAllText($ini)
    $current = [regex]::Match($text, '(?m)^selected_profile=.*?(?=\r?$)').Value
    if ($current -eq $original) { Write-Host "selected_profile unchanged."; return }
    $text = [regex]::Replace($text, '(?m)^selected_profile=.*?(?=\r?$)', [System.Text.RegularExpressions.MatchEvaluator] { param($m) $original }, 1)
    [IO.File]::WriteAllText($ini, $text, (New-Object Text.UTF8Encoding($bom)))
    Write-Host "selected_profile restored: $current -> $original"
}

try {
    Start-Process -FilePath $exe -ArgumentList @('-p', "`"$ProfileName`"", "`"$Shortcut`"")
    Write-Host ("Launched MO2 in profile '{0}' at {1}" -f $ProfileName, (Get-Date -Format 'HH:mm:ss'))
    $deadline = (Get-Date).AddSeconds($StartTimeoutSec)
    while (-not (Get-Process SkyrimSE -ErrorAction SilentlyContinue) -and (Get-Date) -lt $deadline) { Start-Sleep -Seconds 3 }
    $game = Get-Process SkyrimSE -ErrorAction SilentlyContinue
    if (-not $game) { throw "SkyrimSE did not start within $StartTimeoutSec s." }
    Write-Host ("SkyrimSE pid {0} started {1}" -f $game.Id, $game.StartTime.ToString('HH:mm:ss'))
    $game | Wait-Process -Timeout $RunTimeoutSec -ErrorAction SilentlyContinue
    if (Get-Process -Id $game.Id -ErrorAction SilentlyContinue) { throw "SkyrimSE still running after $RunTimeoutSec s; leaving MO2 alone." }
    Write-Host ("SkyrimSE exited " + (Get-Date -Format 'HH:mm:ss'))
    $mo2Deadline = (Get-Date).AddSeconds(60)
    while ((Get-Process ModOrganizer -ErrorAction SilentlyContinue) -and (Get-Date) -lt $mo2Deadline) { Start-Sleep -Seconds 2 }
    if (Get-Process ModOrganizer -ErrorAction SilentlyContinue) {
        throw "MO2 is still open 60 s after the game exited."
    }
}
finally {
    # Every way out (game never started, game still running, MO2 left open, Ctrl+C) ends here. As on the normal path,
    # the ini is put back only once MO2 has closed; otherwise say what to put back.
    if (Get-Process ModOrganizer -ErrorAction SilentlyContinue) {
        Write-Warning "MO2 is still open, so selected_profile was not restored. Close MO2, then set '$original' back in $ini."
    } else {
        Restore-SelectedProfile
    }
}
