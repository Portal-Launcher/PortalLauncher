# SPDX-License-Identifier: GPL-3.0-only
# Runs the launcher's new window from a script, invisibly, against a throwaway
# data folder made by make-fixture.ps1. The window is parked off the corner of
# the screen and never takes focus; screenshots and results.json go to -Out.
#
#   tools\dev\run-ui-script.ps1 -Fixture C:\temp\fixture -Script ui-lab\scripts\app-library.json -Out ui-lab\shots\app
#
# The steps are listed in tools\dev\LAB.md. It refuses any
# folder that make-fixture.ps1 did not make, and it never starts the game: leave
# launch steps out of the script.
#   -FromSource  load the QML from launcher\qml instead of the copy built in: a changed
#                screen file shows on the next run, with no build in between
#   -Account     the lab-account.txt that portal-api's `node test/lab.mjs` wrote: the run is signed in to
#                that local Portal service as its made-up player, friends and all
#   -Exe         the launcher to run. Without it: this tree's own build if there is one,
#                else the lab build lab-build.ps1 fetched (or the one PORTAL_LAB_EXE names)
#   -LiveSites   let the mod update checks ask Modrinth and CurseForge for real (a
#                scripted run otherwise keeps them from the sites; Discover always asks)
#   -Plain       leave the fixture's made-up names. Without it a fixture gets real modpacks the first
#                time it is used (real-library.mjs), so pictures look like somebody's own Portal
#   -Lenient     do not fail the run on a broken binding (see the end of this file)
param(
    [Parameter(Mandatory = $true)][string]$Fixture,
    [Parameter(Mandatory = $true)][string]$Script,
    [Parameter(Mandatory = $true)][string]$Out,
    [int]$TimeoutSec = 150,
    [switch]$FromSource,
    [switch]$LiveSites,
    [switch]$Lenient,
    [switch]$Plain,
    [string]$Account,
    # A copy of launcher\qml to read instead of this tree's own (page-load-check.ps1 breaks a page in one).
    [string]$QmlDir,
    # A staged install can be checked without borrowing Qt from the developer kit.
    [string]$Exe,
    [switch]$Bundled,
    # The classic window, with the scripted one behind it.
    [switch]$Classic
)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$Fixture = [IO.Path]::GetFullPath($Fixture)
if (-not (Test-Path (Join-Path $Fixture '.portal-fixture'))) {
    throw "$Fixture was not made by make-fixture.ps1. Refusing to run against it."
}
if (-not $Plain -and -not (Test-Path (Join-Path $Fixture '.portal-real')) -and (Get-Command node -ErrorAction SilentlyContinue)) {
    # Nice to have, never a reason for a run to fail: with no connection the made-up names stay.
    & node (Join-Path $PSScriptRoot 'real-library.mjs') $Fixture
    if ($LASTEXITCODE -ne 0) { 'The fixture keeps its made-up packs this time.'; $global:LASTEXITCODE = 0 }
}
$Out = [IO.Path]::GetFullPath($Out)
New-Item -ItemType Directory -Force $Out | Out-Null
Remove-Item (Join-Path $Out 'results.json') -ErrorAction SilentlyContinue

$qt = Join-Path $env:USERPROFILE 'Qt\6.10.2\msvc2022_64'
$qtFile = Join-Path $repo 'qt-dir.txt'
if (Test-Path $qtFile) { $qt = (Get-Content $qtFile -TotalCount 1).Trim() }
if (-not $Exe) {
    $Exe = Join-Path $repo 'build\Release\portallauncher.exe'
    if (-not (Test-Path $Exe)) {
        # No compiler here: the lab build GitHub made (tools\dev\lab-build.ps1).
        $lab = Join-Path $repo '_gate\lab\app\portallauncher.exe'
        if ($env:PORTAL_LAB_EXE) { $lab = $env:PORTAL_LAB_EXE }
        if (-not (Test-Path $lab)) { throw "No launcher to run: no build in $repo\build\Release and no lab build at $lab. Get one with tools\dev\lab-build.ps1." }
        $Exe = $lab
    }
}
$Exe = [IO.Path]::GetFullPath($Exe)
# A packed copy brings its own Qt.
if (Test-Path (Join-Path (Split-Path $Exe) 'Qt6Core.dll')) { $Bundled = $true }
$errFile = Join-Path $Out 'stderr.txt'

