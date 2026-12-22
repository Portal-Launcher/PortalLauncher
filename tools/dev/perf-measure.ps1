# SPDX-License-Identifier: GPL-3.0-only
# Hidden runs that measure what the launcher costs, for comparing two builds:
#
#   tools\dev\perf-measure.ps1 -Fixture C:\temp\perf -Out C:\temp\perf-out [-Rest 60] [-Rounds 20]
#
#   rest   the start (first frame, a useful Home, the warm-up), then each page at rest
#          for -Rest seconds: processor time, frames drawn and what woke the process;
#          then Home out of focus, minimized, hidden, and beside a running game
#   leak   -Rounds rounds through every page, an instance, the wardrobe, a Discover
#          project and Settings, with memory, handles, threads and objects after each
#   pages  how long each page takes to stand there whole, the first and second time
# Prints one table per run and leaves results.json and the steps under -Out.
param(
    [Parameter(Mandatory = $true)][string]$Fixture,
    [Parameter(Mandatory = $true)][string]$Out,
    [int]$Rest = 60,
    [int]$Rounds = 20,
    [string[]]$Runs = @('rest', 'leak', 'pages'),
    # Another build to measure, such as a copy kept from before a change.
    [string]$Exe,
    # Start the launcher once on the fixture before measuring, as for anyone who has used it before.
    [switch]$Primed,
    [switch]$FromSource
)

$ErrorActionPreference = 'Stop'
$Fixture = [IO.Path]::GetFullPath($Fixture)
$Out = [IO.Path]::GetFullPath($Out)
New-Item -ItemType Directory -Force $Out | Out-Null
$utf8 = New-Object Text.UTF8Encoding $false
$pages = @('home', 'library', 'discover', 'wardrobe', 'friends', 'settings', 'instance')

# The instance with the most in it, as the gate picks it.
$fullest = Get-ChildItem -LiteralPath (Join-Path $Fixture 'instances') -Directory |
    Where-Object { -not $_.Name.StartsWith('.') } |
    Sort-Object { @(Get-ChildItem -LiteralPath $_.FullName -Recurse -File -Force -ErrorAction SilentlyContinue).Count } -Descending |
    Select-Object -First 1

function Go([string]$page) {
    $go = @{ do = 'call'; cmd = 'go'; page = $page }
    if ($page -eq 'instance') { $go['args'] = @{ id = $fullest.Name } }
    return $go
}

