# SPDX-License-Identifier: GPL-3.0-only
# Walks the first-run flow and the import panel in the real launcher, unseen,
# and checks what they left on disk. Everything happens in throwaway folders
# under -Work; the real data folder and the real other launchers on this PC
# are not looked at (a scripted run only scans the folders it is given).
#
#   tools\dev\onboarding-run.ps1 -Work C:\temp\onb -Out C:\temp\onb-shots [-FromSource]
#
# Four runs, each with its screenshots in a folder of its own under -Out:
#   fresh       a new data folder: the whole flow, bringing instances in from two
#               made-up launchers (one file is held open so one instance fails),
#               making an instance for real, landing on Home
#   again       the same folder once more: no flow, then it is opened from the palette
#   returning   a fixture with instances and no "seen" mark: the short screen, once
#   import      the panel as the dialog Library and Home open, with linking, and a stop
param(
    [Parameter(Mandatory = $true)][string]$Work,
    [Parameter(Mandatory = $true)][string]$Out,
    [switch]$FromSource,
    # Run only some of them: fresh, again, returning, import.
    [string[]]$Only = @()
)

$ErrorActionPreference = 'Stop'
$Work = [IO.Path]::GetFullPath($Work)
$Out = [IO.Path]::GetFullPath($Out)
$scripts = Join-Path $PSScriptRoot 'onboarding'
$runner = Join-Path $PSScriptRoot 'run-ui-script.ps1'
$failed = 0

function Check([string]$what, [bool]$ok, [string]$detail = '') {
    $mark = if ($ok) { 'ok  ' } else { 'FAIL' }
    if (-not $ok) { $script:failed++ }
    "  $mark $what" + $(if ($detail) { "  ($detail)" } else { '' })
}

function Invoke-Run([string]$name, [string]$fixture) {
    $dir = Join-Path $Out $name
    if ($FromSource) { & $runner -Fixture $fixture -Script (Join-Path $scripts "$name.json") -Out $dir -Plain -FromSource | Out-File (Join-Path $Out "$name.log") -Encoding utf8 }
    else { & $runner -Fixture $fixture -Script (Join-Path $scripts "$name.json") -Out $dir -Plain | Out-File (Join-Path $Out "$name.log") -Encoding utf8 }
    $file = Join-Path $dir 'results.json'
    if (-not (Test-Path $file)) { return $null }
    return (Get-Content $file -Raw | ConvertFrom-Json)
}

# What the "focus" and "where" steps answered, by the name the script gave them.
function Read-Answers($result) {
    $map = @{}
    foreach ($step in $result.steps) {
        if ($step.do -eq 'call' -and $step.name -and $step.value -is [string]) {
            try { $map[$step.name] = ($step.value | ConvertFrom-Json) } catch { }
        }
    }
    return $map
}

function Read-Setting([string]$fixture, [string]$key) {
    $line = Get-Content (Join-Path $fixture 'portallauncher.cfg') | Where-Object { $_ -like "$key=*" } | Select-Object -First 1
    if ($line) { return $line.Substring($key.Length + 1) }
    return $null
}

function Get-Instances([string]$fixture) {
    $dir = Join-Path $fixture 'instances'
    if (-not (Test-Path $dir)) { return @() }
    return @(Get-ChildItem -LiteralPath $dir -Directory | Where-Object { Test-Path -LiteralPath (Join-Path $_.FullName 'instance.cfg') })
}

# While the flow is up, the keyboard must never be in the page or the sidebar behind it.
function Check-FocusHeld($answers, [string]$run) {
    $probes = @($answers.Keys | Where-Object { $_ -like 'focus-*' } | Sort-Object)
    $leaks = @($probes | Where-Object { $answers[$_].inCurrentPage -or $answers[$_].inChrome -or $answers[$_].item -eq 'none' })
    Check "${run}: focus stayed in the flow at $($probes.Count) probes" ($probes.Count -gt 0 -and $leaks.Count -eq 0) (($probes | ForEach-Object { $answers[$_].item }) -join ', ')
}

New-Item -ItemType Directory -Force $Work, $Out | Out-Null
$fixtureTool = Join-Path $PSScriptRoot 'onboarding-fixture.ps1'
$fresh = Join-Path $Work 'fresh'
$launchers = Join-Path $Work 'other-launchers'
$returning = Join-Path $Work 'returning'
$importing = Join-Path $Work 'importing'
& $fixtureTool -Fresh $fresh -Launchers $launchers | Out-File (Join-Path $Out 'fixtures.log') -Encoding utf8
$roots = (Join-Path $launchers 'MultiMC') + ';' + (Join-Path $launchers 'curseforge')
$launcherFiles = (Get-ChildItem $launchers -Recurse -File | Measure-Object).Count

