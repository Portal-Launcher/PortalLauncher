# SPDX-License-Identifier: GPL-3.0-only
# Hidden runs of the built launcher, each against a throwaway data folder of its own, for what
# round 3's reliability review found:
#
#   export     a Modrinth and a CurseForge pack of an instance that was never started carry the
#              game version and the loader
#   held       closing the window while a copy is being made asks first; "Stop them and quit"
#              leaves no part of the copy behind
#   reopen     a copy that finished, then close: the window closes at once, and the next start
#              finds the copy whole and no damaged file
#   bin        remove, undo, and a recycle bin that refuses (the scripted stand-in, never the real one)
#   world      a world backup into a folder that cannot be made says what failed, and nothing else
#
# Used by ctest (ShellReliability). Needs a launcher built with Launcher_UI_DRIVER. Everything
# happens under -Work; the real data folder is never read or written.
param(
    [Parameter(Mandatory = $true)][string]$Exe,
    [Parameter(Mandatory = $true)][string]$Repo,
    [string]$Work = (Join-Path ([IO.Path]::GetTempPath()) ('portal-reliability-' + [Guid]::NewGuid().ToString('N').Substring(0, 8))),
    [string[]]$Only = @(),
    [int]$TimeoutSec = 60,
    [switch]$Keep,
    # Load the QML from launcher\qml instead of the copy built into the exe.
    [switch]$FromSource
)

$ErrorActionPreference = 'Stop'
$utf8 = New-Object Text.UTF8Encoding $false
$problems = New-Object Collections.Generic.List[string]
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem

