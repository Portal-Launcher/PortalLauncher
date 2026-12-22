# SPDX-License-Identifier: GPL-3.0-only
# Walks the Wardrobe's skin history hidden, with a long real-shaped history (and,
# with -FirstRun, the first day: nothing but what is worn now, plus a damaged file
# for the second account), keeps the captures, and fails when any words do not fit
# (LayoutProbe.js says how). Nothing here reaches the network: the history is local
# and putting a skin on goes to the recording stand-in every scripted run gets.
#
#   powershell -File tools\dev\skin-history-check.ps1 -Out C:\temp\history
param(
    [Parameter(Mandatory = $true)][string]$Out,
    [switch]$FirstRun,
    [switch]$FromBuild,
    [int]$TimeoutSec = 240
)
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force $Out | Out-Null
$Out = (Resolve-Path $Out).Path
$fixture = Join-Path $Out 'fixture'

& (Join-Path $PSScriptRoot 'make-fixture.ps1') -Out $fixture -Count 6 | Out-Null
& (Join-Path $PSScriptRoot 'wardrobe-fixture.ps1') -Fixture $fixture | Out-Null
if ($FirstRun) {
    & (Join-Path $PSScriptRoot 'skin-history-fixture.ps1') -Fixture $fixture -Empty | Out-Host
    # The second account's record was cut off half way through being written by something else.
    $alt = Join-Path $fixture 'portal-skin-history\00000000000040008000000000000002'
    New-Item -ItemType Directory -Force $alt | Out-Null
    [IO.File]::WriteAllText((Join-Path $alt 'history.json'), '{"version":1,"wearing":"","entries":[{"key":"3f2a')
    $walk = Join-Path $PSScriptRoot 'skin-history-first-run.json'
} else {
    & (Join-Path $PSScriptRoot 'skin-history-fixture.ps1') -Fixture $fixture | Out-Host
    $walk = Join-Path $PSScriptRoot 'skin-history-walk.json'
}

$script = Join-Path $Out 'walk.json'
[IO.File]::WriteAllText($script, ((Get-Content $walk -Raw).Replace('@FIXTURE@', ($fixture -replace '\\', '/'))), (New-Object Text.UTF8Encoding $false))
$run = @{ Fixture = $fixture; Script = $script; Out = $Out; TimeoutSec = $TimeoutSec; Plain = $true }
if (-not $FromBuild) { $run.FromSource = $true }
& (Join-Path $PSScriptRoot 'run-ui-script.ps1') @run | Out-Host

$results = Get-Content (Join-Path $Out 'results.json') -Raw | ConvertFrom-Json
$checked = 0
$bad = 0
foreach ($step in $results.steps) {
    if (-not ("$($step.name)".StartsWith('L-'))) { continue }
    $checked++
    if (-not $step.value) { continue }
    foreach ($f in ($step.value | ConvertFrom-Json)) {
        $bad++
        $line = "$($step.name.Substring(2)): $($f.kind) $($f.what)"
        if ($f.other) { $line += " / $($f.other)" }
        if ($f.box) { $line += " in $($f.box)" }
        if ($f.by) { $line += " by $($f.by) px" }
        Write-Host $line
    }
}
if ($checked -eq 0) { Write-Host 'skin history: no surface was looked at'; exit 1 }
if ($bad -gt 0) { Write-Host "skin history: $bad layout problems over $checked surfaces"; exit 1 }
Write-Host "skin history: $checked surfaces, every word fits"
exit 0
