# SPDX-License-Identifier: GPL-3.0-only
# Closes the launcher's window the way a person does and watches the process from
# outside until it is gone: how long that took, and the window manager objects
# (USER), drawing objects (GDI) and kernel handles it held on the way.
#
#   tools\dev\close-check.ps1 -Fixture C:\temp\fixture -Out C:\temp\close
#
# The close is "natural": the scripted driver writes its results and then leaves
# the ending to the launcher, as it is for a person. -How button clicks the
# window's own close button, -How system closes it through Windows (Alt+F4, the
# taskbar). -How spin has Qt say, 60 times in a row, that Windows would not make a
# window, the way the launcher once made it say it about 500 times a second after
# its window closed; the launcher has to give up on the window and leave.
# -Before adds steps ahead of the close (a page to visit, say).
# Prints one line per close and exits 1 when one of them failed.
param(
    [Parameter(Mandatory = $true)][string]$Fixture,
    [Parameter(Mandatory = $true)][string]$Out,
    [ValidateSet('button', 'system', 'spin', 'all')][string]$How = 'all',
    [object[]]$Before = @(),
    # From the close to the process being gone.
    [int]$ExitBudgetMs = 5000,
    [int]$UserLimit = 600,
    [int]$GdiLimit = 600,
    [switch]$FromSource
)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$Fixture = [IO.Path]::GetFullPath($Fixture)
if (-not (Test-Path (Join-Path $Fixture '.portal-fixture'))) {
    throw "$Fixture was not made by make-fixture.ps1. Refusing to run against it."
}
$Out = [IO.Path]::GetFullPath($Out)
New-Item -ItemType Directory -Force $Out | Out-Null
$utf8 = New-Object Text.UTF8Encoding $false

if (-not ('PortalClose.Gui' -as [type])) {
    Add-Type -Namespace PortalClose -Name Gui -MemberDefinition @'
[DllImport("user32.dll")] public static extern uint GetGuiResources(IntPtr process, uint flags);
'@
}

$qt = Join-Path $env:USERPROFILE 'Qt\6.10.2\msvc2022_64'
$qtFile = Join-Path $repo 'qt-dir.txt'
if (Test-Path $qtFile) { $qt = (Get-Content $qtFile -TotalCount 1).Trim() }
$exe = Join-Path $repo 'build\Release\portallauncher.exe'

