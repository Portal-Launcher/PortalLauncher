# SPDX-License-Identifier: GPL-3.0-only
# The exact bytes that ship, run as people run them: the published build of PortalLauncherInstaller.exe (no test
# hooks, Portal's own manifest keys) against the real GitHub. tests/run.ps1 tests the test builds; this is the one
# run of the file itself. web-installer.yml runs it as a standard user (as-standard-user.ps1 -Script), on the build
# of a run that may publish and again on the very file the publish job is about to upload.
#
#   installer\host\tests\smoke-shipped.ps1 -Exe PortalLauncherInstaller.exe -Out C:\PortalShipSmokeOut
#
# It installs Portal into C:\PortalShipSmoke and registers it in this user's HKCU, so it runs only on a CI runner.
param(
    [Parameter(Mandatory = $true)][string]$Exe,
    [Parameter(Mandatory = $true)][string]$Out,
    [string]$Version = '2.1.2'
)

$ErrorActionPreference = 'Stop'
if ($env:GITHUB_ACTIONS -ne 'true') { throw 'smoke-shipped.ps1 installs Portal for this user: CI runners only.' }
$Exe = (Resolve-Path $Exe).Path
$dir = 'C:\PortalShipSmoke\p'
$log = Join-Path $env:TEMP 'PortalLauncherInstaller.log'
$failures = 0

function Run([string[]]$argv) {
    $p = Start-Process -FilePath $Exe -ArgumentList $argv -Wait -PassThru -WindowStyle Hidden
    return $p.ExitCode
}
function Expect([string]$what, [int]$got, [int]$want) {
    if ($got -eq $want) { Write-Host "  ok   $what" -ForegroundColor Green; return }
    Write-Host "  FAIL $what (exit $got, expected $want)" -ForegroundColor Red
    $script:failures++
}

Write-Host "smoke test of $Exe ($((Get-FileHash $Exe -Algorithm SHA256).Hash))"
Expect '--help' (Run '--quiet', '--help') 0
Expect "a quiet install of $Version from GitHub" (Run '--quiet', '--version', $Version, '--dir', "`"$dir`"") 0
$record = Join-Path $dir 'portal-install.json'
if (Test-Path -LiteralPath $record) {
    $said = (Get-Content -Raw -LiteralPath $record | ConvertFrom-Json).version
    if ($said -eq $Version) { Write-Host "  ok   portal-install.json says $Version" -ForegroundColor Green }
    else { Write-Host "  FAIL portal-install.json says $said, not $Version" -ForegroundColor Red; $failures++ }
} else {
    Write-Host '  FAIL there is no portal-install.json' -ForegroundColor Red
    $failures++
}
Expect 'a quiet uninstall' (Run '--quiet', '--uninstall', '--dir', "`"$dir`"") 0
if (Test-Path -LiteralPath (Join-Path $dir 'portallauncher.exe')) { Write-Host '  FAIL Portal is still there' -ForegroundColor Red; $failures++ }

New-Item -ItemType Directory -Force $Out | Out-Null
if (Test-Path $log) { Copy-Item $log (Join-Path $Out 'PortalLauncherInstaller.log') -Force }
if ($failures) {
    if (Test-Path $log) { Get-Content $log | Select-Object -Last 60 | ForEach-Object { Write-Host "    $_" } }
    Write-Host "$failures failed" -ForegroundColor Red
    exit 1
}
Write-Host 'the shipped installer installs, and removes, Portal' -ForegroundColor Green
exit 0