if (-not (Test-Path $Exe)) { throw "No launcher at $Exe" }
$Work = [IO.Path]::GetFullPath($Work).TrimEnd('\')
if ($Work -notlike '*\Temp\*') { throw 'The work folder has to be under a temp folder.' }
if (Test-Path $Work) { Remove-Item -LiteralPath $Work -Recurse -Force }
New-Item -ItemType Directory -Force $Work | Out-Null
$source = Join-Path $Work 'empty-source'
New-Item -ItemType Directory -Force $source | Out-Null

$qt = $null
$qtFile = Join-Path $Repo 'qt-dir.txt'
if (Test-Path $qtFile) { $qt = (Get-Content $qtFile -TotalCount 1).Trim() }
if (-not $qt) { $qt = Join-Path $env:USERPROFILE 'Qt\6.10.2\msvc2022_64' }
$env:PATH = "$qt\bin;" + $env:PATH
if ($FromSource) { $env:PORTAL_QML_DIR = Join-Path $Repo 'launcher\qml' } else { Remove-Item Env:\PORTAL_QML_DIR -ErrorAction SilentlyContinue }
Remove-Item Env:\PORTAL_UI_FAIL -ErrorAction SilentlyContinue

function Text([string]$path, [string]$text) {
    New-Item -ItemType Directory -Force (Split-Path $path) | Out-Null
    [IO.File]::WriteAllText($path, $text, $utf8)
}
function Problem([string]$case, [string]$what) { $problems.Add("${case}: $what") }
function W($ms) { @{ do = 'wait'; ms = $ms } }
function C($cmd, $extra = @{}) { $h = @{ do = 'call'; cmd = $cmd }; foreach ($k in $extra.Keys) { $h[$k] = $extra[$k] }; $h }
function Until($cmd, $key, $name, $ms = 20000, $extra = @{}) {
    $call = @{ cmd = $cmd }; foreach ($k in $extra.Keys) { $call[$k] = $extra[$k] }
    @{ do = 'until'; name = $name; call = $call; key = $key; ms = $ms }
}
# Library state has no "loaded" until the list is in; every run starts by waiting for it.
$loaded = @((W 1500), (Until 'libraryState' 'loaded' 'loaded'))

function New-Fixture([string]$case) {
    $fixture = Join-Path (Join-Path $Work $case) 'fixture'
    & (Join-Path $Repo 'tools\dev\make-fixture.ps1') -Out $fixture -Source $source -Count 4 | Out-Null
    return $fixture
}

# One hidden run. Returns the results, with the exit code and the stderr file added.
function Invoke-Run([string]$case, [string]$fixture, $steps, [hashtable]$extraEnv = @{}, [string]$runName = 'out') {
    $out = Join-Path (Join-Path $Work $case) $runName
    New-Item -ItemType Directory -Force $out | Out-Null
    $script = Join-Path $out 'steps.json'
    [IO.File]::WriteAllText($script, (ConvertTo-Json -InputObject @($steps) -Depth 8), $utf8)
    $env:PORTAL_UI_SCRIPT = $script
    $env:PORTAL_UI_OUT = $out
    $env:PORTAL_UI_TIMEOUT = [string]$TimeoutSec
    foreach ($k in $extraEnv.Keys) { Set-Item "Env:\$k" $extraEnv[$k] }
    $err = Join-Path $out 'stderr.txt'
    try {
        $p = Start-Process -FilePath $Exe -ArgumentList @('-d', "`"$fixture`"") -PassThru -RedirectStandardError $err -RedirectStandardOutput (Join-Path $out 'stdout.txt')
        $null = $p.Handle
        if (-not $p.WaitForExit(($TimeoutSec + 40) * 1000)) {
            $p.Kill()
            $p.WaitForExit(5000) | Out-Null
            Problem $case 'the launcher did not exit by itself'
        }
        $code = $p.ExitCode
    } finally {
        foreach ($k in $extraEnv.Keys) { Remove-Item "Env:\$k" -ErrorAction SilentlyContinue }
    }
    $file = Join-Path $out 'results.json'
    if (-not (Test-Path $file)) { Problem $case "the run ($runName) wrote no results"; return $null }
    $r = Get-Content $file -Raw | ConvertFrom-Json
    if ($code -ne 0) { Problem $case "exit code $code" }
    if ($r.timedOut) { Problem $case "the run ($runName) timed out" }
    $warnings = @($r.qmlWarnings | Where-Object { $_ })
    if ($warnings.Count) { Problem $case ("QML warnings: " + (($warnings | Select-Object -First 3) -join ' | ')) }
    foreach ($bad in @($r.steps | Where-Object { $_.error })) { Problem $case "step $($bad.do) $($bad.cmd): $($bad.error)" }
    foreach ($wait in @($r.steps | Where-Object { $_.do -eq 'until' -and -not $_.reached })) { Problem $case "waited in vain for $($wait.name)" }
    return $r
}

function Answer($r, [string]$name) {
    $step = $r.steps | Where-Object { $_.do -eq 'call' -and $_.name -eq $name } | Select-Object -First 1
    if (-not $step -or $step.value -isnot [string]) { return $null }
    try { return ($step.value | ConvertFrom-Json) } catch { return $null }
}

function Get-Names([string]$fixture) {
    $names = @{}
    foreach ($dir in Get-ChildItem -LiteralPath (Join-Path $fixture 'instances') -Directory) {
        if ($dir.Name.StartsWith('.')) { continue }
        $cfg = Join-Path $dir.FullName 'instance.cfg'
        if (-not (Test-Path -LiteralPath $cfg)) { continue }
        $line = Get-Content -LiteralPath $cfg | Where-Object { $_ -match '^name=' } | Select-Object -First 1
        $names[$dir.Name] = if ($line) { ($line -replace '^name=', '').Trim('"') } else { '' }
    }
    return $names
}

function Wanted([string]$case) { return $Only.Count -eq 0 -or $Only -contains $case }

$pack = '{"components":[{"cachedName":"Minecraft","cachedVersion":"1.21.1","important":true,"uid":"net.minecraft","version":"1.21.1"},{"cachedName":"Fabric Loader","cachedVersion":"0.16.10","uid":"net.fabricmc.fabric-loader","version":"0.16.10"}],"formatVersion":1}' + "`n"
function Add-Instance([string]$fixture, [string]$id, [string]$name) {
    $dir = Join-Path $fixture "instances\$id"
    Text "$dir\instance.cfg" "[General]`nConfigVersion=1.3`nInstanceType=OneSix`nname=`"$name`"`niconKey=grass`n"
    Text "$dir\mmc-pack.json" $pack
    return $dir
}

# ---------------------------------------------------------------- export
if (Wanted 'export') {
    $fixture = New-Fixture 'export'
    # Never started: no game folder at all.
    Add-Instance $fixture 'rel-fabric' 'Fabric never started' | Out-Null
    $saved = Join-Path $Work 'export\saved'
    New-Item -ItemType Directory -Force $saved | Out-Null
    $steps = $loaded + @(
        (C 'export' @{ id = 'rel-fabric' }), (W 900), (C 'exportRun' @{ set = @{ format = 'mrpack' } }), (W 300),
        (C 'exportRun' @{ name = 'mrpack'; submit = $true }), (W 300), (Until 'libraryState' 'idle' 'mrpack-done' 20000 @{}),
        (C 'export' @{ id = 'rel-fabric' }), (W 900), (C 'exportRun' @{ set = @{ format = 'curseforge' } }), (W 300),
        (C 'exportRun' @{ name = 'curseforge'; submit = $true }), (W 300), (Until 'libraryState' 'idle' 'curseforge-done' 20000 @{}),
        (C 'toasts' @{ name = 'toasts' })
    )
    $r = Invoke-Run 'export' $fixture $steps @{ PORTAL_UI_SAVE_DIR = $saved }
    if ($r) {
        $mr = Get-ChildItem $saved -Filter *.mrpack | Select-Object -First 1
        if (-not $mr) { Problem 'export' 'no .mrpack was written' }
        else {
            $zip = [IO.Compression.ZipFile]::OpenRead($mr.FullName)
            try {
                $entry = $zip.Entries | Where-Object { $_.FullName -eq 'modrinth.index.json' }
                $reader = New-Object IO.StreamReader($entry.Open())
                $index = $reader.ReadToEnd() | ConvertFrom-Json
                $reader.Dispose()
                if ($index.dependencies.minecraft -ne '1.21.1') { Problem 'export' "the Modrinth pack says minecraft $($index.dependencies.minecraft)" }
                if ($index.dependencies.'fabric-loader' -ne '0.16.10') { Problem 'export' "the Modrinth pack says fabric-loader $($index.dependencies.'fabric-loader')" }
                else { "export: Modrinth pack has " + ($index.dependencies | ConvertTo-Json -Compress) }
            } finally { $zip.Dispose() }
        }
        $cf = Get-ChildItem $saved -Filter *.zip | Select-Object -First 1
        if (-not $cf) { Problem 'export' 'no CurseForge zip was written' }
        else {
            $zip = [IO.Compression.ZipFile]::OpenRead($cf.FullName)
            try {
                $entry = $zip.Entries | Where-Object { $_.FullName -eq 'manifest.json' }
                $reader = New-Object IO.StreamReader($entry.Open())
                $manifest = $reader.ReadToEnd() | ConvertFrom-Json
                $reader.Dispose()
                if ($manifest.minecraft.version -ne '1.21.1') { Problem 'export' "the CurseForge pack says minecraft $($manifest.minecraft.version)" }
                $loaderIds = @($manifest.minecraft.modLoaders | ForEach-Object { $_.id })
                if ($loaderIds -notcontains 'fabric-0.16.10') { Problem 'export' "the CurseForge pack's loaders are: $($loaderIds -join ', ')" }
                else { "export: CurseForge pack has minecraft $($manifest.minecraft.version), $($loaderIds -join ', ')" }
            } finally { $zip.Dispose() }
        }
    }
}

# ---------------------------------------------------------------- held
if (Wanted 'held') {
    $fixture = New-Fixture 'held'
    $before = Get-Names $fixture
    $steps = $loaded + @(
        (C 'copyNow' @{ id = 'gen-0001'; name = 'Held copy' }), (W 2500),
        (C 'activity' @{ name = 'during' }),
        @{ do = 'close' }, (W 700),
        @{ do = 'shot'; name = 'asked' },
        (C 'activity' @{ name = 'asked' }),
        @{ do = 'click'; object = 'leaveStop' }, (W 8000),
        (C 'activity' @{ name = 'still-open' })
    )
    $r = Invoke-Run 'held' $fixture $steps @{ PORTAL_UI_HOLD = 'staging' }
    if ($r) {
        $during = Answer $r 'during'
        if (-not $during -or $during.busy -lt 1) { Problem 'held' 'the copy being made was not on the activity list' }
        $asked = $r.steps | Where-Object { $_.do -eq 'close' } | Select-Object -First 1
        if (-not $asked -or $asked.closed -ne $false) { Problem 'held' 'the window closed without asking while a copy was being made' }
        if (-not ($r.steps | Where-Object { $_.do -eq 'closed' })) { Problem 'held' '"Stop them and quit" did not close the window' }
        $after = Get-Names $fixture
        $made = @($after.Keys | Where-Object { -not $before.ContainsKey($_) })
        if ($made.Count) { Problem 'held' ("part of the copy was left behind: " + ($made -join ', ')) }
        $staging = Join-Path $fixture 'instances\.tmp'
        if ((Test-Path $staging) -and @(Get-ChildItem -LiteralPath $staging -Force).Count) { Problem 'held' 'the staging folder still has the copy in it' }
        if (-not $made.Count) { "held: asked before closing, stopped the copy, nothing left behind" }
    }
}

# ---------------------------------------------------------------- reopen
if (Wanted 'reopen') {
    $fixture = New-Fixture 'reopen'
    $before = Get-Names $fixture
    $first = $loaded + @(
        (C 'libraryState' @{ name = 'start' }),
        (C 'copyNow' @{ id = 'gen-0002'; name = 'Kept copy' }), (W 500),
        (Until 'activity' 'idle' 'copied' 30000),
        @{ do = 'close' }, (W 3000)
    )
    $r = Invoke-Run 'reopen' $fixture $first @{} 'first'
    $count = $null
    if ($r) {
        $count = (Answer $r 'start').count
        if (-not ($r.steps | Where-Object { $_.do -eq 'closed' })) { Problem 'reopen' 'the window did not close with nothing running' }
    }
    $after = Get-Names $fixture
    $made = @($after.Keys | Where-Object { -not $before.ContainsKey($_) })
    if ($made.Count -ne 1 -or $after[$made[0]] -ne 'Kept copy') { Problem 'reopen' ("expected one whole copy named Kept copy, found: " + (($made | ForEach-Object { "$_=$($after[$_])" }) -join ', ')) }
    elseif (-not (Test-Path (Join-Path $fixture "instances\$($made[0])\mmc-pack.json"))) { Problem 'reopen' 'the copy has no mmc-pack.json' }
    $second = $loaded + @((W 1500), (C 'libraryState' @{ name = 'again' }), (C 'toasts' @{ name = 'toasts' }))
    $r2 = Invoke-Run 'reopen' $fixture $second @{} 'second'
    if ($r2) {
        $again = Answer $r2 'again'
        if ($count -ne $null -and $again.count -ne $count + 1) { Problem 'reopen' "the library had $count, then $($again.count) after the copy (expected $($count + 1))" }
        $damagedToasts = @((Answer $r2 'toasts') | Where-Object { $_.title -like '*was damaged*' })
        if ($damagedToasts.Count) { Problem 'reopen' ("closing left a damaged file: " + (($damagedToasts | ForEach-Object { $_.title }) -join ', ')) }
        if ($again.count -eq $count + 1 -and -not $damagedToasts.Count) { "reopen: closed at once, the copy is whole, the next start has $($again.count) instances and no damaged file" }
    }
}

# ---------------------------------------------------------------- bin
if (Wanted 'bin') {
    $fixture = New-Fixture 'bin'
    $steps = $loaded + @(
        (C 'libraryState' @{ name = 'start' }),
        (C 'removeId' @{ id = 'gen-0002' }), (W 1500),
        (C 'libraryState' @{ name = 'removed' }),
        (C 'undoRemove'), (W 1500),
        (C 'libraryState' @{ name = 'undone' }),
        (C 'trash' @{ on = $false }),
        (C 'removeId' @{ id = 'gen-0003' }), (W 1500),
        (C 'libraryState' @{ name = 'refused' }),
        (C 'toasts' @{ name = 'toasts' })
    )
    $r = Invoke-Run 'bin' $fixture $steps
    if ($r) {
        $start = (Answer $r 'start').count
        $removed = (Answer $r 'removed').count
        $undone = (Answer $r 'undone').count
        $refused = (Answer $r 'refused').count
        if ($removed -ne $start - 1) { Problem 'bin' "remove: $start then $removed" }
        if ($undone -ne $start) { Problem 'bin' "undo: $removed then $undone (expected $start)" }
        if ($refused -ne $start) { Problem 'bin' "a refused remove still took it away: $refused (expected $start)" }
        $said = @(Answer $r 'toasts')
        if (-not ($said | Where-Object { $_.title -like '*moved to the recycle bin' -and $_.key -like 'library.undoRemove:*' })) { Problem 'bin' 'no toast with Undo after the remove' }
        foreach ($id in 'gen-0002', 'gen-0003') {
            if (-not (Test-Path (Join-Path $fixture "instances\$id\instance.cfg"))) { Problem 'bin' "$id is not back where it was" }
        }
        # The stand-in bin was the one used, inside the fixture.
        if (-not (Test-Path (Join-Path $fixture 'scripted-bin'))) { Problem 'bin' 'the scripted recycle bin was not used' }
        if ($removed -eq $start - 1 -and $undone -eq $start -and $refused -eq $start) { "bin: removed, undone, and a refusing bin took nothing ($start instances throughout)" }
    }
}

# ---------------------------------------------------------------- world
if (Wanted 'world') {
    $fixture = New-Fixture 'world'
    $dir = Add-Instance $fixture 'rel-world' 'World backups'
    # A level.dat with just a name in it: gzip of an NBT compound { Data: { LevelName: "Test world" } }.
    $nbt = New-Object IO.MemoryStream
    $w = New-Object IO.BinaryWriter($nbt)
    function Name([string]$s) { $b = [Text.Encoding]::UTF8.GetBytes($s); $w.Write([byte](($b.Length -shr 8) -band 255)); $w.Write([byte]($b.Length -band 255)); $w.Write($b) }
    $w.Write([byte]10); Name ''
    $w.Write([byte]10); Name 'Data'
    $w.Write([byte]8); Name 'LevelName'; Name 'Test world'
    $w.Write([byte]0)
    $w.Write([byte]0)
    $w.Flush()
    New-Item -ItemType Directory -Force "$dir\minecraft\saves\World1" | Out-Null
    $gz = [IO.File]::Create("$dir\minecraft\saves\World1\level.dat")
    $zipper = New-Object IO.Compression.GZipStream($gz, [IO.Compression.CompressionMode]::Compress)
    $bytes = $nbt.ToArray()
    $zipper.Write($bytes, 0, $bytes.Length)
    $zipper.Dispose(); $gz.Dispose()
    # Where the backup has to go is a file, so the folder for it cannot be made.
    Text "$dir\backups\worlds\World1" 'in the way'
    $steps = $loaded + @(
        (C 'go' @{ page = 'instance'; args = @{ id = 'rel-world'; tab = 'worlds' } }), (W 2500),
        @{ do = 'click'; object = 'worldBackup' }, (W 4000),
        (C 'toasts' @{ name = 'toasts' }),
        @{ do = 'shot'; name = 'after' }
    )
    $r = Invoke-Run 'world' $fixture $steps
    if ($r) {
        $said = @(Answer $r 'toasts')
        $failed = @($said | Where-Object { $_.kind -eq 'error' -and $_.title -like '*was not backed up' })
        $cheered = @($said | Where-Object { $_.kind -eq 'success' })
        if (-not $failed.Count) { Problem 'world' ('no error toast for the failed backup; said: ' + (($said | ForEach-Object { $_.title }) -join ' | ')) }
        if ($cheered.Count) { Problem 'world' ('a failed backup also said: ' + (($cheered | ForEach-Object { $_.title }) -join ' | ')) }
        foreach ($t in $failed) {
            if ($t.detail -match '[A-Za-z]:[\\/]' -or $t.detail -match '[\\/]\w+[\\/]') { Problem 'world' "the toast spells out a path: $($t.detail)" }
        }
        if ($failed.Count -and -not $cheered.Count) { "world: said `"$($failed[0].title)`" ($($failed[0].detail)) and nothing else" }
    }
}

# What the launcher left running would make the next test fail.
$left = Get-Process -Name ([IO.Path]::GetFileNameWithoutExtension($Exe)) -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq (Resolve-Path $Exe).Path }
if ($left) { $left | Stop-Process -Force; $problems.Add('The launcher was still running.') }

if ($problems.Count -gt 0) {
    $problems | ForEach-Object { 'PROBLEM: ' + $_ }
    "Left for a look: $Work"
    exit 1
}
if (-not $Keep) { Remove-Item -LiteralPath $Work -Recurse -Force -ErrorAction SilentlyContinue }
'ok'
exit 0
