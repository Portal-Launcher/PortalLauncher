# SPDX-License-Identifier: GPL-3.0-only
# Proves settings sync end to end in the real launcher, unseen, on a throwaway
# data folder: turns sync on from one instance through the Settings page, leaves
# one change unticked in the review, applies, and then checks the game files on
# disk against what the review said. Then it undoes the sync from the page and
# checks every game file is byte for byte what it was.
#
#   tools\dev\sync-proof.ps1 -Out C:\temp\sync-proof
#
# It needs a build with the scripted driver and the Settings page on offer.
# Exits 1 when anything does not hold.
param(
    [string]$Out = (Join-Path $env:TEMP 'portal-sync-proof'),
    # Where in the review list to click to untick one change, in window pixels. 0 leaves everything ticked.
    [int]$SkipX = 0,
    [int]$SkipY = 0,
    [switch]$FromSource
)

$ErrorActionPreference = 'Stop'
$Out = [IO.Path]::GetFullPath($Out)
New-Item -ItemType Directory -Force $Out | Out-Null
$utf8 = New-Object Text.UTF8Encoding $false
$rows = New-Object Collections.Generic.List[object]
$failed = 0

function Add-Row([string]$what, [bool]$ok, [string]$detail) {
    $rows.Add([pscustomobject]@{ Check = $what; Result = $(if ($ok) { 'ok' } else { 'FAIL' }); Detail = $detail })
    if (-not $ok) { $script:failed++ }
}

function Finish {
    ''
    ($rows | Format-Table -AutoSize -Wrap | Out-String -Width 160).Trim()
    ''
    if ($failed -gt 0) { "$failed failed. Everything is in $Out"; exit 1 }
    "Settings sync holds. Screenshots and logs: $Out"
    exit 0
}