function Invoke-Close([string]$how) {
    $dir = Join-Path $Out "close-$how"
    if (Test-Path $dir) { Remove-Item $dir -Recurse -Force }
    New-Item -ItemType Directory -Force $dir | Out-Null
    $steps = @(@{ do = 'wait'; ms = 2500 }, @{ do = 'until'; name = 'warm'; call = @{ cmd = 'where' }; key = 'warm'; ms = 30000 }) + $Before
    if ($how -eq 'button') {
        $steps += @{ do = 'click'; object = 'chromeClose'; natural = $true }
        # Without the button (the system title bar is on) the window is closed as the button would.
        $steps += @{ do = 'close'; natural = $true }
    } elseif ($how -eq 'spin') {
        # What Qt says when Windows will not make a window, as fast as the old loop made it say it.
        $steps += @{ do = 'spin'; times = 60 }
    } else {
        $steps += @{ do = 'close'; how = 'system'; natural = $true }
    }
    # Should the window not close, the driver's own timeout ends the run and that is the failure.
    $steps += @{ do = 'wait'; ms = 20000 }
    $script = Join-Path $dir 'steps.json'
    [IO.File]::WriteAllText($script, (ConvertTo-Json -InputObject $steps -Depth 6), $utf8)

    $env:PATH = "$qt\bin;" + $env:PATH
    $env:PORTAL_UI_SCRIPT = $script
    $env:PORTAL_UI_OUT = $dir
    $env:PORTAL_UI_TIMEOUT = '90'
    Remove-Item Env:\PORTAL_LIVE_SITES -ErrorAction SilentlyContinue
    if ($FromSource) { $env:PORTAL_QML_DIR = Join-Path $repo 'launcher\qml' } else { Remove-Item Env:\PORTAL_QML_DIR -ErrorAction SilentlyContinue }
    $p = Start-Process -FilePath $exe -ArgumentList @('-d', "`"$Fixture`"") -WindowStyle Hidden -PassThru `
        -RedirectStandardError (Join-Path $dir 'stderr.txt') -RedirectStandardOutput (Join-Path $dir 'stdout.txt')
    $handle = $p.Handle
    $results = Join-Path $dir 'results.json'
    $closedAt = $null
    $peakUser = 0; $peakGdi = 0; $peakHandles = 0
    $atClose = $null
    $samples = New-Object Collections.Generic.List[object]
    $clock = [Diagnostics.Stopwatch]::StartNew()
    while (-not $p.HasExited) {
        $user = [PortalClose.Gui]::GetGuiResources($handle, 1)
        $gdi = [PortalClose.Gui]::GetGuiResources($handle, 0)
        try { $p.Refresh(); $handles = $p.HandleCount; $cpu = $p.TotalProcessorTime.TotalMilliseconds } catch { break }
        $peakUser = [Math]::Max($peakUser, $user); $peakGdi = [Math]::Max($peakGdi, $gdi); $peakHandles = [Math]::Max($peakHandles, $handles)
        $samples.Add([pscustomobject]@{ ms = $clock.ElapsedMilliseconds; user = $user; gdi = $gdi; handles = $handles; cpuMs = [Math]::Round($cpu) })
        $there = if ($how -eq 'spin') { Select-String -LiteralPath (Join-Path $dir 'stderr.txt') -Pattern 'for a scripted check' -Quiet -ErrorAction SilentlyContinue } else { Test-Path $results }
        if (-not $closedAt -and $there) {
            $closedAt = $clock.ElapsedMilliseconds
            $atClose = $samples[-1]
        }
        if ($closedAt -and $clock.ElapsedMilliseconds - $closedAt -gt [Math]::Max($ExitBudgetMs * 3, 15000)) { break }
        Start-Sleep -Milliseconds 50
    }
    $leftRunning = -not $p.HasExited
    if ($leftRunning) { $p.Kill(); $p.WaitForExit(5000) | Out-Null }
    $exitMs = if ($closedAt -and -not $leftRunning) { $clock.ElapsedMilliseconds - $closedAt } else { $null }
    $samples | ConvertTo-Json -Depth 3 | Out-File (Join-Path $dir 'samples.json') -Encoding utf8
    # The spin check says the line itself; there only Windows' own refusals count.
    $failures = @(Select-String -LiteralPath (Join-Path $dir 'stderr.txt') -Pattern 'CreateWindowEx failed|Failed to create platform window for [A-Z]' -CaseSensitive -ErrorAction SilentlyContinue).Count
    $closed = $how -eq 'spin' -and $null -ne $closedAt
    if ($how -ne 'spin' -and (Test-Path $results)) {
        $r = Get-Content $results -Raw | ConvertFrom-Json
        $closed = [bool]($r.steps | Where-Object { $_.do -eq 'closed' })
    }
    $ok = $closed -and $null -ne $exitMs -and $exitMs -le $ExitBudgetMs -and $failures -eq 0 -and $peakUser -le $UserLimit -and $peakGdi -le $GdiLimit
    $cpuAfter = if ($atClose -and $samples.Count) { $samples[-1].cpuMs - $atClose.cpuMs } else { $null }
    [pscustomobject]@{
        How = $how; Ok = $ok; Closed = $closed; ExitMs = $exitMs; LeftRunning = $leftRunning
        UserAtClose = $atClose.user; GdiAtClose = $atClose.gdi; HandlesAtClose = $atClose.handles
        PeakUser = $peakUser; PeakGdi = $peakGdi; PeakHandles = $peakHandles
        CpuAfterCloseMs = $cpuAfter; WindowFailures = $failures; ExitCode = $(if ($leftRunning) { 'killed' } else { $p.ExitCode })
    }
}

$hows = if ($How -eq 'all') { @('button', 'system', 'spin') } else { @($How) }
$all = foreach ($h in $hows) { Invoke-Close $h }
$all | ConvertTo-Json | Out-File (Join-Path $Out 'close.json') -Encoding utf8
$all
if (@($all | Where-Object { -not $_.Ok }).Count) { exit 1 }