if (-not $Bundled) { $env:PATH = "$qt\bin;" + $env:PATH }
$env:PORTAL_UI_SCRIPT = [IO.Path]::GetFullPath($Script)
$env:PORTAL_UI_OUT = $Out
$env:PORTAL_UI_TIMEOUT = [string]$TimeoutSec
# Files that get edited must not go through Qt's cache of compiled pages: see Window::load. A launcher built since
# then says this to Qt itself, an older lab build has to be told.
if ($FromSource) { $env:QML_DISK_CACHE = 'aot' } else { Remove-Item Env:\QML_DISK_CACHE -ErrorAction SilentlyContinue }
if ($Account) {
    $lines = @(Get-Content $Account)
    if ($lines.Count -lt 2 -or $lines[1] -notmatch '^http://(127\.0\.0\.1|localhost):\d+/v1$') { throw "$Account is not a lab-account.txt for a service on this PC." }
    $env:PORTAL_LAB_ACCOUNT = $lines[0]
    $env:PORTAL_API_URL = $lines[1]
} else { Remove-Item Env:\PORTAL_LAB_ACCOUNT -ErrorAction SilentlyContinue }
if ((Test-Path (Join-Path $Fixture '.portal-real')) -and -not $Plain) { $env:PORTAL_LAB_PICTURES = '1' } else { Remove-Item Env:\PORTAL_LAB_PICTURES -ErrorAction SilentlyContinue }
if ($LiveSites) { $env:PORTAL_LIVE_SITES = '1' } else { Remove-Item Env:\PORTAL_LIVE_SITES -ErrorAction SilentlyContinue }
if ($FromSource) {
    # The index `import Portal` needs, made fresh so a new file is known at once.
    & (Join-Path $PSScriptRoot 'write-qmldir.ps1') | Out-Null
    $env:PORTAL_QML_DIR = if ($QmlDir) { [IO.Path]::GetFullPath($QmlDir) } else { Join-Path $repo 'launcher\qml' }
} else { Remove-Item Env:\PORTAL_QML_DIR -ErrorAction SilentlyContinue }