function Invoke-Run([string]$name, $steps, [int]$timeout) {
    $dir = Join-Path $Out $name
    if (Test-Path $dir) { Remove-Item $dir -Recurse -Force }
    New-Item -ItemType Directory -Force $dir | Out-Null
    $script = Join-Path $dir 'steps.json'
    [IO.File]::WriteAllText($script, (ConvertTo-Json -InputObject $steps -Depth 8), $utf8)
    # A run writes into its data folder (what was opened, what was learned), so each starts from a fresh copy.
    $copy = Join-Path $dir 'fixture'
    $null = robocopy $Fixture $copy /E /NFL /NDL /NJH /NJS /NP /R:1 /W:1
    $cfg = Join-Path $copy 'portallauncher.cfg'
    $text = [IO.File]::ReadAllText($cfg) -replace '(?m)^InstanceDir=.*$', ('InstanceDir=' + (Join-Path $copy 'instances').Replace('\', '/'))
    [IO.File]::WriteAllText($cfg, $text, $utf8)
    $runner = Join-Path $PSScriptRoot 'run-ui-script.ps1'
    $more = @{}
    if ($Exe) { $more.Exe = $Exe }
    # A start that is not the first: the launcher has been opened once on this folder already.
    if ($Primed) {
        $prime = Join-Path $dir 'prime'
        $primeScript = Join-Path $dir 'prime.json'
        [IO.File]::WriteAllText($primeScript, (ConvertTo-Json -InputObject @(@{ do = 'wait'; ms = 40000 }) -Depth 3), $utf8)
        & $runner -Fixture $copy -Script $primeScript -Out $prime -Plain -TimeoutSec 90 -FromSource:$FromSource @more | Out-Null
    }
    & $runner -Fixture $copy -Script $script -Out $dir -Plain -TimeoutSec $timeout -FromSource:$FromSource @more | Out-File (Join-Path $dir 'run.log') -Encoding utf8
    $file = Join-Path $dir 'results.json'
    if (-not (Test-Path $file)) { Write-Warning "$name wrote no results"; return $null }
    return (Get-Content $file -Raw | ConvertFrom-Json)
}

$warm = @(
    @{ do = 'wait'; ms = 2500 },
    @{ do = 'until'; name = 'warm'; call = @{ cmd = 'where' }; key = 'warm'; ms = 60000 },
    @{ do = 'call'; cmd = 'where'; name = 'marks' },
    @{ do = 'wait'; ms = 5000 }
)

if ($Runs -contains 'rest') {
    $ms = $Rest * 1000
    $steps = [Collections.Generic.List[object]]::new()
    $warm | ForEach-Object { $steps.Add($_) }
    $steps.Add(@{ do = 'stats'; name = 'warm'; threads = $true })
    foreach ($page in $pages) {
        if ($page -ne 'home') { $steps.Add((Go $page)); $steps.Add(@{ do = 'wait'; ms = 6000 }) }
        $steps.Add(@{ do = 'wakes'; name = "rest-$page"; ms = $ms })
    }
    $steps.Add((Go 'home')); $steps.Add(@{ do = 'wait'; ms = 4000 })
    foreach ($state in 'inactive', 'minimized', 'hidden') {
        $steps.Add(@{ do = 'window'; state = $state; name = $state }); $steps.Add(@{ do = 'wait'; ms = 2000 })
        $steps.Add(@{ do = 'wakes'; name = "rest-$state"; ms = $ms })
        $steps.Add(@{ do = 'window'; state = 'normal' }); $steps.Add(@{ do = 'wait'; ms = 2000 })
    }
    # Beside a game: out of focus with a game up, past the half minute after which the launcher trims itself.
    $steps.Add(@{ do = 'stats'; name = 'before-game' })
    $steps.Add(@{ do = 'game'; on = $true }); $steps.Add(@{ do = 'window'; state = 'inactive' })
    $steps.Add(@{ do = 'wait'; ms = 36000 })
    $steps.Add(@{ do = 'stats'; name = 'game-trimmed' })
    $steps.Add(@{ do = 'wakes'; name = 'rest-game'; ms = $ms })
    $steps.Add(@{ do = 'game'; on = $false }); $steps.Add(@{ do = 'window'; state = 'normal' })
    $steps.Add(@{ do = 'wait'; ms = 3000 })
    $steps.Add(@{ do = 'stats'; name = 'end'; threads = $true })
    $r = Invoke-Run 'rest' $steps.ToArray() ($Rest * 14 + 200)
    if ($r) {
        $marks = $r.steps | Where-Object { $_.name -eq 'marks' } | Select-Object -First 1
        $m = if ($marks) { $marks.value | ConvertFrom-Json } else { $null }
        $epoch = ($r.steps | Where-Object { $_.do -eq 'stats' } | Select-Object -First 1).epochAtStart
        $warmStep = $r.steps | Where-Object { $_.name -eq 'warm' -and $_.do -eq 'until' }
        ''
        'start: first frame {0:N0} ms, window loaded {1:N0} ms, Home useful {2:N0} ms, warm-up over {3:N0} ms' -f $r.firstFrameMs, $r.startupMs, ($m.marks.useful - $epoch), ($m.marks.warm - $epoch)
        $rows = foreach ($s in ($r.steps | Where-Object { $_.do -eq 'wakes' })) {
            $topTimer = ($s.timers.PSObject.Properties | Select-Object -First 3 | ForEach-Object { '{0} x{1}' -f $_.Name, $_.Value }) -join '; '
            [pscustomobject]@{
                State = $s.name -replace '^rest-', ''; CpuMs = $s.spent.cpuMs; GuiMs = $s.spent.guiCpuMs
                'Core%' = [Math]::Round(100 * $s.spent.cpuMs / $s.ms, 3); Frames = $s.frames
                Timers = ($s.timers.PSObject.Properties | Measure-Object Value -Sum).Sum
                Msgs = ($s.messages.PSObject.Properties | Measure-Object Value -Sum).Sum
                Running = @($s.running).Count; Top = $topTimer
            }
        }
        $rows | Format-Table -AutoSize | Out-String -Width 250
        foreach ($s in ($r.steps | Where-Object { $_.do -eq 'stats' })) {
            '{0,-14} private {1,6:N1} MB  working {2,6:N1} MB  threads {3,3}  handles {4,5}  USER {5,4}  GDI {6,4}  objects {7}' -f $s.name, $s.privateMB, $s.workingMB, $s.threads, $s.handles, $s.userObjects, $s.gdiObjects, $s.alive
        }
    }
}

if ($Runs -contains 'leak') {
    $steps = [Collections.Generic.List[object]]::new()
    $warm | ForEach-Object { $steps.Add($_) }
    $steps.Add(@{ do = 'stats'; name = 'round-0' })
    for ($i = 1; $i -le $Rounds; $i++) {
        foreach ($page in 'library', 'discover', 'wardrobe', 'friends', 'settings', 'instance', 'home') {
            $steps.Add((Go $page)); $steps.Add(@{ do = 'wait'; ms = 1200 })
        }
        # A Discover project and back, a wardrobe outfit list, the instance's mods tab.
        $steps.Add(@{ do = 'call'; cmd = 'go'; page = 'discover'; args = @{ projectId = 'sodium'; type = 'mod' } }); $steps.Add(@{ do = 'wait'; ms = 2500 })
        $steps.Add(@{ do = 'call'; cmd = 'go'; page = 'instance'; args = @{ id = $fullest.Name; tab = 'content' } }); $steps.Add(@{ do = 'wait'; ms = 2000 })
        $steps.Add((Go 'home')); $steps.Add(@{ do = 'wait'; ms = 1500 })
        if ($i % 5 -eq 0 -or $i -eq 1) { $steps.Add(@{ do = 'wait'; ms = 3000 }); $steps.Add(@{ do = 'stats'; name = "round-$i" }) }
    }
    $r = Invoke-Run 'leak' $steps.ToArray() ($Rounds * 40 + 200)
    if ($r) {
        ''
        'leak, {0} rounds' -f $Rounds
        foreach ($s in ($r.steps | Where-Object { $_.do -eq 'stats' })) {
            '{0,-9} private {1,6:N1} MB  working {2,6:N1} MB  threads {3,3}  handles {4,5}  USER {5,4}  GDI {6,4}  objects {7,7}' -f $s.name, $s.privateMB, $s.workingMB, $s.threads, $s.handles, $s.userObjects, $s.gdiObjects, $s.alive
        }
    }
}

if ($Runs -contains 'pages') {
    $steps = [Collections.Generic.List[object]]::new()
    # No warm-up here: the first open of each page is what a person waits for when they are quick.
    # Off at the first step, before the warmer has had a quiet moment to build anything.
    $steps.Add(@{ do = 'call'; cmd = 'warm'; on = $false })
    $steps.Add(@{ do = 'wait'; ms = 4500 })
    $steps.Add(@{ do = 'stats'; name = 'mem-start' })
    foreach ($round in 'first', 'second') {
        foreach ($page in $pages) {
            if ($page -eq 'home' -and $round -eq 'first') { continue }
            $steps.Add((Go $page))
            $steps.Add(@{ do = 'frames'; name = "$round-$page"; ms = 1500 })
            $steps.Add(@{ do = 'call'; cmd = 'where'; name = "took-$round-$page" })
            $steps.Add(@{ do = 'wait'; ms = 1500 })
            if ($round -eq 'first') { $steps.Add(@{ do = 'stats'; name = "mem-$page" }) }
        }
    }
    $r = Invoke-Run 'pages' $steps.ToArray() 300
    if ($r) {
        ''
        'page opens, nothing built ahead (first) and again (second)'
        $rows = foreach ($round in 'first', 'second') {
            foreach ($page in $pages) {
                $took = $r.steps | Where-Object { $_.name -eq "took-$round-$page" } | Select-Object -First 1
                $fr = $r.steps | Where-Object { $_.name -eq "$round-$page" } | Select-Object -First 1
                if (-not $took) { continue }
                $w = $took.value | ConvertFrom-Json
                [pscustomobject]@{ Round = $round; Page = $page; TookMs = $w.tookMs; WorstFrameMs = $fr.maxMs; GuiCpuMs = $fr.spent.guiCpuMs; Made = $fr.spent.made }
            }
        }
        $rows | Format-Table -AutoSize | Out-String -Width 200
        'private memory after each first open (MB, and what that page added)'
        $last = $null
        foreach ($name in @('start') + $pages) {
            $s = $r.steps | Where-Object { $_.do -eq 'stats' -and $_.name -eq "mem-$name" } | Select-Object -First 1
            if (-not $s) { continue }
            $added = if ($null -ne $last) { '{0:+0.0;-0.0}' -f ($s.privateMB - $last) } else { '' }
            '  {0,-9} {1,6:N1} {2,7}   objects {3}' -f $name, $s.privateMB, $added, $s.alive
            $last = $s.privateMB
        }
    }
}
