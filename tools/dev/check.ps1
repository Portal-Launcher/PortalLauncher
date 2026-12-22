# SPDX-License-Identifier: GPL-3.0-only
# One command that says whether this tree is fit to hand over.
#
#   tools\dev\check.ps1              build, unit tests, then a hidden walk of every page
#   tools\dev\check.ps1 -NoBuild     the tests and the walk only
#   tools\dev\check.ps1 -Out D:\x    where the fixture, screenshots and logs go
#
# The walk starts the launcher unseen (run-ui-script.ps1) against a throwaway
# data folder (make-fixture.ps1), opens every page the new window offers and
# fails on any of these: a QML warning, a page that did not open, a frame over
# budget while a page opens, a page that keeps drawing once it has settled.
# Then it closes the window the way a person does (close-check.ps1) and fails
# when the process is not gone within a few seconds.
# It ends with one table and a sheet of screenshots, and exits 1 on a failure.
param(
    [switch]$NoBuild,
    [switch]$NoTests,
    # Load the QML from launcher\qml instead of the copy built into the exe.
    [switch]$FromSource,
    [string]$Out = (Join-Path $env:TEMP 'portal-check'),
    [int]$Jobs = 8,
    # Pages that have to be there. Empty means whatever this build offers.
    [string[]]$Expect = @(),
    # The worst frame allowed while a page opens, in milliseconds.
    [double]$OpenBudgetMs = 100,
    # Frames a settled page may still draw in two seconds.
    [int]$IdleFrames = 6,
    [int]$StartBudgetMs = 1500,
    # Private memory the launcher may hold on Home once the warm-up is over, with the gate's fixture.
    [int]$RestMemoryMB = 450,
    # Walks every page again on a library of a thousand instances, with the same budgets.
    [switch]$Stress,
    [int]$StressCount = 1024,
    # Threads the launcher may have at once during that walk.
    [int]$StressThreads = 250,
    # From closing the window to the process being gone.
    [int]$CloseBudgetMs = 5000
)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$Out = [IO.Path]::GetFullPath($Out)
New-Item -ItemType Directory -Force $Out | Out-Null
$utf8 = New-Object Text.UTF8Encoding $false
$rows = New-Object Collections.Generic.List[object]
$failed = 0

function Add-Row([string]$what, [bool]$ok, [string]$detail) {
    $rows.Add([pscustomobject]@{ Check = $what; Result = $(if ($ok) { 'ok' } else { 'FAIL' }); Detail = $detail })
    if (-not $ok) { $script:failed++ }
}

function Show-AndLeave {
    ''
    ($rows | Format-Table -AutoSize -Wrap | Out-String -Width 160).Trim()
    ''
    if ($failed -gt 0) { "$failed failed. Logs and screenshots: $Out"; exit 1 }
    "All good. Screenshots: $Out"
    exit 0
}

$qt = Join-Path $env:USERPROFILE 'Qt\6.10.2\msvc2022_64'
$qtFile = Join-Path $repo 'qt-dir.txt'
if (Test-Path $qtFile) { $qt = (Get-Content $qtFile -TotalCount 1).Trim() }

# Build
if (-not $NoBuild) {
    $started = Get-Date
    $log = Join-Path $Out 'build.log'
    $local = Join-Path $repo 'build-fork.cmd'
    if (Test-Path $local) {
        cmd /c "`"$local`" -- -j $Jobs > `"$log`" 2>&1"
    } else {
        cmd /c "cmake --build `"$(Join-Path $repo 'build')`" --config Release -j $Jobs > `"$log`" 2>&1"
    }
    $ok = ($LASTEXITCODE -eq 0)
    $detail = '{0:N0} s' -f ((Get-Date) - $started).TotalSeconds
    if (-not $ok) {
        $first = Select-String -LiteralPath $log -Pattern '(: error |: fatal error |FAILED:)' | Select-Object -First 1
        if ($first) { $detail = $first.Line.Trim() }
    }
    Add-Row 'build' $ok $detail
    if (-not $ok) { Show-AndLeave }
}

$exe = Join-Path $repo 'build\Release\portallauncher.exe'
if (-not (Test-Path $exe)) {
    Add-Row 'launcher' $false "nothing built at $exe"
    Show-AndLeave
}

