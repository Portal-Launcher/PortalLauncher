# SPDX-License-Identifier: GPL-3.0-only
# Starts the built launcher against a throwaway data folder that has damaged
# instances in it, hidden (the scripted-run driver parks the window off the
# corner of the screen and never takes focus), and checks that it starts,
# draws a frame, answers the script and exits by itself with code 0.
#
#   -Fail scene   pretend the scene cannot draw: it must fall back to the classic window (exit code 3)
#   -Fail load    pretend the scene cannot load: the same
#
# Used by ctest (ShellSmoke, ShellFallbackScene, ShellFallbackLoad). Needs a
# launcher built with Launcher_UI_DRIVER. Everything happens under -Work; the
# real data folder is never read or written.
param(
    [Parameter(Mandatory = $true)][string]$Exe,
    [Parameter(Mandatory = $true)][string]$Repo,
    [string]$Work = (Join-Path ([IO.Path]::GetTempPath()) ('portal-smoke-' + [Guid]::NewGuid().ToString('N').Substring(0, 8))),
    [ValidateSet('none', 'scene', 'load')][string]$Fail = 'none',
    [int]$TimeoutSec = 60,
    # Leaves the folder (fixture, log and screenshots) behind to look at.
    [switch]$Keep
)

$ErrorActionPreference = 'Stop'
$utf8 = New-Object Text.UTF8Encoding $false
$problems = New-Object Collections.Generic.List[string]

function Text([string]$path, [string]$text) {
    New-Item -ItemType Directory -Force (Split-Path $path) | Out-Null
    [IO.File]::WriteAllText($path, $text, $utf8)
}