# StartupGuard keeps how the last start went in %LOCALAPPDATA%\PortalLauncher\startup.txt, the installed Portal's
# own. A run killed at its timeout would leave "starting" there: the person's Portal would then ask about safe
# mode, and the next run would stop at that hidden question. Each run gets a fresh LocalAppData of its own.
$local = Join-Path $Out 'localappdata'
Remove-Item $local -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force $local | Out-Null
$realLocal = $env:LOCALAPPDATA
$env:LOCALAPPDATA = $local
try {
    $starts = @('-d', "`"$Fixture`"")
    if ($Classic) { $starts += '--classic' }
    $p = Start-Process -FilePath $exe -ArgumentList $starts -WindowStyle Hidden -PassThru -RedirectStandardError $errFile -RedirectStandardOutput (Join-Path $Out 'stdout.txt')
} finally {
    $env:LOCALAPPDATA = $realLocal
}
# Qt reads pictures on its thread of the lowest priority. On a PC whose processor is taken, that thread gets no turn and
# every cover stays blank; a step up makes it the equal of everybody else's ordinary work.
try { $p.PriorityClass = 'AboveNormal' } catch {}

# A start that takes over 25 s with no window (a busy PC, little memory) makes StartupGuard ask whether to keep
# waiting, and nobody is there to answer. Lab builds since 2026-12-22 don't ask; for the ones before, this run's own
# questions are answered here: keep waiting, open the usual way, leave other Portals alone. Only this run's process
# is looked at, never the person's Portal, and only once a run is slow, so a quick one costs nothing.
function Reply-StartupBox([int]$ProcessId) {
    if (-not ('PortalLab.Boxes' -as [type])) {
        Add-Type -Namespace PortalLab -Name Boxes -UsingNamespace System.Text, System.Collections.Generic -MemberDefinition @'
delegate bool Each(IntPtr w, IntPtr l);
[DllImport("user32")] static extern bool EnumWindows(Each e, IntPtr l);
[DllImport("user32")] static extern bool EnumChildWindows(IntPtr w, Each e, IntPtr l);
[DllImport("user32")] static extern uint GetWindowThreadProcessId(IntPtr w, out uint pid);
[DllImport("user32", CharSet = CharSet.Unicode)] static extern int GetClassName(IntPtr w, StringBuilder s, int n);
[DllImport("user32", CharSet = CharSet.Unicode)] static extern IntPtr SendMessageTimeout(IntPtr w, uint m, IntPtr n, StringBuilder s, uint flags, uint ms, out IntPtr r);
[DllImport("user32")] static extern IntPtr GetDlgItem(IntPtr w, int id);
[DllImport("user32")] static extern bool PostMessage(IntPtr w, uint m, IntPtr wp, IntPtr lp);
public static string[] Answer(int pid) {
    var said = new List<string>();
    EnumWindows((w, l) => {
        uint owner; GetWindowThreadProcessId(w, out owner);
        var kind = new StringBuilder(64); GetClassName(w, kind, 64);
        if (owner != (uint)pid || kind.ToString() != "#32770") return true;
        var all = new StringBuilder();
        EnumChildWindows(w, (c, m) => {
            var t = new StringBuilder(1000); IntPtr r;
            SendMessageTimeout(c, 0x000D, (IntPtr)1000, t, 2, 500, out r);
            all.Append(t).Append('\n');
            return true;
        }, IntPtr.Zero);
        string text = all.ToString();
        int id = text.Contains("is taking longer than usual to open") ? 6
               : text.Contains("did not open last time") || text.Contains("is already open, but it is not answering") || text.Contains("Open it in safe mode?") ? 7
               : text.Contains("stopped while it was opening") ? 2 : 0;
        if (id != 0 && (id == 2 || GetDlgItem(w, id) != IntPtr.Zero)) {
            PostMessage(w, 0x0111, (IntPtr)id, IntPtr.Zero);
            foreach (var line in text.Split('\n')) if (line.Contains("Portal Launcher ")) { said.Add(line.Trim()); break; }
        }
        return true;
    }, IntPtr.Zero);
    return said.ToArray();
}
'@
    }
    foreach ($said in [PortalLab.Boxes]::Answer($ProcessId)) { "startup question answered by the run: $said" }
}
$clock = [Diagnostics.Stopwatch]::StartNew()
$done = $p.WaitForExit([Math]::Min(20, $TimeoutSec + 30) * 1000)
while (-not $done -and $clock.Elapsed.TotalSeconds -lt $TimeoutSec + 30) {
    Reply-StartupBox $p.Id
    $done = $p.WaitForExit(2000)
}
if (-not $done) {
    $p.Kill()
    'TIMEOUT'
}

$results = Join-Path $Out 'results.json'
if (-not (Test-Path $results)) { 'NO RESULTS'; return }
$r = Get-Content $results -Raw | ConvertFrom-Json
if ($r.shell -ne 'launcher') { 'NOT THE NEW WINDOW: {0} ({1})' -f $r.shell, $r.fellBack }
foreach ($s in ($r.steps | Where-Object { $_.error })) { '  step failed: {0} {1} {2}: {3}' -f $s.do, $s.object, $s.cmd, $s.error }
'start to first frame {0:N0} ms (window up {1:N0} ms)' -f $r.firstFrameMs, $r.startupMs
'qml warnings: {0}' -f @($r.qmlWarnings).Count
foreach ($w in ($r.qmlWarnings | Select-Object -First 8)) { '  ' + $w }
$other = Get-Content $errFile -ErrorAction SilentlyContinue | Where-Object { $_ -match 'QQuick|QML|qrc:|Cannot|TypeError|ReferenceError' -and $_ -notmatch 'UI driver|qt\.qml\.import' } | Select-Object -First 6
foreach ($l in $other) { '  stderr: ' + $l }

# A screen that reads a name its model or backend does not have still draws, with a hole in it: the
# build and the tests pass and the feature is quietly missing. Nothing else checks QML, so the run fails.
$brokenWords = 'Unable to assign|ReferenceError|TypeError|is not defined|is not a type|Cannot assign|Cannot read property|Cannot call method|is not a function|Required property .* was not initialized'
$broken = @(@($r.qmlWarnings) + @(Get-Content $errFile -ErrorAction SilentlyContinue) | Where-Object { $_ -match $brokenWords -and $_ -notmatch 'UI driver' } | Sort-Object -Unique)
if ($broken.Count -gt 0) {
    'BROKEN BINDINGS: {0}' -f $broken.Count
    foreach ($l in ($broken | Select-Object -First 20)) { '  ' + $l }
    if (-not $Lenient) { exit 1 }
}