# Unit tests
if (-not $NoTests) {
    $log = Join-Path $Out 'tests.log'
    $oldPath = $env:PATH
    $env:PATH = "$qt\bin;" + $env:PATH
    Push-Location (Join-Path $repo 'build')
    try {
        cmd /c "ctest -C Release --output-on-failure > `"$log`" 2>&1"
        $code = $LASTEXITCODE
    } finally {
        Pop-Location
        $env:PATH = $oldPath
    }
    $summary = Select-String -LiteralPath $log -Pattern 'tests passed' | Select-Object -Last 1
    $detail = if ($summary) { $summary.Line.Trim() } else { 'no summary, see tests.log' }
    if ($code -ne 0) {
        $names = @(Select-String -LiteralPath $log -Pattern '^\s*\d+ - (\S+) \(' | ForEach-Object { $_.Matches[0].Groups[1].Value })
        if ($names.Count) { $detail += ' (' + ($names -join ', ') + ')' }
    }
    Add-Row 'unit tests' ($code -eq 0) $detail
}

# A fresh fixture every time, so a run never inherits what the last one did.
$fixture = Join-Path $Out 'fixture'
& (Join-Path $PSScriptRoot 'make-fixture.ps1') -Out $fixture -Count 20 -Content | Out-File (Join-Path $Out 'fixture.log') -Encoding utf8
# Friends, packs and Minecraft players for the friend profile at the end of the walk. Replies
# written down, read only when the walk asks for them; nothing goes to Modrinth or Mojang.
& (Join-Path $PSScriptRoot 'friends-fixture.ps1') -Fixture $fixture | Out-File (Join-Path $Out 'friends-fixture.log') -Encoding utf8

# The instance page is opened on the fullest instance the fixture has.
$fullest = Get-ChildItem -LiteralPath (Join-Path $fixture 'instances') -Directory |
    Sort-Object { (Get-ChildItem -LiteralPath $_.FullName -Recurse -File -Force -ErrorAction SilentlyContinue | Measure-Object Length -Sum).Sum } -Descending |
    Select-Object -First 1

function Invoke-Walk([string]$name, $steps) {
    $dir = Join-Path $Out $name
    if (Test-Path $dir) { Remove-Item $dir -Recurse -Force }
    New-Item -ItemType Directory -Force $dir | Out-Null
    $script = Join-Path $dir 'steps.json'
    [IO.File]::WriteAllText($script, (ConvertTo-Json -InputObject $steps -Depth 6), $utf8)
    $runner = Join-Path $PSScriptRoot 'run-ui-script.ps1'
    if ($FromSource) {
        & $runner -Fixture $fixture -Script $script -Out $dir -Plain -FromSource | Out-File (Join-Path $dir 'run.log') -Encoding utf8
    } else {
        & $runner -Fixture $fixture -Script $script -Out $dir -Plain | Out-File (Join-Path $dir 'run.log') -Encoding utf8
    }
    $file = Join-Path $dir 'results.json'
    if (-not (Test-Path $file)) { return $null }
    return (Get-Content $file -Raw | ConvertFrom-Json)
}

# Qt's own complaints go to stderr, not to the engine's warnings: "QQuickItem::stackBefore: ...",
# a qt.qml or qt.quick category, a .qml file and line. The launcher's own categories are left alone.
function Get-QtWarnings([string]$name) {
    $err = Join-Path (Join-Path $Out $name) 'stderr.txt'
    if (-not (Test-Path -LiteralPath $err)) { return @() }
    return @(Get-Content -LiteralPath $err | ForEach-Object { ($_ -replace '\x1b\[[0-9;]*m', '').Trim() } |
        Where-Object { $_ -match '\s[WC]:\s' -and ($_ -match '\s[WC]:\s+"?Q[A-Z]\w*::\w+' -or $_ -match '\[qt\.(qml|quick|scenegraph)' -or $_ -match '\.qml:\d+') } |
        ForEach-Object { $_ -replace '^\s*[\d.]+\s+', '' })
}

# What a "where" step answered: the open page and the pages on offer.
function Read-Where($result, [string]$name) {
    $step = $result.steps | Where-Object { $_.do -eq 'call' -and $_.name -eq $name } | Select-Object -First 1
    if (-not $step -or $step.value -isnot [string]) { return $null }
    try { return ($step.value | ConvertFrom-Json) } catch { return $null }
}

# First a short run that only asks which pages there are. Going to a page that
# is not offered can open one of the old dialogs, and nothing may show on screen.
$first = Invoke-Walk 'probe' @(@{ do = 'wait'; ms = 1500 }, @{ do = 'call'; cmd = 'where'; name = 'start' })
if (-not $first) {
    Add-Row 'start' $false 'the launcher wrote no results (see probe\stderr.txt)'
    Show-AndLeave
}
$start = Read-Where $first 'start'
if (-not $start) {
    Add-Row 'start' $false 'this build does not answer the "where" step'
    Show-AndLeave
}
Add-Row 'start' ($first.firstFrameMs -le $StartBudgetMs) ('first frame after {0:N0} ms (budget {1})' -f $first.firstFrameMs, $StartBudgetMs)

$offered = @($start.pages)
$missing = @($Expect | Where-Object { $offered -notcontains $_ })
$detail = $offered -join ', '
if ($missing.Count) { $detail = 'missing ' + ($missing -join ', ') + '; has ' + $detail }
Add-Row 'pages' ($missing.Count -eq 0) $detail

$order = @('home', 'library', 'discover', 'wardrobe', 'friends', 'settings', 'instance' | Where-Object { $offered -contains $_ })
$steps = New-Object Collections.Generic.List[object]
$steps.Add(@{ do = 'wait'; ms = 2500 })
# The pages and the palette are built ahead in quiet moments after start; measuring while that is
# going on measures the warm-up, so the walk waits for it to end.
$steps.Add(@{ do = 'until'; name = 'warm'; call = @{ cmd = 'where' }; key = 'warm'; ms = 30000 })
# Once the warm-up is over the window has nothing to draw: pages built out of sight used to keep
# it drawing for seconds (pictures fading in where nobody could see them). And what it holds then.
# The version lists are read in the first seconds after the warm-up, so the look starts after them.
$steps.Add(@{ do = 'wait'; ms = 3000 })
$steps.Add(@{ do = 'idle'; name = 'rest-after-warm'; ms = 4000 })
$steps.Add(@{ do = 'stats'; name = 'rest-memory' })
foreach ($page in $order) {
    $go = @{ do = 'call'; cmd = 'go'; page = $page }
    if ($page -eq 'instance') {
        if (-not $fullest) { continue }
        $go['args'] = @{ id = $fullest.Name }
    }
    $steps.Add($go)
    $steps.Add(@{ do = 'frames'; name = "open-$page"; ms = 900 })
    $steps.Add(@{ do = 'wait'; ms = 900 })
    $steps.Add(@{ do = 'call'; cmd = 'where'; name = "at-$page" })
    $steps.Add(@{ do = 'shot'; name = $page })
    # A page may still be busy right after it opens (a server being asked, a figure
    # finishing its turn), so it is looked at twice and only the later look counts.
    $steps.Add(@{ do = 'idle'; name = "early-$page"; ms = 2000 })
    $steps.Add(@{ do = 'wait'; ms = 4000 })
    $steps.Add(@{ do = 'idle'; name = "idle-$page"; ms = 2000 })
    if ($page -eq 'settings') {
        # The pointer resting on each section, as a person going down the list does. A section
        # with a changed setting builds its tip then, which once read its place from nothing.
        foreach ($key in 'general', 'appearance', 'minecraft', 'performance', 'mods', 'folders', 'network', 'accounts', 'sync', 'storage', 'privacy', 'shortcuts', 'about') {
            $steps.Add(@{ do = 'move'; object = "settingsNav-$key"; settle = 250 })
        }
        $steps.Add(@{ do = 'move'; x = 640; y = 6; settle = 600 })
    }
}

# A friend's profile, opened over the Friends page the way a click on their row opens it: the
# replies stand in for Modrinth and Mojang, and the friend is the one with months of history.
$profileWalk = $offered -contains 'friends'
if ($profileWalk) {
    $avatars = Join-Path $repo '..\ui-lab\art\avatars'
    $steps.Add(@{ do = 'call'; cmd = 'go'; page = 'friends' })
    $steps.Add(@{ do = 'wait'; ms = 600 })
    $steps.Add(@{ do = 'call'; cmd = 'friends'; what = 'mojang'; dir = (Join-Path $fixture 'mojang-replies'); watch = $false })
    $steps.Add(@{ do = 'call'; cmd = 'friends'; what = 'replay'; dir = (Join-Path $fixture 'friends-replies'); dataset = 'real'; avatars = $avatars })
    $steps.Add(@{ do = 'wait'; ms = 3000 })
    $steps.Add(@{ do = 'call'; cmd = 'invoke'; name = 'openProfile'; args = @('FxMoss10', $false) })
    $steps.Add(@{ do = 'frames'; name = 'open-profile'; ms = 900 })
    $steps.Add(@{ do = 'wait'; ms = 1500 })
    $steps.Add(@{ do = 'call'; cmd = 'probe'; name = 'at-profile' })
    $steps.Add(@{ do = 'shot'; name = 'profile' })
    $steps.Add(@{ do = 'idle'; name = 'early-profile'; ms = 2000 })
    $steps.Add(@{ do = 'wait'; ms = 4000 })
    $steps.Add(@{ do = 'idle'; name = 'idle-profile'; ms = 2000 })
}

$walk = Invoke-Walk 'walk' $steps.ToArray()
if (-not $walk) {
    Add-Row 'walk' $false 'the launcher wrote no results (see walk\stderr.txt)'
    Show-AndLeave
}
if ($walk.timedOut) { Add-Row 'walk' $false 'timed out before the last step' }

$warnings = @($walk.qmlWarnings | Where-Object { $_ })
$detail = "$($warnings.Count)"
if ($warnings.Count) { $detail += ': ' + (($warnings | Select-Object -First 3) -join ' | ') }
Add-Row 'qml warnings' ($warnings.Count -eq 0) $detail

# Each wrapped on its own: a function that finds nothing hands back $null, and @($null + $null) counts one.
$qtWarnings = @(Get-QtWarnings 'probe') + @(Get-QtWarnings 'walk')
$detail = "$($qtWarnings.Count) in stderr"
if ($qtWarnings.Count) { $detail += ': ' + (($qtWarnings | Select-Object -First 2) -join ' | ') }
Add-Row 'qt warnings' ($qtWarnings.Count -eq 0) $detail

$warm = $walk.steps | Where-Object { $_.do -eq 'until' -and $_.name -eq 'warm' } | Select-Object -First 1
if ($warm) {
    $detail = 'over after {0:N1} s' -f ($warm.waitedMs / 1000)
    if (-not $warm.reached) { $detail += ', still going when the walk started' }
    Add-Row 'warm-up' ([bool]$warm.reached) $detail
}
$rest = $walk.steps | Where-Object { $_.do -eq 'idle' -and $_.name -eq 'rest-after-warm' } | Select-Object -First 1
if ($rest) {
    Add-Row 'at rest' ($rest.frames -le $IdleFrames) ('{0} frames in 4 s, from 3 s after the warm-up (allowed {1})' -f $rest.frames, $IdleFrames)
}
$held = $walk.steps | Where-Object { $_.do -eq 'stats' -and $_.name -eq 'rest-memory' } | Select-Object -First 1
if ($held -and $null -ne $held.privateMB) {
    Add-Row 'memory at rest' ($held.privateMB -le $RestMemoryMB) ('{0:N0} MB private, {1:N0} MB working set (ceiling {2} MB private)' -f $held.privateMB, $held.workingMB, $RestMemoryMB)
}

foreach ($page in $order) {
    $at = Read-Where $walk "at-$page"
    $open = $walk.steps | Where-Object { $_.do -eq 'frames' -and $_.name -eq "open-$page" } | Select-Object -First 1
    $idle = $walk.steps | Where-Object { $_.do -eq 'idle' -and $_.name -eq "idle-$page" } | Select-Object -First 1
    $early = $walk.steps | Where-Object { $_.do -eq 'idle' -and $_.name -eq "early-$page" } | Select-Object -First 1
    if (-not $at -or $at.page -ne $page) {
        Add-Row $page $false 'did not open'
        continue
    }
    $notes = @()
    $ok = $true
    if ($open) {
        $notes += 'worst frame {0:N1} ms' -f $open.maxMs
        if ($open.maxMs -gt $OpenBudgetMs) { $ok = $false; $notes[-1] += " (budget $OpenBudgetMs)" }
    }
    if ($idle) {
        $notes += "$($idle.frames) frames at rest"
        if ($idle.frames -gt $IdleFrames) { $ok = $false; $notes[-1] += " (allowed $IdleFrames)" }
        elseif ($early -and $early.frames -gt $IdleFrames) { $notes[-1] += " ($($early.frames) in the first seconds)" }
    }
    Add-Row $page $ok ($notes -join ', ')
}

if ($profileWalk) {
    $seen = Read-Where $walk 'at-profile'
    $open = $walk.steps | Where-Object { $_.do -eq 'frames' -and $_.name -eq 'open-profile' } | Select-Object -First 1
    $idle = $walk.steps | Where-Object { $_.do -eq 'idle' -and $_.name -eq 'idle-profile' } | Select-Object -First 1
    if (-not $seen -or -not $seen.profile -or $seen.profile.userId -ne 'FxMoss10') {
        Add-Row 'friend profile' $false 'did not open'
    } else {
        $ok = $true
        $notes = @("{0}, {1} names, {2} skins, {3} capes" -f $seen.profile.title, @($seen.profile.names).Count, $seen.profile.skins, $seen.profile.capes)
        if (@($seen.profile.names).Count -lt 2 -or $seen.profile.skins -lt 3) { $ok = $false; $notes[-1] += ' (the history did not load)' }
        if ($open) {
            $notes += 'worst frame {0:N1} ms' -f $open.maxMs
            if ($open.maxMs -gt $OpenBudgetMs) { $ok = $false; $notes[-1] += " (budget $OpenBudgetMs)" }
        }
        if ($idle) {
            $notes += "$($idle.frames) frames at rest"
            if ($idle.frames -gt $IdleFrames) { $ok = $false; $notes[-1] += " (allowed $IdleFrames)" }
        }
        Add-Row 'friend profile' $ok ($notes -join ', ')
    }
}

# Closing the window the way a person does has to end the process within a few seconds, with
# the window manager and drawing objects it holds in bounds. Closing once looped for a minute,
# asking Windows to make the window again about 500 times a second, until Windows refused the
# process any more. The third close has Qt say that Windows would not make a window, the way the
# loop did, and the launcher has to give up and leave.
$closeOut = Join-Path $Out 'close'
$closeArgs = @{ Fixture = $fixture; Out = $closeOut; ExitBudgetMs = $CloseBudgetMs }
if ($FromSource) { $closeArgs.FromSource = $true }
& (Join-Path $PSScriptRoot 'close-check.ps1') @closeArgs | Out-File (Join-Path $Out 'close.log') -Encoding utf8
$closes = @()
if (Test-Path (Join-Path $closeOut 'close.json')) { $closes = @(Get-Content (Join-Path $closeOut 'close.json') -Raw | ConvertFrom-Json | ForEach-Object { $_ }) }
if (-not $closes.Count) { Add-Row 'close' $false 'the close check wrote nothing (see close.log)' }
foreach ($c in $closes) {
    $what = switch ($c.How) { 'button' { 'close (button)' } 'system' { 'close (Alt+F4)' } default { 'close (no window)' } }
    if ($c.LeftRunning) {
        $detail = 'still running {0:N0} s after, killed; {1} window failures, {2} USER objects' -f 15, $c.WindowFailures, $c.PeakUser
    } else {
        $detail = 'gone {0:N0} ms after, USER {1} GDI {2} at most, {3} window failures' -f $c.ExitMs, $c.PeakUser, $c.PeakGdi, $c.WindowFailures
    }
    Add-Row $what ([bool]$c.Ok) $detail
}

# The same walk on a big library, started fresh: the instances still come in while the
# first pages open, and they have no uuid yet, as when another launcher made them.
if ($Stress) {
    $small = $fixture
    $fixture = Join-Path $Out 'fixture-stress'
    & (Join-Path $PSScriptRoot 'make-fixture.ps1') -Out $fixture -Count $StressCount | Out-File (Join-Path $Out 'fixture-stress.log') -Encoding utf8
    $sampler = Start-Job -ArgumentList $fixture -ScriptBlock {
        param($fx)
        $proc = $null
        $deadline = (Get-Date).AddSeconds(60)
        while (-not $proc -and (Get-Date) -lt $deadline) {
            $hit = Get-CimInstance Win32_Process -Filter "Name like 'portallauncher%'" | Where-Object { $_.CommandLine -like "*$fx`"*" } | Select-Object -First 1
            if ($hit) { $proc = Get-Process -Id $hit.ProcessId -ErrorAction SilentlyContinue }
            if (-not $proc) { Start-Sleep -Milliseconds 50 }
        }
        if (-not $proc) { return }
        while (-not $proc.HasExited) {
            $proc.Refresh()
            try { [pscustomobject]@{ Threads = $proc.Threads.Count; WorkingMB = $proc.WorkingSet64 / 1MB } } catch { break }
            Start-Sleep -Milliseconds 500
        }
    }
    $stressWalk = Invoke-Walk 'stress' $steps.ToArray()
    $samples = @(Receive-Job $sampler -Wait -AutoRemoveJob)
    $fixture = $small
    if (-not $stressWalk) {
        Add-Row 'stress walk' $false 'the launcher wrote no results (see stress\stderr.txt)'
    } else {
        if ($stressWalk.timedOut) { Add-Row 'stress walk' $false 'timed out before the last step' }
        Add-Row 'stress start' ($stressWalk.firstFrameMs -le $StartBudgetMs) ('{0} instances, first frame after {1:N0} ms (budget {2})' -f $StressCount, $stressWalk.firstFrameMs, $StartBudgetMs)
        $warnings = @($stressWalk.qmlWarnings | Where-Object { $_ })
        Add-Row 'stress qml warnings' ($warnings.Count -eq 0) ("$($warnings.Count)" + $(if ($warnings.Count) { ': ' + (($warnings | Select-Object -First 3) -join ' | ') } else { '' }))
        foreach ($page in $order) {
            $at = Read-Where $stressWalk "at-$page"
            $open = $stressWalk.steps | Where-Object { $_.do -eq 'frames' -and $_.name -eq "open-$page" } | Select-Object -First 1
            $idle = $stressWalk.steps | Where-Object { $_.do -eq 'idle' -and $_.name -eq "idle-$page" } | Select-Object -First 1
            if (-not $at -or $at.page -ne $page) {
                Add-Row "stress $page" $false 'did not open'
                continue
            }
            $ok = $true
            $notes = @()
            if ($open) {
                $notes += 'worst frame {0:N1} ms' -f $open.maxMs
                if ($open.maxMs -gt $OpenBudgetMs) { $ok = $false; $notes[-1] += " (budget $OpenBudgetMs)" }
            }
            if ($idle) {
                $notes += "$($idle.frames) frames at rest"
                if ($idle.frames -gt $IdleFrames) { $ok = $false; $notes[-1] += " (allowed $IdleFrames)" }
            }
            Add-Row "stress $page" $ok ($notes -join ', ')
        }
    }
    if ($samples.Count) {
        $peak = ($samples | Measure-Object Threads -Maximum).Maximum
        $last = $samples[-1]
        Add-Row 'stress threads' ($peak -le $StressThreads) ('{0} at the end, {1} at most (allowed {2})' -f $last.Threads, $peak, $StressThreads)
        Add-Row 'stress memory' $true ('working set {0:N0} MB at the end, {1:N0} MB at most' -f $last.WorkingMB, ($samples | Measure-Object WorkingMB -Maximum).Maximum)
    } else {
        Add-Row 'stress threads' $false 'could not watch the process'
    }
}