if (-not (Test-Path $Exe)) { throw "No launcher at $Exe" }
$Work = [IO.Path]::GetFullPath($Work).TrimEnd('\')
if ($Work -notlike '*\Temp\*') { throw 'The work folder has to be under a temp folder.' }
if (Test-Path $Work) { Remove-Item -LiteralPath $Work -Recurse -Force }
New-Item -ItemType Directory -Force $Work | Out-Null

# --- the fixture: a few healthy instances, then damaged ones
$source = Join-Path $Work 'empty-source'
New-Item -ItemType Directory -Force $source | Out-Null
$fixture = Join-Path $Work 'fixture'
$make = Join-Path $Repo 'tools\dev\make-fixture.ps1'
& $make -Out $fixture -Source $source -Count 8 | Out-Null

$instances = Join-Path $fixture 'instances'
function Cfg([string]$name, [string]$icon = 'grass', [string]$type = 'OneSix') {
    "[General]`nConfigVersion=1.3`nInstanceType=$type`nname=`"$name`"`niconKey=$icon`nlastLaunchTime=1700000000000`ntotalTimePlayed=3600`n"
}
$pack = '{"components":[{"cachedName":"Minecraft","cachedVersion":"1.21.1","important":true,"uid":"net.minecraft","version":"1.21.1"},{"cachedName":"Fabric Loader","cachedVersion":"0.16.10","uid":"net.fabricmc.fabric-loader","version":"0.16.10"}],"formatVersion":1}' + "`n"
Text "$instances\dmg-truncated-cfg\instance.cfg" "[General]`nConfigVersion=1.3`nInstanceTy"
Text "$instances\dmg-truncated-cfg\mmc-pack.json" $pack
Text "$instances\dmg-empty-cfg\instance.cfg" ''
Text "$instances\dmg-no-pack\instance.cfg" (Cfg 'Damaged: no mmc-pack')
Text "$instances\dmg-bad-pack\instance.cfg" (Cfg 'Damaged: truncated mmc-pack')
Text "$instances\dmg-bad-pack\mmc-pack.json" '{"components":[{"cachedName":"Minecraft","uid":"net.minecraft","version":"1.21.1"},{"cachedNa'
Text "$instances\dmg-shape-pack\instance.cfg" (Cfg 'Damaged: wrong shape mmc-pack')
Text "$instances\dmg-shape-pack\mmc-pack.json" '{"components":[1,"a",null,{"uid":5,"version":[]}],"formatVersion":"x"}'
Text "$instances\dmg-missing-icon\instance.cfg" (Cfg 'Damaged: icon that does not exist' 'this_icon_does_not_exist')
Text "$instances\dmg-missing-icon\mmc-pack.json" $pack
Text "$instances\dmg-long-name\instance.cfg" (Cfg (('Extremely long modpack name with many words ' * 8).Substring(0, 300)))
Text "$instances\dmg-long-name\mmc-pack.json" $pack
Text "$instances\dmg-markup-name\instance.cfg" (Cfg '<b>bold</b> <i>italic</i> <font color=red size=7>RED</font> %1 &amp;')
Text "$instances\dmg-markup-name\mmc-pack.json" $pack
New-Item -ItemType Directory -Force "$instances\not-an-instance\mods" | Out-Null
Text "$instances\stray-file.txt" 'not an instance'

# A library file that was cut off in the middle of a write: it has to be kept, not silently replaced.
$damagedStore = '{"pinned":["gen-0001","gen-0002"],"covers":{"gen-0003":"art:no-such-art"},"groups":{"Survival":{"icon":"sw'
Text (Join-Path $fixture 'portal-library.json') $damagedStore

# The launcher's own settings files, damaged. Each has to be kept as a .bad copy before anything
# writes over it, read as far as it goes, and named in a toast. Only the normal smoke run does this.
$damaged = @{}
if ($Fail -eq 'none') {
    $cfgPath = Join-Path $fixture 'portallauncher.cfg'
    $cfgKeys = @([IO.File]::ReadAllLines($cfgPath) | Where-Object { $_ -match '^[^\[;#=][^=]*=' } | ForEach-Object { ($_ -split '=', 2)[0].Trim() })
    $damaged[$cfgPath] = [IO.File]::ReadAllText($cfgPath) + "[Broken`nkey without value`n"
    $damaged[(Join-Path $fixture 'accounts.json')] = '{"formatVersion":3,"accounts":[{"type":"MSA","active":true,"profile":{"id":'
    $damaged[(Join-Path $instances 'instgroups.json')] = '{"formatVersion":"1","groups":{"Broken":{"hidden":"yes","instances":"gen-0001"}'
    $damaged["$instances\dmg-truncated-cfg\instance.cfg"] = "[General]`nConfigVersion=1.3`nInstanceTy"
    foreach ($path in @($damaged.Keys)) { Text $path $damaged[$path] }
}

# --- the script: look, walk with the keyboard, open the palette and the dialogs, never launch or delete
$steps = @(
    @{ do = 'wait'; ms = 2500 }
    # Home is the start page now; this walks the library, so it goes there first.
    @{ do = 'call'; cmd = 'go'; page = 'library'; settle = 800 }
    # Under a heavy load the page can still be building 800 ms in: the warm-up ending says it is not.
    # Past the limit the run goes on and the probe below decides.
    @{ do = 'until'; name = 'settled'; call = @{ cmd = 'where' }; key = 'warm'; ms = 30000 }
    @{ do = 'shot'; name = '01-start' }
    @{ do = 'call'; cmd = 'probe'; name = 'start' }
    # Asked once more a moment later; the first answer that has the library in it counts.
    @{ do = 'wait'; ms = 1500 }
    @{ do = 'call'; cmd = 'probe'; name = 'start-again' }
    @{ do = 'key'; keys = 'Right'; settle = 100 }
    @{ do = 'key'; keys = 'Right'; settle = 100 }
    @{ do = 'key'; keys = 'Down'; settle = 200 }
    @{ do = 'key'; keys = 'Menu'; settle = 500 }
    @{ do = 'key'; keys = 'Esc'; settle = 300 }
    @{ do = 'key'; keys = 'Ctrl+K'; settle = 600 }
    @{ do = 'type'; text = 'dmg'; settle = 400 }
    @{ do = 'shot'; name = '02-palette' }
    @{ do = 'key'; keys = 'Esc'; settle = 300 }
    @{ do = 'key'; keys = 'Ctrl+N'; settle = 700 }
    @{ do = 'shot'; name = '03-new-instance' }
    @{ do = 'key'; keys = 'Esc'; settle = 400 }
    @{ do = 'call'; cmd = 'prop'; name = 'view'; value = 'list'; settle = 700 }
    @{ do = 'shot'; name = '04-list' }
    @{ do = 'call'; cmd = 'probe'; name = 'end' }
    @{ do = 'call'; cmd = 'toasts'; name = 'toasts' }
)
$scriptFile = Join-Path $Work 'smoke.json'
$json = '[' + "`n" + (($steps | ForEach-Object { '  ' + ($_ | ConvertTo-Json -Compress) }) -join ",`n") + "`n]`n"
[IO.File]::WriteAllText($scriptFile, $json, $utf8)

# --- run it
$out = Join-Path $Work 'out'
New-Item -ItemType Directory -Force $out | Out-Null
$qt = $null
foreach ($candidate in @((Join-Path $Repo 'qt-dir.txt'))) {
    if (Test-Path $candidate) { $qt = (Get-Content $candidate -TotalCount 1).Trim() }
}
if (-not $qt) { $qt = Join-Path $env:USERPROFILE 'Qt\6.10.2\msvc2022_64' }
$env:PATH = "$qt\bin;" + $env:PATH
$env:PORTAL_UI_SCRIPT = $scriptFile
$env:PORTAL_UI_OUT = $out
$env:PORTAL_UI_TIMEOUT = [string]$TimeoutSec
Remove-Item Env:\PORTAL_QML_DIR -ErrorAction SilentlyContinue
if ($Fail -eq 'none') { Remove-Item Env:\PORTAL_UI_FAIL -ErrorAction SilentlyContinue } else { $env:PORTAL_UI_FAIL = $Fail }

$errFile = Join-Path $Work 'stderr.txt'
$sw = [Diagnostics.Stopwatch]::StartNew()
$p = Start-Process -FilePath $Exe -ArgumentList @('-d', "`"$fixture`"") -PassThru -RedirectStandardError $errFile -RedirectStandardOutput (Join-Path $Work 'stdout.txt')
$null = $p.Handle
$hung = -not $p.WaitForExit(($TimeoutSec + 40) * 1000)
if ($hung) {
    $p.Kill()
    $p.WaitForExit(5000) | Out-Null
    $problems.Add('The launcher did not exit by itself.')
}
$sw.Stop()
$code = if ($hung) { -1 } else { $p.ExitCode }
'launcher exited with code {0} after {1:N1} s' -f $code, $sw.Elapsed.TotalSeconds

# --- what it has to have done
$expected = if ($Fail -eq 'none') { 0 } else { 3 }
if ($code -ne $expected) { $problems.Add("Exit code $code, expected $expected.") }

$resultsFile = Join-Path $out 'results.json'
if (-not (Test-Path $resultsFile)) {
    $problems.Add('The run wrote no results.json.')
} else {
    $r = Get-Content $resultsFile -Raw | ConvertFrom-Json
    if ($Fail -eq 'none') {
        if (-not ($r.firstFrameMs -gt 0)) { $problems.Add('No frame was drawn.') }
        else { 'first frame after {0:N0} ms' -f $r.firstFrameMs }
        if (@($r.qmlWarnings).Count -gt 0) {
            $problems.Add("QML warnings: $(@($r.qmlWarnings).Count)")
            @($r.qmlWarnings) | Select-Object -First 6 | ForEach-Object { '  ' + $_ }
        }
        $bad = @($r.steps | Where-Object { $_.error })
        if ($bad.Count -gt 0) { $problems.Add("Steps with errors: $(@($bad | ForEach-Object { $_.do }) -join ', ')") }
        $shots = @(Get-ChildItem $out -Filter *.png -ErrorAction SilentlyContinue)
        if ($shots.Count -lt 4) { $problems.Add("Expected 4 screenshots, found $($shots.Count).") }
        # The damaged instances and the cut-off store did not stop the library from showing what it could.
        $asked = @($r.steps | Where-Object { $_.cmd -eq 'probe' -and ($_.name -eq 'start' -or $_.name -eq 'start-again') })
        $settled = $r.steps | Where-Object { $_.name -eq 'settled' } | Select-Object -First 1
        if ($settled -and -not $settled.reached) { "the warm-up had not ended after $($settled.waitedMs) ms" }
        $info = $null
        $why = @()
        foreach ($probe in $asked) {
            if (-not $probe.value) { $why += "$($probe.name): no answer$(if ($probe.error) { " ($($probe.error))" })"; continue }
            $answer = $probe.value | ConvertFrom-Json
            if ($answer.error) { $why += "$($probe.name): $($answer.error)"; continue }
            if ($null -eq $answer.shown) { $why += "$($probe.name): the library page was not there"; continue }
            $info = $answer
            break
        }
        if (-not $info) { $problems.Add("The library never answered a probe: $($why -join '; ')") }
        else {
            if ($why.Count) { "an earlier probe failed: $($why -join '; ')" }
            if ($info.shown -lt 10) { $problems.Add("Only $($info.shown) instances were shown.") }
            "shown at start: $($info.shown) instances in $($info.rows) rows"
        }
    } else {
        if (-not $r.fellBack) { $problems.Add('The results do not say the classic window took over.') }
        else { "fell back: $($r.fellBack)" }
    }
}

if ($Fail -eq 'none') {
    # The cut-off library file was set aside, not overwritten.
    $kept = @(Get-ChildItem $fixture -Filter 'portal-library.json*.bad' -ErrorAction SilentlyContinue)
    if ($kept.Count -eq 0) { $problems.Add('The damaged portal-library.json was not kept as a .bad copy.') }
    elseif ([IO.File]::ReadAllText($kept[0].FullName) -ne $damagedStore) { $problems.Add('The .bad copy is not the damaged file.') }
    else { "kept as $($kept[0].Name)" }
    # Nothing was deleted, nothing was launched.
    foreach ($id in 'gen-0001', 'gen-0002', 'gen-0003') {
        if (-not (Test-Path (Join-Path $instances "$id\instance.cfg"))) { $problems.Add("Instance $id is gone.") }
    }

    # Each damaged settings file: a .bad copy of it as it was, and a toast that names it.
    $said = @()
    if ($r) {
        $toastStep = $r.steps | Where-Object { $_.cmd -eq 'toasts' } | Select-Object -First 1
        if ($toastStep -and $toastStep.value) { $said = @($toastStep.value | ConvertFrom-Json) }
    }
    foreach ($path in @($damaged.Keys)) {
        $name = Split-Path $path -Leaf
        $copy = "$path.bad"
        if (-not (Test-Path -LiteralPath $copy)) { $problems.Add("No .bad copy of the damaged $path.") }
        elseif ([IO.File]::ReadAllText($copy) -ne $damaged[$path]) { $problems.Add("The .bad copy of $path is not the damaged file.") }
        if (-not ($said | Where-Object { $_.title -eq "$name was damaged" -and $_.key -like 'setaside.folder:*' })) {
            $problems.Add("No toast said $name was damaged (with a way to open its folder).")
        }
    }
    # A bad line loses that line, not the file: every key the settings had is still there.
    $cfgNow = @([IO.File]::ReadAllLines($cfgPath) | Where-Object { $_ -match '^[^\[;#=][^=]*=' } | ForEach-Object { ($_ -split '=', 2)[0].Trim() })
    $lost = @($cfgKeys | Where-Object { $cfgNow -notcontains $_ })
    if ($lost.Count) { $problems.Add("portallauncher.cfg lost $($lost.Count) settings: $($lost -join ', ')") }
    else { "damaged settings files: $($damaged.Count) kept aside and named, portallauncher.cfg kept all $($cfgKeys.Count) settings" }
}

# What the launcher left running would make the next test fail.
$left = Get-Process -Name ([IO.Path]::GetFileNameWithoutExtension($Exe)) -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq (Resolve-Path $Exe).Path }
if ($left) { $left | Stop-Process -Force; $problems.Add('The launcher was still running.') }

if ($problems.Count -gt 0) {
    $problems | ForEach-Object { 'PROBLEM: ' + $_ }
    Get-Content $errFile -ErrorAction SilentlyContinue | Where-Object { $_ -match 'QML|qrc:|TypeError|ReferenceError|Cannot|rror|ailed|UI driver' } | Select-Object -First 15 | ForEach-Object { '  stderr: ' + ($_ -replace '\x1b\[[0-9;]*m', '') }
    exit 1
}
if (-not $Keep) { Remove-Item -LiteralPath $Work -Recurse -Force -ErrorAction SilentlyContinue }
'ok'
exit 0