# One file of one instance is held open with no sharing, so its copy fails for real.
$lockedPath = Join-Path $launchers 'curseforge\minecraft\Instances\RLCraft\mods\sodium-fabric-0.6.13.jar'

if (-not $Only -or $Only -contains 'fresh') {
'fresh'
$env:PORTAL_IMPORT_ROOTS = $roots
$lock = [IO.File]::Open($lockedPath, 'Open', 'ReadWrite', 'None')
try { $r = Invoke-Run 'fresh' $fresh } finally { $lock.Close() }
if (-not $r) { Check 'fresh: the launcher wrote results' $false } else {
    $a = Read-Answers $r
    Check 'fresh: no QML warnings' (@($r.qmlWarnings).Count -eq 0) (@($r.qmlWarnings) | Select-Object -First 2 | Out-String).Trim()
    Check-FocusHeld $a 'fresh'
    Check 'fresh: landed on Home' ($a['where-end'].page -eq 'home')
    Check 'fresh: remembered as seen' ((Read-Setting $fresh 'ShellOnboarding') -eq 'fresh')
    Check 'fresh: appearance written to the settings the Settings page uses' ((Read-Setting $fresh 'PortalTheme') -eq 'light' -and (Read-Setting $fresh 'PortalAccent')) ("PortalTheme=$(Read-Setting $fresh 'PortalTheme') PortalAccent=$(Read-Setting $fresh 'PortalAccent')")
    Check 'fresh: memory written' ([bool](Read-Setting $fresh 'MaxMemAlloc')) "MaxMemAlloc=$(Read-Setting $fresh 'MaxMemAlloc')"
    # The tick is on by default, so taking it away has to last: through Continue, Back and Continue again.
    $help = (Get-Content (Join-Path $fresh 'portal-account.json') -Raw | ConvertFrom-Json).pc.'help:answer'
    Check 'fresh: "Help make Portal better" unticked is kept as a no' ($help -is [bool] -and -not $help) "help:answer=$help"
    $names = @(Get-Instances $fresh | ForEach-Object { $_.Name })
    Check 'fresh: four instances came in and one was left behind' (@($names | Where-Object { $_ -notlike 'Minecraft*' }).Count -eq 4 -and ($names -notcontains 'RLCraft')) ($names -join ', ')
    Check 'fresh: the first instance was made' (@($names | Where-Object { $_ -like 'Minecraft*' }).Count -eq 1)
    Check 'fresh: nothing left in staging' (-not (Test-Path (Join-Path $fresh 'instances\.tmp')) -or @(Get-ChildItem (Join-Path $fresh 'instances\.tmp')).Count -eq 0)
    Check 'fresh: the other launchers were not changed' ((Get-ChildItem $launchers -Recurse -File | Measure-Object).Count -eq $script:launcherFiles) "$((Get-ChildItem $launchers -Recurse -File | Measure-Object).Count) files"
}

}
if (-not $Only -or $Only -contains 'again') {
'again'
Remove-Item Env:\PORTAL_IMPORT_ROOTS
$r = Invoke-Run 'again' $fresh
if (-not $r) { Check 'again: the launcher wrote results' $false } else {
    $a = Read-Answers $r
    Check 'again: no QML warnings' (@($r.qmlWarnings).Count -eq 0) (@($r.qmlWarnings) | Select-Object -First 2 | Out-String).Trim()
    Check 'again: the flow did not come back by itself' ($a['focus-start'].item -ne 'welcomeGo') "focus on $($a['focus-start'].item)"
    Check 'again: the palette opened it' ($a['focus-reopened'].item -eq 'welcomeGo') "focus on $($a['focus-reopened'].item)"
}

}
if (-not $Only -or $Only -contains 'returning') {
'returning'
& (Join-Path $PSScriptRoot 'make-fixture.ps1') -Out $returning -Count 6 -FirstRun | Out-File (Join-Path $Out 'fixtures.log') -Append -Encoding utf8
$before = (Get-Instances $returning).Count
$r = Invoke-Run 'returning' $returning
if (-not $r) { Check 'returning: the launcher wrote results' $false } else {
    $a = Read-Answers $r
    Check 'returning: no QML warnings' (@($r.qmlWarnings).Count -eq 0) (@($r.qmlWarnings) | Select-Object -First 2 | Out-String).Trim()
    Check-FocusHeld $a 'returning'
    Check 'returning: remembered as seen' ((Read-Setting $returning 'ShellOnboarding') -eq 'returning')
    Check 'returning: the instances were left alone' ((Get-Instances $returning).Count -eq $before)
}
$r = Invoke-Run 'returning-again' $returning
if (-not $r) { Check 'returning: the second start wrote results' $false } else {
    $a = Read-Answers $r
    Check 'returning: shown only once' ($a['focus-start'].item -ne 'returningGo') "focus on $($a['focus-start'].item)"
}

}
if (-not $Only -or $Only -contains 'import') {
'import'
& (Join-Path $PSScriptRoot 'make-fixture.ps1') -Out $importing -Count 3 | Out-File (Join-Path $Out 'fixtures.log') -Append -Encoding utf8
$before = (Get-Instances $importing).Count
$env:PORTAL_IMPORT_ROOTS = $roots
$r = Invoke-Run 'import' $importing
if (-not $r) { Check 'import: the launcher wrote results' $false } else {
    $a = Read-Answers $r
    Check 'import: no QML warnings' (@($r.qmlWarnings).Count -eq 0) (@($r.qmlWarnings) | Select-Object -First 2 | Out-String).Trim()
    $made = @(Get-Instances $importing)
    Check 'import: the gate fixture does not show the first-run flow' ($a['focus-start'].item -ne 'returningGo' -and $a['focus-start'].item -ne 'welcomeGo')
    Check 'import: five instances came in' ($made.Count -eq $before + 5) "$before before, $($made.Count) after"
    # A linked mod is the same file as the other launcher's: it has two names.
    $jar = Get-ChildItem -LiteralPath (Join-Path $importing 'instances') -Recurse -Filter 'sodium-fabric-0.6.13.jar' | Select-Object -First 1
    $links = if ($jar) { @(fsutil hardlink list $jar.FullName).Count } else { 0 }
    Check 'import: mods were linked, not copied' ($links -ge 2) "$links names for one mod file"
    $level = Get-ChildItem -LiteralPath (Join-Path $importing 'instances') -Recurse -Filter 'level.dat' | Where-Object { $_.FullName -like '*New World*' } | Select-Object -First 1
    $worldLinks = if ($level) { @(fsutil hardlink list $level.FullName).Count } else { 0 }
    Check 'import: worlds were copied' ($worldLinks -eq 1) "$worldLinks name for a world file"
}

# A stop in the middle: one big instance, stopped right after it starts.
$big = Join-Path $Work 'big-launcher'
if (Test-Path $big) { Remove-Item -Recurse -Force $big }
$bigInst = Join-Path $big 'instances\A very large pack'
New-Item -ItemType Directory -Force (Join-Path $bigInst '.minecraft\config') | Out-Null
[IO.File]::WriteAllText((Join-Path $bigInst 'instance.cfg'), "[General]`nConfigVersion=1.2`nInstanceType=OneSix`nname=A very large pack`niconKey=default`n")
[IO.File]::WriteAllText((Join-Path $bigInst 'mmc-pack.json'), '{"components":[{"uid":"net.minecraft","version":"1.20.1","important":true}],"formatVersion":1}')
$chunk = New-Object byte[] (384 * 1024)
(New-Object Random 7).NextBytes($chunk)
for ($i = 0; $i -lt 900; $i++) { [IO.File]::WriteAllBytes((Join-Path $bigInst ".minecraft\config\file-$i.bin"), $chunk) }
$env:PORTAL_IMPORT_ROOTS = $big
$before = (Get-Instances $importing).Count
$r = Invoke-Run 'import-stop' $importing
Remove-Item Env:\PORTAL_IMPORT_ROOTS
if (-not $r) { Check 'import-stop: the launcher wrote results' $false } else {
    Check 'import-stop: no QML warnings' (@($r.qmlWarnings).Count -eq 0) (@($r.qmlWarnings) | Select-Object -First 2 | Out-String).Trim()
    Check 'import-stop: the stopped instance is not in the library' ((Get-Instances $importing).Count -eq $before)
    $tmp = Join-Path $importing 'instances\.tmp'
    Check 'import-stop: nothing left in staging' (-not (Test-Path $tmp) -or @(Get-ChildItem $tmp).Count -eq 0)
}

}
if ($failed) { "$failed check(s) failed" } else { 'all checks passed' }