# Every page on one sheet, for a quick look.
$shots = @(@($order) + @('profile') | ForEach-Object { Join-Path (Join-Path $Out 'walk') "$_.png" } | Where-Object { Test-Path $_ })
if ($shots.Count) {
    Add-Type -AssemblyName System.Drawing
    $cols = [Math]::Min(3, $shots.Count)
    $lines = [int][Math]::Ceiling($shots.Count / $cols)
    $w = 640; $h = 400; $pad = 12; $label = 26
    $sheet = New-Object Drawing.Bitmap (($w + $pad) * $cols + $pad), (($h + $label + $pad) * $lines + $pad)
    $g = [Drawing.Graphics]::FromImage($sheet)
    $g.Clear([Drawing.Color]::FromArgb(255, 18, 18, 22))
    $g.InterpolationMode = [Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
    $font = New-Object Drawing.Font 'Segoe UI', 11
    for ($i = 0; $i -lt $shots.Count; $i++) {
        $x = $pad + ($i % $cols) * ($w + $pad)
        $y = $pad + [int][Math]::Floor($i / $cols) * ($h + $label + $pad)
        $img = [Drawing.Image]::FromFile($shots[$i])
        $g.DrawString([IO.Path]::GetFileNameWithoutExtension($shots[$i]), $font, [Drawing.Brushes]::Gainsboro, $x, $y)
        $g.DrawImage($img, $x, $y + $label, $w, $h)
        $img.Dispose()
    }
    $font.Dispose(); $g.Dispose()
    $sheet.Save((Join-Path $Out 'sheet.png'), [Drawing.Imaging.ImageFormat]::Png)
    $sheet.Dispose()
}

Show-AndLeave