# Every file in every game folder, as path -> SHA-256. Sync's own backups live outside the game folder.
function Get-GameFiles([string]$instances) {
    $map = @{}
    foreach ($inst in Get-ChildItem -LiteralPath $instances -Directory) {
        $game = Join-Path $inst.FullName 'minecraft'
        if (-not (Test-Path -LiteralPath $game)) { continue }
        foreach ($file in Get-ChildItem -LiteralPath $game -Recurse -File -Force) {
            $rel = $inst.Name + '|' + $file.FullName.Substring($game.Length + 1).Replace('\', '/')
            $map[$rel] = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash
        }
    }
    return $map
}

# key -> value of an options.txt, as the bytes say (the first colon splits).
function Read-Options([string]$path) {
    $map = @{}
    foreach ($line in [IO.File]::ReadAllLines($path)) {
        $colon = $line.IndexOf(':')
        if ($colon -gt 0) { $map[$line.Substring(0, $colon)] = $line.Substring($colon + 1) }
    }
    return $map
}

function Invoke-Ui([string]$name, $steps) {
    $dir = Join-Path $Out $name
    if (Test-Path $dir) { Remove-Item $dir -Recurse -Force }
    New-Item -ItemType Directory -Force $dir | Out-Null
    $script = Join-Path $dir 'steps.json'
    [IO.File]::WriteAllText($script, (ConvertTo-Json -InputObject $steps -Depth 6), $utf8)
    $runner = Join-Path $PSScriptRoot 'run-ui-script.ps1'
    if ($FromSource) { & $runner -Fixture $fixture -Script $script -Out $dir -FromSource | Out-File (Join-Path $dir 'run.log') -Encoding utf8 }
    else { & $runner -Fixture $fixture -Script $script -Out $dir | Out-File (Join-Path $dir 'run.log') -Encoding utf8 }
    return $dir
}

# A fresh fixture with a slice of real game settings in three instances.
$fixture = Join-Path $Out 'fixture'
if (Test-Path $fixture) { Remove-Item $fixture -Recurse -Force }
& (Join-Path $PSScriptRoot 'make-fixture.ps1') -Out $fixture -Content | Out-File (Join-Path $Out 'fixture.log') -Encoding utf8
$instances = Join-Path $fixture 'instances'

# The instance to start from: the one with the biggest options.txt. The page offers the instance
# played last, so this one is made the last played.
$withOptions = @(Get-ChildItem -LiteralPath $instances -Directory | Where-Object { Test-Path -LiteralPath (Join-Path $_.FullName 'minecraft\options.txt') })
if ($withOptions.Count -lt 2) { Add-Row 'fixture' $false 'fewer than two instances have an options.txt'; Finish }
$source = $withOptions | Sort-Object { (Get-Item -LiteralPath (Join-Path $_.FullName 'minecraft\options.txt')).Length } -Descending | Select-Object -First 1
$cfg = Join-Path $source.FullName 'instance.cfg'
$stamp = [DateTimeOffset]::UtcNow.ToUnixTimeMilliseconds()
$text = [IO.File]::ReadAllText($cfg)
if ($text -match '(?m)^lastLaunchTime=.*$') { $text = $text -replace '(?m)^lastLaunchTime=.*$', "lastLaunchTime=$stamp" } else { $text = $text.TrimEnd() + "`nlastLaunchTime=$stamp`n" }
[IO.File]::WriteAllText($cfg, $text, $utf8)
Add-Row 'fixture' $true ("{0} instances with settings, starting from '{1}'" -f $withOptions.Count, $source.Name)

$before = Get-GameFiles $instances
$optionsBefore = @{}
foreach ($inst in $withOptions) { $optionsBefore[$inst.Name] = Read-Options (Join-Path $inst.FullName 'minecraft\options.txt') }
$keep = Join-Path $Out 'before'
if (Test-Path $keep) { Remove-Item $keep -Recurse -Force }
foreach ($inst in $withOptions) {
    New-Item -ItemType Directory -Force (Join-Path $keep $inst.Name) | Out-Null
    Copy-Item -LiteralPath (Join-Path $inst.FullName 'minecraft\options.txt') -Destination (Join-Path $keep $inst.Name)
}

# 1. Turn sync on, look at the review, untick one change, apply.
$steps = @(
    @{ do = 'wait'; ms = 1500 },
    @{ do = 'call'; cmd = 'go'; page = 'settings'; args = @{ section = 'sync' }; settle = 3500 },
    @{ do = 'click'; object = 'settingsNav-sync'; settle = 2500 },
    @{ do = 'shot'; name = '1-off' },
    @{ do = 'click'; object = 'syncTurnOn'; settle = 4000 },
    @{ do = 'shot'; name = '2-review' }
)
if ($SkipX -gt 0 -and $SkipY -gt 0) {
    $steps += @{ do = 'click'; x = $SkipX; y = $SkipY; settle = 500 }
    $steps += @{ do = 'shot'; name = '3-review-one-unticked' }
}
$steps += @{ do = 'click'; object = 'syncReviewApply'; settle = 5000 }
$steps += @{ do = 'shot'; name = '4-applied' }
$steps += @{ do = 'click'; object = 'settingsNav-sync'; settle = 2500 }
$steps += @{ do = 'shot'; name = '5-on' }
$applyDir = Invoke-Ui 'apply' $steps

# What the review said, as the launcher logged it when Sync was pressed.
$review = @()
$logs = @(Join-Path $applyDir 'stderr.txt') + @(Get-ChildItem -LiteralPath (Join-Path $fixture 'logs') -Filter '*.log' -ErrorAction SilentlyContinue | ForEach-Object { $_.FullName })
foreach ($log in $logs) {
    if (-not (Test-Path -LiteralPath $log)) { continue }
    foreach ($line in [IO.File]::ReadAllLines($log)) {
        $at = $line.IndexOf('Settings sync review: ')
        if ($at -lt 0) { continue }
        # the console copy of the log ends every line with colour codes and the place it came from
        $said = ($line.Substring($at + 22) -replace '\x1b\[[0-9;]*m', '') -replace ' \(unknown:\d+\)\s*$', ''
        $parts = $said -split ' \| ', 5
        if ($parts.Count -eq 5) { $review += [pscustomobject]@{ Instance = $parts[0]; File = $parts[1]; Key = $parts[2]; From = $parts[3]; To = $parts[4] } }
    }
    if ($review.Count -gt 0) { break }
}
Add-Row 'review' ($review.Count -gt 0) ("{0} changes in {1} instances were agreed to" -f $review.Count, @($review | Select-Object -ExpandProperty Instance -Unique).Count)
if ($review.Count -eq 0) { Finish }
$review | Export-Csv -LiteralPath (Join-Path $Out 'review.csv') -NoTypeInformation -Encoding UTF8

# 2. The files on disk against the review: exactly those keys changed, to exactly those values.
$after = Get-GameFiles $instances
$changedFiles = @($after.Keys | Where-Object { $before[$_] -ne $after[$_] }) + @($before.Keys | Where-Object { -not $after.ContainsKey($_) })
$expectedFiles = @($review | ForEach-Object { $_.Instance + '|' + $_.File } | Select-Object -Unique)
$extra = @($changedFiles | Where-Object { $expectedFiles -notcontains $_ })
$missing = @($expectedFiles | Where-Object { $changedFiles -notcontains $_ })
Add-Row 'files changed' ($extra.Count -eq 0 -and $missing.Count -eq 0) ("{0} files changed, all named in the review{1}{2}" -f $changedFiles.Count, $(if ($extra.Count) { '; NOT in the review: ' + ($extra -join ', ') } else { '' }), $(if ($missing.Count) { '; in the review but unchanged: ' + ($missing -join ', ') } else { '' }))
$sourceTouched = @($changedFiles | Where-Object { $_.StartsWith($source.Name + '|') })
Add-Row 'source untouched' ($sourceTouched.Count -eq 0) ("'{0}' has the files it had" -f $source.Name)

$wrong = New-Object Collections.Generic.List[string]
$checked = 0
foreach ($inst in $withOptions) {
    $now = Read-Options (Join-Path $inst.FullName 'minecraft\options.txt')
    $was = $optionsBefore[$inst.Name]
    $said = @{}
    foreach ($r in ($review | Where-Object { $_.Instance -eq $inst.Name -and $_.File -eq 'options.txt' })) { $said[$r.Key] = $r }
    foreach ($key in $now.Keys) {
        if ($was.ContainsKey($key) -and $was[$key] -ceq $now[$key]) {
            if ($said.ContainsKey($key)) { $wrong.Add("$($inst.Name): $key was to change and did not") }
            continue
        }
        if (-not $said.ContainsKey($key)) { $wrong.Add("$($inst.Name): $key changed and was not in the review"); continue }
        if ($now[$key] -cne $said[$key].To) { $wrong.Add("$($inst.Name): $key is '$($now[$key])', the review said '$($said[$key].To)'") }
        if ($was[$key] -cne $said[$key].From) { $wrong.Add("$($inst.Name): $key was '$($was[$key])', the review said '$($said[$key].From)'") }
        $checked++
    }
    foreach ($key in $was.Keys) { if (-not $now.ContainsKey($key)) { $wrong.Add("$($inst.Name): $key is gone") } }
    if ($now.Count -ne $was.Count) { $wrong.Add("$($inst.Name): the number of settings changed") }
}
$lines = @($review | Where-Object { $_.File -eq 'options.txt' }).Count
Add-Row 'values match the review' ($wrong.Count -eq 0 -and $checked -eq $lines) $(if ($wrong.Count) { ($wrong | Select-Object -First 6) -join '; ' } else { "$checked of $lines options.txt lines read back from disk with the value the review showed" })

$backups = @(Get-ChildItem -LiteralPath $instances -Directory | Where-Object { Test-Path -LiteralPath (Join-Path $_.FullName 'backups\settings-sync') })
$targets = @($review | Select-Object -ExpandProperty Instance -Unique)
Add-Row 'backups' ($backups.Count -eq $targets.Count) ("{0} instances have a backup of the replaced files in their own backups folder" -f $backups.Count)

# 3. Undo from the page, then every game file has to be what it was.
$undoDir = Invoke-Ui 'undo' @(
    @{ do = 'wait'; ms = 1500 },
    @{ do = 'call'; cmd = 'go'; page = 'settings'; args = @{ section = 'sync' }; settle = 3500 },
    @{ do = 'click'; object = 'settingsNav-sync'; settle = 2500 },
    @{ do = 'shot'; name = '6-before-undo' },
    @{ do = 'click'; object = 'syncUndoLast'; settle = 4500 },
    @{ do = 'shot'; name = '7-undone' }
)
$final = Get-GameFiles $instances
$differs = @($final.Keys | Where-Object { $before[$_] -ne $final[$_] }) + @($before.Keys | Where-Object { -not $final.ContainsKey($_) })
Add-Row 'undo' ($differs.Count -eq 0) $(if ($differs.Count) { 'still different: ' + (($differs | Select-Object -First 6) -join ', ') } else { "all $($final.Count) game files are byte for byte what they were (SHA-256)" })

foreach ($dir in @($applyDir, $undoDir)) {
    $results = Join-Path $dir 'results.json'
    $warnings = if (Test-Path $results) { @((Get-Content $results -Raw | ConvertFrom-Json).qmlWarnings | Where-Object { $_ -match 'SettingsPaneSync|SettingsSync|SettingsInstanceChecklist' }) } else { @('no results') }
    Add-Row ("qml, " + (Split-Path $dir -Leaf)) ($warnings.Count -eq 0) $(if ($warnings.Count) { $warnings[0] } else { 'no warning from the sync section' })
}
Finish
