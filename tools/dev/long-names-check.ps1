# Walks every surface of mod updates with names as long and untidy as real ones, hidden, and fails
# when any words do not fit: wider than their room without being cut, over the edge of their box, or
# on top of other words or buttons (LayoutProbe.js says how). The captures are kept for a look.
#
#   powershell -File tools\dev\long-names-check.ps1 -Out C:\temp\longnames
#
# It makes its own fixture with the stand-in's long-name pack and serves it on 127.0.0.1, so
# nothing is asked of Modrinth or CurseForge.
param(
    [Parameter(Mandatory = $true)][string]$Out,
    [string]$Fixture = '',
    [int]$Port = 8766,
    [int]$TimeoutSec = 600
)
$ErrorActionPreference = 'Stop'
$tree = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
if (-not $Fixture) { $Fixture = Join-Path $Out 'fixture' }
New-Item -ItemType Directory -Force $Out | Out-Null
$empty = Join-Path $Out 'no-source'
New-Item -ItemType Directory -Force $empty | Out-Null

& (Join-Path $PSScriptRoot 'make-fixture.ps1') -Out $Fixture -Source $empty | Out-Null
python (Join-Path $PSScriptRoot 'content-standin.py') make --fixture $Fixture --long | Out-Null

$server = Start-Process python -ArgumentList @((Join-Path $PSScriptRoot 'content-standin.py'), 'serve', '--fixture', $Fixture, '--port', $Port) -WindowStyle Hidden -PassThru `
    -RedirectStandardOutput (Join-Path $Out 'standin.out') -RedirectStandardError (Join-Path $Out 'standin.err')
Start-Sleep -Milliseconds 1200
# The python behind a store alias is a child of the one started; both are stopped by id at the end.
$ids = @($server.Id) + @(Get-CimInstance Win32_Process -Filter "ParentProcessId=$($server.Id)" | ForEach-Object { $_.ProcessId })
$before = $env:PORTAL_CONTENT_STANDIN
try {
    $env:PORTAL_CONTENT_STANDIN = "http://127.0.0.1:$Port"
    & (Join-Path $PSScriptRoot 'run-ui-script.ps1') -Fixture $Fixture -Script (Join-Path $PSScriptRoot 'long-names-walk.json') -Out $Out -Plain -TimeoutSec $TimeoutSec | Out-Host
} finally {
    $env:PORTAL_CONTENT_STANDIN = $before
    foreach ($id in $ids) {
        $p = Get-Process -Id $id -ErrorAction SilentlyContinue
        if ($p -and $p.ProcessName -like 'python*') { Stop-Process -Id $id }
    }
}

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
if ($checked -eq 0) { Write-Host 'long names: no surface was looked at'; exit 1 }
if ($bad -gt 0) { Write-Host "long names: $bad problems over $checked surfaces"; exit 1 }
Write-Host "long names: $checked surfaces, every word fits"
exit 0
