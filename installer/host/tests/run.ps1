# SPDX-License-Identifier: GPL-3.0-only
# The installer's tests: every mode, end to end, with the real engine against fake releases that the engine's
# own test server serves on 127.0.0.1 as GitHub would (portal-fake-releases).
#
#   installer\host\tools\build.ps1 -Tests
#   installer\host\tests\run.ps1 -Exe build\installer\test\PortalLauncherInstaller.exe
#
# The test builds (build\installer\test, beside the tools) are the only ones with the sandbox below: the programs
# that ship have no such code. Run it as a standard user, as people run the installer; CI does.
#
# Each test runs in its own sandbox folder (PORTAL_INSTALLER_SANDBOX): the program loads a registry hive file
# from there as HKCU and keeps its shortcuts, temp files and default install folder inside it, so nothing on
# this PC is touched. -Window also opens the window (needs a desktop). -Interop runs the full NSIS installer
# against the real HKCU, so it refuses to run anywhere but a CI runner (a throwaway VM).
param(
    [Parameter(Mandatory = $true)][string]$Exe,
    [string]$Out = (Join-Path ([IO.Path]::GetTempPath()) 'installer-tests'),
    [switch]$Window,
    [switch]$Interop
)

$ErrorActionPreference = 'Stop'
$Exe = (Resolve-Path $Exe).Path
$bin = Split-Path $Exe
$Stage = Join-Path $bin 'portal-stage.exe'
$FakeLauncher = Join-Path $bin 'portal-fake-launcher.exe'
$FakeReleases = Join-Path $bin 'portal-fake-releases.exe'
$OpenWatch = Join-Path $bin 'portal-open-watch.exe'
$Update = Join-Path $bin 'PortalUpdate.exe'
foreach ($f in $Stage, $FakeLauncher, $FakeReleases, $OpenWatch, $Update) { if (-not (Test-Path $f)) { throw "$f is missing: build the installer's test tools too." } }
New-Item -ItemType Directory -Force $Out | Out-Null
$Out = (Resolve-Path $Out).Path
# Run as administrator (CI), the engine changes only a folder that no one but SYSTEM and the administrators may
# change, and no folder above it can be renamed or deleted by anyone else: the sandboxes go in such a folder.
$elevated = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
function Protect-Folder([string]$path) {
    # SYSTEM and the administrators only: no inherited rights, and none of a new disk's own for every user
    $null = icacls $path /inheritance:r /grant:r '*S-1-5-18:(OI)(CI)F' '*S-1-5-32-544:(OI)(CI)F'
    if ($LASTEXITCODE -ne 0) { throw "icacls could not protect $path" }
    $null = icacls $path /remove:g '*S-1-5-11' '*S-1-5-32-545' '*S-1-3-0' '*S-1-1-0'
}
if ($elevated) { Protect-Folder $Out }
# The fake launcher's log. It finds it by walking up from its own folder, since Portal may be started through the
# desktop shell, without this script's environment.
[IO.File]::WriteAllText((Join-Path $Out 'fake-launcher.log'), '')

$script:failures = New-Object System.Collections.Generic.List[string]
$script:results = New-Object System.Collections.Generic.List[string]
$script:current = ''

function Section([string]$name) {
    $script:current = $name
    Write-Host "`n== $name" -ForegroundColor Cyan
}

function Check([bool]$ok, [string]$what) {
    if ($ok) {
        Write-Host "  ok   $what"
    } else {
        Write-Host "  FAIL $what" -ForegroundColor Red
        $script:failures.Add("$($script:current): $what")
    }
}

function Same($actual, $expected, [string]$what) {
    $ok = "$actual" -eq "$expected"
    if (-not $ok) { $what = "$what (got '$actual', expected '$expected')" }
    Check $ok $what
}

# --- the registry hive ---------------------------------------------------------------------------

Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
using System.Runtime.InteropServices.ComTypes;
using System.Text;
using Microsoft.Win32;
using Microsoft.Win32.SafeHandles;

[ComImport, Guid("00021401-0000-0000-C000-000000000046")]
class CShellLink {}

[ComImport, InterfaceType(ComInterfaceType.InterfaceIsIUnknown), Guid("000214F9-0000-0000-C000-000000000046")]
interface IShellLinkW {
    void GetPath([Out, MarshalAs(UnmanagedType.LPWStr)] StringBuilder file, int cch, IntPtr data, uint flags);
}

// WScript.Shell reads a shortcut through the ANSI code page and loses what it cannot hold.
public static class TestLink {
    public static string Target(string lnk) {
        var link = (IShellLinkW)new CShellLink();
        ((IPersistFile)link).Load(lnk, 0);
        var sb = new StringBuilder(32768);
        link.GetPath(sb, sb.Capacity, IntPtr.Zero, 4);
        return sb.ToString();
    }
}

public static class TestWindow {
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern IntPtr FindWindowW(string cls, string title);
    [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr h, uint msg, IntPtr w, IntPtr l);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern IntPtr FindWindowExW(IntPtr parent, IntPtr after, string cls, string title);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetWindowTextW(IntPtr h, System.Text.StringBuilder s, int n);
    [DllImport("user32.dll")] public static extern int GetWindowLongW(IntPtr h, int index);
    [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr after, int x, int y, int w, int cy, uint flags);
    [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] public static extern uint GetDpiForWindow(IntPtr h);
    public struct RECT { public int Left, Top, Right, Bottom; }
    public static string Text(IntPtr h) { var s = new System.Text.StringBuilder(512); GetWindowTextW(h, s, s.Capacity); return s.ToString(); }
    // The client's size in DIPs, as the page lays out in it.
    public static int[] ClientDips(IntPtr h) {
        RECT r; GetClientRect(h, out r); uint dpi = GetDpiForWindow(h); if (dpi == 0) dpi = 96;
        return new int[] { (int)Math.Round((r.Right - r.Left) * 96.0 / dpi), (int)Math.Round((r.Bottom - r.Top) * 96.0 / dpi) };
    }
}

public static class TestHive {
    [DllImport("advapi32.dll", CharSet = CharSet.Unicode)]
    static extern int RegLoadAppKeyW(string file, out IntPtr key, int sam, int options, int reserved);

    // The same private hive the installer loads as HKCU in a sandbox.
    public static RegistryKey Open(string file) {
        IntPtr h;
        int st = RegLoadAppKeyW(file, out h, 0xF003F, 0, 0);
        if (st != 0) throw new Exception("RegLoadAppKey failed: " + st);
        return RegistryKey.FromHandle(new SafeRegistryHandle(h, true));
    }
}
'@

# With no sandbox (the interop tests on a CI runner), the real HKCU.
function Read-Hive([string]$box, [scriptblock]$body) {
    if (-not $box) { & $body ([Microsoft.Win32.Registry]::CurrentUser); return }
    $root = [TestHive]::Open((Join-Path $box 'hive.dat'))
    try { & $body $root } finally { $root.Dispose() }
}

function Value($root, [string]$key, [string]$name = '') {
    $k = $root.OpenSubKey($key)
    if (-not $k) { return $null }
    try { return $k.GetValue($name, $null, 'DoNotExpandEnvironmentNames') } finally { $k.Dispose() }
}

function HasKey($root, [string]$key) {
    $k = $root.OpenSubKey($key)
    if ($k) { $k.Dispose(); return $true }
    return $false
}

function Write-HiveValue([string]$box, [string]$key, [string]$name, [string]$value) {
    Read-Hive $box {
        param($root)
        $k = $root.CreateSubKey($key)
        $k.SetValue($name, $value)
        $k.Dispose()
    }
}

# --- running the program -------------------------------------------------------------------------

function Quote([string]$a) {
    if ($a -notmatch '[\s"]') { return $a }
    # A trailing backslash would escape the closing quote.
    return '"' + ($a -replace '(\\*)"', '$1$1\"' -replace '(\\+)$', '$1$1') + '"'
}

# Runs a program with the sandbox in its environment and returns its exit code.
function Run([string]$box, [string[]]$arguments, [string]$program = $Exe, [hashtable]$environment = @{}, [int]$timeout = 120, [switch]$NoWait) {
    $psi = New-Object Diagnostics.ProcessStartInfo $program
    $psi.Arguments = ($arguments | ForEach-Object { Quote $_ }) -join ' '
    $psi.UseShellExecute = $false
    $psi.WorkingDirectory = $Out
    if ($box) { $psi.EnvironmentVariables['PORTAL_INSTALLER_SANDBOX'] = $box }
    else { $psi.EnvironmentVariables.Remove('PORTAL_INSTALLER_SANDBOX') }
    $psi.EnvironmentVariables['PORTAL_FAKE_LAUNCHER_LOG'] = Join-Path $Out 'fake-launcher.log'
    # Never GitHub: unless a test names a server, a port where nothing answers (offline).
    $psi.EnvironmentVariables['PORTAL_INSTALLER_RELEASES'] = $Nowhere
    foreach ($k in $environment.Keys) {
        if ($null -eq $environment[$k]) { $psi.EnvironmentVariables.Remove($k) } else { $psi.EnvironmentVariables[$k] = $environment[$k] }
    }
    if (-not $Interop -and -not $psi.EnvironmentVariables['PORTAL_INSTALLER_SANDBOX'] -and $program -eq $Exe) {
        throw 'refusing to run the installer outside a sandbox'
    }
    $p = [Diagnostics.Process]::Start($psi)
    if ($NoWait) { return $p }
    if (-not $p.WaitForExit($timeout * 1000)) {
        $p.Kill()
        Check $false "$(Split-Path -Leaf $program) $($psi.Arguments) finished within $timeout s"
        return -1
    }
    return $p.ExitCode
}

function New-Box([string]$name) {
    $box = Join-Path $Out $name
    if (Test-Path $box) { Remove-Item -Recurse -Force $box }
    New-Item -ItemType Directory $box | Out-Null
    return $box
}

function Show-Log([string]$box) {
    $log = Join-Path $box 'Temp\PortalLauncherInstaller.log'
    if (Test-Path $log) { Get-Content $log -Tail 25 | ForEach-Object { Write-Host "    | $_" -ForegroundColor DarkGray } }
}

function Get-Log([string]$box) {
    $log = Join-Path $box 'Temp\PortalLauncherInstaller.log'
    if (-not (Test-Path $log)) { return '' }
    # The program has it open while it runs.
    $s = New-Object IO.FileStream $log, 'Open', 'Read', 'ReadWrite, Delete'
    try { return (New-Object IO.StreamReader $s).ReadToEnd() } finally { $s.Dispose() }
}

function Get-UpdateLog([string]$box) {
    $log = Join-Path $box 'Temp\PortalUpdate.log'
    if (-not (Test-Path $log)) { return '' }
    $s = New-Object IO.FileStream $log, 'Open', 'Read', 'ReadWrite, Delete'
    try { return (New-Object IO.StreamReader $s).ReadToEnd() } finally { $s.Dispose() }
}

# Opens Portal from $dir the way Open Portal does, with the fake launcher behaving as $mode says, and returns what
# the watch saw: @{ state; doing; code; ms }.
function Watch-Open([string]$box, [string]$dir, [string]$mode) {
    [IO.File]::WriteAllText((Join-Path $box 'fake-launcher.mode'), $mode)
    $psi = New-Object Diagnostics.ProcessStartInfo $OpenWatch
    $psi.Arguments = Quote $dir
    $psi.UseShellExecute = $false
    $psi.RedirectStandardOutput = $true
    $psi.EnvironmentVariables['PORTAL_INSTALLER_SANDBOX'] = $box
    $p = [Diagnostics.Process]::Start($psi)
    $out = $p.StandardOutput.ReadToEnd()
    $null = $p.WaitForExit(90000)
    Remove-Item -Force (Join-Path $box 'fake-launcher.mode')
    # Who started the Portal that is still running: the desktop shell when this runs as administrator.
    $fake = Get-CimInstance Win32_Process -Filter "Name = 'portallauncher.exe'" |
        Where-Object { $_.ExecutablePath -and $_.ExecutablePath.StartsWith($dir, 'OrdinalIgnoreCase') } | Select-Object -First 1
    # The watch has exited by now: its pid, not its name, says it was the one.
    $parent = if (-not $fake) { $null }
              elseif ($fake.ParentProcessId -eq $p.Id) { 'portal-open-watch.exe' }
              else { (Get-CimInstance Win32_Process -Filter "ProcessId = $($fake.ParentProcessId)").Name }
    Stop-Fakes $dir
    $f = $out.Trim() -split '\|'
    return @{ state = $f[0]; doing = $f[1]; code = $f[2]; ms = [int]$f[3]; parent = $parent }
}

function Get-LauncherStarts { $f = Join-Path $Out 'fake-launcher.log'; if (Test-Path $f) { @(Get-Content $f).Count } else { 0 } }

function Stop-Fakes([string]$dir) {
    Get-CimInstance Win32_Process -Filter "Name = 'portallauncher.exe'" | Where-Object { $_.ExecutablePath -and $_.ExecutablePath.StartsWith($dir, 'OrdinalIgnoreCase') } |
        ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue }
}

# --- the fake releases ---------------------------------------------------------------------------

$utf8 = New-Object Text.UTF8Encoding($false)

function Random-Bytes([int]$count, [int]$seed) {
    $r = New-Object Random $seed
    $b = New-Object byte[] $count
    $r.NextBytes($b)
    return , $b
}

# A folder portal-fake-releases serves: releases.txt (newest first) and each release's files in <version>\.
# A release with manifest = $false is one from before portal-files.json, installed from its whole zip.
function New-Source([string]$root, [hashtable[]]$releases) {
    if (Test-Path $root) { Remove-Item -Recurse -Force $root }
    New-Item -ItemType Directory -Force $root | Out-Null
    $lines = @()
    $day = 1
    foreach ($rel in $releases) {
        $v = $rel.version
        # Every Windows build ships a manifest.txt that lists its files and itself (tools/write-manifest.ps1).
        $paths = @($rel.files.Keys | Where-Object { $_ -ne 'manifest.txt' }) + 'manifest.txt' | Sort-Object -Unique
        $rel.files['manifest.txt'] = $utf8.GetBytes((($paths -join "`n") + "`n"))
        $manifest = if ($rel.ContainsKey('manifest') -and -not $rel.manifest) { 0 } else { 1 }
        $lines = @(('{0}|2026-12-{1:D2}T12:00:00Z|{2}|{3}|Notes for {0}' -f $v, (10 + $day), $(if ($rel.prerelease) { 1 } else { 0 }), $manifest)) + $lines
        $day++
        foreach ($path in $rel.files.Keys) {
            $file = Join-Path $root "$v\$($path -replace '/', '\')"
            New-Item -ItemType Directory -Force (Split-Path $file) | Out-Null
            [IO.File]::WriteAllBytes($file, [byte[]]$rel.files[$path])
        }
    }
    # newest first, as GitHub lists them: the releases are given oldest first
    [IO.File]::WriteAllText((Join-Path $root 'releases.txt'), (($lines -join "`n") + "`n"), $utf8)
}

# Serves a source folder; returns its address. -Rate slows the line (bytes a second).
$script:servers = New-Object System.Collections.Generic.List[Diagnostics.Process]
function Start-Releases([string]$root, [int]$Rate = 0) {
    $ready = Join-Path $root "address-$Rate.txt"
    Remove-Item -Force $ready -ErrorAction SilentlyContinue
    $argv = @($root, $ready)
    if ($Rate) { $argv += '--rate', "$Rate" }
    $p = Start-Process -FilePath $FakeReleases -ArgumentList ($argv | ForEach-Object { Quote $_ }) -PassThru -WindowStyle Hidden `
        -RedirectStandardOutput (Join-Path $root "server-$Rate.out") -RedirectStandardError (Join-Path $root "server-$Rate.err")
    $script:servers.Add($p)
    $deadline = (Get-Date).AddSeconds(60)
    while (-not (Test-Path $ready) -and -not $p.HasExited -and (Get-Date) -lt $deadline) { Start-Sleep -Milliseconds 50 }
    if (-not (Test-Path $ready)) { throw "the release server for $root did not start: $(Get-Content (Join-Path $root "server-$Rate.err") -Raw)" }
    return (Get-Content $ready -Raw).Trim()
}
function Stop-Servers { foreach ($p in $script:servers) { if (-not $p.HasExited) { $p.Kill() } } }
trap { Stop-Servers; break }

# A port where nothing listens: the default for every run, so a test never reaches GitHub.
$Nowhere = 'http://127.0.0.1:9'

$launcher = [IO.File]::ReadAllBytes($FakeLauncher)
function Launcher([int]$tag) { return , ([byte[]]($launcher + [byte[]](1..$tag))) }   # an overlay changes the hash, not the program
# PortalUpdate.exe ships in Portal's files, a little different in each release: applying an update swaps it too.
$helperBytes = [IO.File]::ReadAllBytes($Update)
function Helper([int]$tag) { return , ([byte[]]($helperBytes + [byte[]](1..$tag))) }

$qmldir = $utf8.GetBytes("module QtQuick.Window`n")
$big = Random-Bytes (3MB) 7
$v1 = @{ version = '2.0.0'; files = @{
        'portallauncher.exe' = (Launcher 1); 'Qt6Core.dll' = (Random-Bytes 300000 1); 'qml/QtQuick/Window/qmldir' = $qmldir
        'données/thé.txt' = $utf8.GetBytes('v1'); 'old.txt' = $utf8.GetBytes('only in 2.0.0'); 'big.bin' = $big; 'PortalUpdate.exe' = (Helper 1)
    } }
$v2 = @{ version = '2.1.0'; files = @{
        'portallauncher.exe' = (Launcher 2); 'Qt6Core.dll' = (Random-Bytes 300000 2); 'qml/QtQuick/Window/qmldir' = $qmldir
        'données/thé.txt' = $utf8.GetBytes('v2'); 'new/added.txt' = $utf8.GetBytes('new in 2.1.0'); 'big.bin' = $big; 'PortalUpdate.exe' = (Helper 2)
    } }
$v3 = @{ version = '2.2.0-beta.1'; prerelease = $true; files = @{
        'portallauncher.exe' = (Launcher 3); 'Qt6Core.dll' = (Random-Bytes 300000 2); 'qml/QtQuick/Window/qmldir' = $qmldir
        'données/thé.txt' = $utf8.GetBytes('v3'); 'new/added.txt' = $utf8.GetBytes('changed in 2.2.0-beta.1'); 'big.bin' = $big
        'PortalUpdate.exe' = (Helper 3)
    } }
$source = Join-Path $Out 'source'
New-Source $source @($v1, $v2, $v3)
$address = Start-Releases $source
$withSource = @{ PORTAL_INSTALLER_RELEASES = $address }

function Expected([hashtable]$release) {
    $map = @{}
    foreach ($path in $release.files.Keys) {
        $file = Join-Path $source "$($release.version)\$($path -replace '/', '\')"
        $map[$path] = (Get-FileHash -Algorithm SHA256 $file).Hash
    }
    return $map
}

# The folder holds exactly the release's files (plus the installer and its record), each one intact.
function Test-Files([string]$dir, [hashtable]$release) {
    $want = Expected $release
    $bad = @()
    foreach ($path in $want.Keys) {
        $file = Join-Path $dir ($path -replace '/', '\')
        if (-not (Test-Path -LiteralPath $file) -or (Get-FileHash -Algorithm SHA256 -LiteralPath $file).Hash -ne $want[$path]) { $bad += $path }
    }
    Check ($bad.Count -eq 0) "every file of $($release.version) is in place and intact$(if ($bad) { ': not ' + ($bad -join ', ') })"
    $extra = Get-ChildItem -LiteralPath $dir -Recurse -File -Force | ForEach-Object { $_.FullName.Substring($dir.Length + 1).Replace('\', '/') } |
        Where-Object { -not $want.ContainsKey($_) -and $_ -notin @('PortalLauncherInstaller.exe', 'portal-install.json') }
    Check (@($extra).Count -eq 0) "nothing else is left in the folder$(if ($extra) { ': ' + ($extra -join ', ') })"
    $json = Join-Path $dir 'portal-install.json'
    $record = if (Test-Path -LiteralPath $json) { Get-Content -LiteralPath $json -Raw -Encoding UTF8 | ConvertFrom-Json } else { $null }
    Same $record.version $release.version 'portal-install.json names the version'
    Check (Test-Path -LiteralPath (Join-Path $dir 'PortalLauncherInstaller.exe')) 'the installer keeps a copy of itself in the folder'
    Check (-not (Test-Path -LiteralPath (Join-Path $dir '.portal-update'))) 'the engine''s folder is gone'
}

# DoNotVerify: a fresh user (CI's standard one) has no Desktop folder until something is put on it
function StartMenu([string]$box) { if ($box) { Join-Path $box 'StartMenu' } else { [Environment]::GetFolderPath('Programs', 'DoNotVerify') } }
function Desktop([string]$box) { if ($box) { Join-Path $box 'Desktop' } else { [Environment]::GetFolderPath('Desktop', 'DoNotVerify') } }

function Test-Registration([string]$box, [string]$dir, [string]$version, [bool]$startMenu, [bool]$desktop, [string]$pinned) {
    $exe = Join-Path $dir 'portallauncher.exe'
    $setup = Join-Path $dir 'PortalLauncherInstaller.exe'
    Read-Hive $box {
        param($root)
        $u = 'Software\Microsoft\Windows\CurrentVersion\Uninstall\PortalLauncher'
        Same (Value $root 'Software\PortalLauncher' 'InstallDir') $dir 'InstallDir'
        Same (Value $root $u 'DisplayName') 'Portal Launcher' 'uninstall entry: DisplayName'
        Same (Value $root $u 'DisplayVersion') $version 'uninstall entry: DisplayVersion'
        Same (Value $root $u 'InstallLocation') $dir 'uninstall entry: InstallLocation'
        Same (Value $root $u 'DisplayIcon') $exe 'uninstall entry: DisplayIcon'
        Same (Value $root $u 'UninstallString') "`"$setup`" --uninstall" 'uninstall entry: UninstallString'
        Same (Value $root $u 'QuietUninstallString') "`"$setup`" --uninstall --quiet" 'uninstall entry: QuietUninstallString'
        Same (Value $root $u 'ModifyPath') "`"$setup`"" 'uninstall entry: ModifyPath'
        Same (Value $root $u 'Publisher') 'Portal Launcher Contributors' 'uninstall entry: Publisher'
        Same (Value $root $u 'NoModify') 0 'uninstall entry: NoModify'
        Same (Value $root $u 'NoRepair') 1 'uninstall entry: NoRepair'
        Check ((Value $root $u 'EstimatedSize') -gt 3000) 'uninstall entry: EstimatedSize in KB'
        Check ((Value $root $u 'InstallDate') -match '^\d{8}$') 'uninstall entry: InstallDate'
        Check ((Value $root $u 'Version') -match '^\d+\.\d+\.\d+\.\d+$') 'uninstall entry: Version has four parts'
        foreach ($scheme in 'portallauncher', 'portal', 'modrinth', 'curseforge') {
            Same (Value $root "Software\Classes\$scheme\shell\open\command") "`"$exe`" `"%1`"" "${scheme}:// opens Portal"
            Check ($null -ne (Value $root "Software\Classes\$scheme" 'URL Protocol')) "${scheme}:// is a URL protocol"
        }
        Same (Value $root 'Software\Classes\.mrpack') 'PortalLauncher.App' '.mrpack opens in Portal'
        Same (Value $root 'Software\Classes\PortalLauncher.App\shell\open\command') "`"$exe`" -I `"%1`"" 'the Portal file type opens with -I'
        Check (HasKey $root 'Software\Classes\.zip\OpenWithProgids') '.zip offers Portal in Open with'
        Same (Value $root 'Software\PortalLauncher\Update' 'Auto') 1 'Update\Auto'
        Same (Value $root 'Software\PortalLauncher\Update' 'Channel') 'stable' 'Update\Channel'
        Same (Value $root 'Software\PortalLauncher\Update' 'Pinned') $pinned 'Update\Pinned'
        Check ($null -ne (Value $root 'Software\PortalLauncher\Update' 'LastCheck')) 'Update\LastCheck'
    }
    $sm = Join-Path (StartMenu $box) 'Portal Launcher.lnk'
    $dt = Join-Path (Desktop $box) 'Portal Launcher.lnk'
    Same (Test-Path -LiteralPath $sm) $startMenu 'Start menu shortcut'
    Same (Test-Path -LiteralPath $dt) $desktop 'desktop shortcut'
    if (Test-Path -LiteralPath $sm) { Same ([TestLink]::Target($sm)) $exe 'the Start menu shortcut opens Portal' }
}

function Test-Removed([string]$box, [string]$dir) {
    Read-Hive $box {
        param($root)
        Check (-not (HasKey $root 'Software\Microsoft\Windows\CurrentVersion\Uninstall\PortalLauncher')) 'the uninstall entry is gone'
        Check (-not (HasKey $root 'Software\PortalLauncher')) 'Software\PortalLauncher is gone'
        foreach ($scheme in 'portallauncher', 'portal', 'modrinth', 'curseforge') { Check (-not (HasKey $root "Software\Classes\$scheme")) "${scheme}:// is gone" }
        Check (-not (HasKey $root 'Software\Classes\PortalLauncher.App')) 'the Portal file type is gone'
        Same (Value $root 'Software\Classes\.mrpack') '' '.mrpack has its old class back'
    }
    Check (-not (Test-Path -LiteralPath (Join-Path (StartMenu $box) 'Portal Launcher.lnk'))) 'the Start menu shortcut is gone'
    Check (-not (Test-Path -LiteralPath (Join-Path (Desktop $box) 'Portal Launcher.lnk'))) 'the desktop shortcut is gone'
    $deadline = (Get-Date).AddSeconds(15)
    while ((Test-Path -LiteralPath $dir) -and (Get-Date) -lt $deadline) { Start-Sleep -Milliseconds 250 }
    Check (-not (Test-Path -LiteralPath $dir)) 'the install folder is gone'
}

# =================================================================================================

Section 'the command line'
$box = New-Box 'args'
Same (Run $box '--bogus', 'value', '--not-opened', 'crashed') 9 'with the window, an unknown option is passed over (later versions may add some)'
Check ((Get-Log $box) -match 'ignored: --bogus') 'and said in the log'
Check ((Get-Log $box) -match 'ignored: value') 'a word that is no option is never read as one'
Same (Run $box '--quiet', '--uninstal') 2 'in a quiet run, an unknown option is refused: a typo never installs instead'
Same (Run $box '--quiet', 'uninstall') 2 'and so is a word that is no option'
Same (Run $box '--hint', 's', '--not-opened', 'crashed') 9 'a stray "s" is never --quiet (the window path, not 2 for --not-opened with --quiet)'
Same (Run $box '--quiet', 'h') 2 '"h" alone is no option either: not --help'
Same (Run $box '--help', '--quiet') 0 '--help exits 0'
Same (Run $box '--apply', 'x', '--quiet') 2 '--apply is PortalUpdate.exe''s, not the installer''s (2)'
Same (Run $box '--not-opened', '--quiet') 2 '--not-opened goes alone (2)'
Same (Run $box '--not-opened', '--repair', '--quiet') 2 'and is one action at a time (2)'
Same (Run $box '--code', 'C0000005', '--quiet') 2 '--code goes with --not-opened (2)'
Same (Run $box '--not-opened') 9 '--not-opened with nothing installed exits 9, with no window'
Same (Run $box '--not-opened', 'sideways', '--code', '0xC00000050000') 9 'a state and a code it does not know are read, not refused'
Check ((Get-Log $box) -match 'ignored: --not-opened sideways \(read as crashed\)') 'the state is read as crashed'
Same (Run $box '--uninstall', '--quiet') 9 'uninstall with nothing installed exits 9'
Same (Run $box '--repair', '--quiet') 9 'repair with nothing installed exits 9'
Same (Run $box '--quiet') 5 'offline exits 5'
Same (Run $box '--quiet', '--version', '9.9.9' -environment $withSource) 10 'a version that is not a release exits 10'
Same (Run $box '--quiet', '--dir', 'relative\folder' -environment $withSource) 2 'a relative folder is a bad argument (2)'
Same (Run $box '--quiet', '--dir', '\\server\share\Portal' -environment $withSource) 11 'a network folder exits 11'
Same (Run $box '--quiet', '--dir', (Join-Path $env:SystemRoot 'PortalTest') -environment $withSource) 11 'the Windows folder exits 11'
Check (-not (Test-Path (Join-Path $env:SystemRoot 'PortalTest'))) 'and nothing was made there'
# A folder this user may make folders in but not put files in (as a standard user's C:\): a new folder in it will
# do. 10, for the version that is not a release, says the folder check passed; 11 would have come first.
$foldersOnly = Join-Path $box 'folders-only'
$nothing = Join-Path $box 'nothing'
New-Item -ItemType Directory -Force $foldersOnly, $nothing | Out-Null
$me = [Security.Principal.WindowsIdentity]::GetCurrent().Name
$null = icacls $foldersOnly /inheritance:r /grant:r "${me}:(AD,RX)"
$null = icacls $nothing /inheritance:r /grant:r "${me}:(RX)"
Same (Run $box '--quiet', '--version', '9.9.9', '--dir', (Join-Path $foldersOnly 'Games\Portal') -environment $withSource) 10 'a new folder where folders may be made but not files will do'
Check ((Get-ChildItem -Force $foldersOnly | Measure-Object).Count -eq 0) 'and the check left nothing there'
Same (Run $box '--quiet', '--version', '9.9.9', '--dir', (Join-Path $nothing 'Portal') -environment $withSource) 11 'one where neither may be made exits 11'
Check ((Get-Log $box) -match 'the folder will not do: readonly') 'and the log says why'
$null = icacls $foldersOnly /reset
$null = icacls $nothing /reset
$od = Join-Path $box 'OneDrive'
Same (Run $box '--quiet', '--dir', (Join-Path $od 'Portal') -environment @{ PORTAL_INSTALLER_RELEASES = $address; OneDrive = $od }) 11 'a folder in OneDrive exits 11'
Same (Run $box '--quiet' -environment @{ PORTAL_INSTALLER_SANDBOX = (Join-Path $box 'hive.dat\nope') }) 12 'a sandbox whose hive cannot load exits 12'
Check ((Get-ChildItem (Join-Path $box 'LocalAppData') -Recurse -File -ErrorAction SilentlyContinue | Measure-Object).Count -eq 0) 'none of that installed anything'

if (([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    Section 'not enough space'
    # A 24 MB disk of its own, and a release that needs more than that.
    $box = New-Box 'space'
    $vhd = Join-Path $box 'small.vhdx'
    $letter = [char[]](70..90) | Where-Object { -not (Test-Path "$($_):\") } | Select-Object -Last 1
    $script = Join-Path $box 'diskpart.txt'
    Set-Content $script "create vdisk file=`"$vhd`" maximum=24 type=expandable`nselect vdisk file=`"$vhd`"`nattach vdisk`ncreate partition primary`nformat fs=ntfs quick label=PortalTest`nassign letter=$letter" -Encoding ASCII
    $null = diskpart /s $script
    try {
        if (Test-Path "$($letter):\") { Protect-Folder "$($letter):\" }   # a new disk lets every user add folders
        Check (Test-Path "$($letter):\") "a 24 MB disk at $($letter):"
        $wide = Join-Path $Out 'source-big'
        New-Source $wide @(@{ version = '3.0.0'; files = @{ 'portallauncher.exe' = (Launcher 4); 'big.bin' = (Random-Bytes (40MB) 9) } })
        $code = Run $box '--quiet', '--dir', "$($letter):\Portal" -environment @{ PORTAL_INSTALLER_RELEASES = (Start-Releases $wide) }
        Same $code 6 'not enough space exits 6'
        Check (-not (Test-Path "$($letter):\Portal\portallauncher.exe")) 'and nothing was installed'
    } finally {
        Set-Content $script "select vdisk file=`"$vhd`"`ndetach vdisk" -Encoding ASCII
        $null = diskpart /s $script
    }
}

Section 'install an older version, quietly'
$box = New-Box 'main'
$dir = Join-Path $box 'LocalAppData\Programs\PortalLauncher'
Same (Run $box '--quiet', '--version', '2.0.0' -environment $withSource) 0 'exit 0'
Test-Files $dir $v1
Test-Registration $box $dir '2.0.0' $true $false '2.0.0'
Check ((Get-Log $box) -notmatch [regex]::Escape($env:USERNAME)) 'the log holds no user name'
Read-Hive $box {
    param($root)
    Same (Value $root 'Software\PortalLauncher\Privacy' 'Statistics') $null 'a quiet install without --no-statistics leaves play statistics to the account'
}

Section 'update to the newest (a patch)'
$lock = Join-Path $box 'Temp\pl4242-lockfile'
[IO.File]::WriteAllText($lock, '')
$before = (Get-Item -LiteralPath (Join-Path $dir 'big.bin')).LastWriteTimeUtc
Same (Run $box '--quiet' -environment $withSource) 0 'exit 0'
Test-Files $dir $v2
Same (Get-Item -LiteralPath (Join-Path $dir 'big.bin')).LastWriteTimeUtc $before 'an unchanged file is left alone'
Test-Registration $box $dir '2.1.0' $true $false ''
Check (-not (Test-Path -LiteralPath $lock)) 'a stale lock of Portal''s in the temp folder is cleared'

Section 'repair'
[IO.File]::WriteAllText((Join-Path $dir 'Qt6Core.dll'), 'broken')
Remove-Item -LiteralPath (Join-Path $dir 'données\thé.txt')
Same (Run $box '--repair', '--quiet' -environment $withSource) 0 'exit 0'
Test-Files $dir $v2
Test-Registration $box $dir '2.1.0' $true $false ''

Section 'Portal is open'
# Something to swap, so Portal has to close (with nothing to change, it is left open).
[IO.File]::WriteAllText((Join-Path $dir 'Qt6Core.dll'), 'broken')
$fake = Start-Process -FilePath (Join-Path $dir 'portallauncher.exe') -PassThru
Start-Sleep -Milliseconds 500
Same (Run $box '--repair', '--quiet' -environment $withSource) 0 'a quiet run closes Portal once the download is done, and goes on'
Check ($fake.HasExited) 'Portal was asked to close and did'
[IO.File]::WriteAllText((Join-Path $dir 'Qt6Core.dll'), 'broken')
$fake = Start-Process -FilePath (Join-Path $dir 'portallauncher.exe') -ArgumentList '--stubborn' -PassThru
Start-Sleep -Milliseconds 500
Same (Run $box '--repair', '--quiet' -environment $withSource) 7 'one that does not close is waited for, then 7: never ended by force'
Check (-not $fake.HasExited) 'and it is still running'
Same ([IO.File]::ReadAllText((Join-Path $dir 'Qt6Core.dll'))) 'broken' 'with nothing swapped under it'
Stop-Fakes $dir
Same (Run $box '--repair', '--quiet' -environment $withSource) 0 'once it is closed, the repair goes in'

Section 'the launcher applies its own update (PortalUpdate.exe)'
# As the launcher does: the engine stages into <install>\.portal-update\<version>, beside its staged.json, and
# PortalUpdate.exe from Portal's own files swaps it in once the launcher has quit.
$staging = Join-Path $dir '.portal-update\2.2.0-beta.1'
Same (Run $null $dir, $address, '2.2.0-beta.1' -program $Stage) 0 'the engine stages 2.2.0-beta.1'
Check (Test-Path -LiteralPath (Join-Path $staging 'stage.json')) 'into the engine''s staging folder'
$helper = Join-Path $dir 'PortalUpdate.exe'
Same (Get-FileHash -LiteralPath $helper).Hash (Expected $v2)['PortalUpdate.exe'] 'PortalUpdate.exe of 2.1.0 is in Portal''s files'
$lock = Join-Path $box 'Temp\pl5151-lockfile'
[IO.File]::WriteAllText($lock, '')
$fake = Start-Process -FilePath (Join-Path $dir 'portallauncher.exe') -ArgumentList '--exit-after', '2500' -PassThru
$starts = Get-LauncherStarts
$t = [Diagnostics.Stopwatch]::StartNew()
# The new version opens as Portal 2.1.2 and later do, saying so in startup.txt: PortalUpdate.exe watches for it.
[IO.File]::WriteAllText((Join-Path $box 'fake-launcher.mode'), 'open')
Same (Run $box '--apply', $staging, '--pid', "$($fake.Id)", '--relaunch' -program $helper) 0 'exit 0'
Remove-Item -Force (Join-Path $box 'fake-launcher.mode')
Check ($t.ElapsedMilliseconds -ge 2000) 'it waited for the launcher to exit'
Check ($t.ElapsedMilliseconds -lt 30000) 'and ended once the new version was open'
Test-Files $dir $v3
Same (Get-FileHash -LiteralPath $helper).Hash (Expected $v3)['PortalUpdate.exe'] 'it swapped itself for the new one, though it was running'
Test-Registration $box $dir '2.2.0-beta.1' $true $false ''
$deadline = (Get-Date).AddSeconds(10)
while ((Get-LauncherStarts) -le $starts -and (Get-Date) -lt $deadline) { Start-Sleep -Milliseconds 200 }
Check ((Get-LauncherStarts) -gt $starts) 'Portal was started again'
Check (-not (Test-Path -LiteralPath $lock)) 'a stale lock of Portal''s is cleared'
Check (-not (Test-Path -LiteralPath (Join-Path $dir '.portal-update\staged.json'))) 'the launcher''s staged.json is gone'
Check ((Get-UpdateLog $box) -match 'exit 0') 'it keeps its own log'
Check ((Get-UpdateLog $box) -notmatch 'started the installer') 'the new version opened: nothing more to say'
Stop-Fakes $dir
$resultFile = Join-Path $box "LocalAppData\PortalLauncher\result-$($fake.Id).json"
Check (Test-Path -LiteralPath $resultFile) 'its result is beside startup.txt, named by the launcher''s pid'
if (Test-Path -LiteralPath $resultFile) {
    $resultText = Get-Content -Raw -LiteralPath $resultFile
    $result = $resultText | ConvertFrom-Json
    Same "$($result.format) $($result.pid) $($result.to) $($result.exit)" "1 $($fake.Id) 2.2.0-beta.1 0" 'format, pid, to and exit'
    # as written: ConvertFrom-Json would make a date of it
    Check ($resultText -match '"finished":"\d{4}-\d\d-\d\dT\d\d:\d\d:\d\dZ"') "finished is UTC ISO 8601 ($resultText)"
    Check (-not (Test-Path -LiteralPath "$resultFile.part")) 'written whole: no part file left'
    Remove-Item -LiteralPath $resultFile
}
Same (Run $box '--apply', $staging, '--pid', "$($fake.Id)" -program $helper) 0 'the same update again, which is in already: nothing to do, and no failure'
$code = Run $box '--apply', (Join-Path $dir '.portal-update\2.1.0'), '--pid', "$($fake.Id)" -program $helper
Check ($code -ne 0) "with another version and nothing staged it fails (exit $code)"
Test-Files $dir $v3
Same (Run $box '--apply', 'relative\.portal-update\2.0.0', '--pid', '4' -program $helper) 2 'a relative folder exits 2'
Same (Run $box '--apply', $staging -program $helper) 2 'no --pid exits 2'
Same (Run $box '--apply', (Join-Path $box 'nowhere\.portal-update\2.0.0'), '--pid', '4' -program $helper) 9 'a folder with no Portal exits 9'
Same ((Get-Content -Raw -LiteralPath (Join-Path $box 'LocalAppData\PortalLauncher\result-4.json') | ConvertFrom-Json).exit) 9 'and says so in its result'

Section 'closing PortalUpdate.exe while it waits'
# A launcher that never quits: the window shows after a second with its close button, and closing it stops the
# update before anything moved.
$staging = Join-Path $dir '.portal-update\2.1.0'
Same (Run $null $dir, $address, '2.1.0' -program $Stage) 0 'the engine stages 2.1.0'
$fake = Start-Process -FilePath (Join-Path $dir 'portallauncher.exe') -ArgumentList '--stubborn' -PassThru
$p = Run $box '--apply', $staging, '--pid', "$($fake.Id)", '--relaunch' -program $helper -NoWait
$deadline = (Get-Date).AddSeconds(10)
$w = [IntPtr]::Zero
while ((Get-Date) -lt $deadline -and -not $p.HasExited) {
    $w = [TestWindow]::FindWindowW('PortalUpdate', [NullString]::Value)   # $null would be "": only untitled windows
    if ($w -ne [IntPtr]::Zero -and [TestWindow]::IsWindowVisible($w)) { break }
    Start-Sleep -Milliseconds 100
}
Check ($w -ne [IntPtr]::Zero) 'its window came up while it waited'
$null = [TestWindow]::PostMessageW($w, 0x0010, [IntPtr]::Zero, [IntPtr]::Zero)   # WM_CLOSE
Check ($p.WaitForExit(15000)) 'it ended once closed'
if ($p.HasExited) { Same $p.ExitCode 3 'closed while waiting exits 3' } else { $p.Kill() }
Same (Get-FileHash -LiteralPath (Join-Path $dir 'portallauncher.exe')).Hash (Expected $v3)['portallauncher.exe'] 'nothing was changed'
Stop-Fakes $dir

Section 'Portal opened again while its update waits'
# The Portal that is open again has the update as ready, and hands it over when it closes: this run steps back.
$starts = Get-LauncherStarts
$again = Start-Process -FilePath (Join-Path $dir 'portallauncher.exe') -PassThru
Same (Run $box '--apply', $staging, '--pid', "$($fake.Id)" -program $helper -timeout 40) 3 'it steps back (3) instead of waiting for Portal to close'
Check (-not $again.HasExited) 'Portal stays open'
Same (Get-LauncherStarts) ($starts + 1) 'and is not started once more'
# After Restart now it is: the one that runs may have no window, and an open Portal only comes forward.
Same (Run $box '--apply', $staging, '--pid', "$($fake.Id)", '--relaunch' -program $helper -timeout 40) 3 'asked to open Portal, it steps back too'
$deadline = (Get-Date).AddSeconds(10)
while ((Get-LauncherStarts) -lt ($starts + 2) -and (Get-Date) -lt $deadline) { Start-Sleep -Milliseconds 200 }
Same (Get-LauncherStarts) ($starts + 2) 'and starts Portal, so that it comes forward'
Same (Get-FileHash -LiteralPath (Join-Path $dir 'portallauncher.exe')).Hash (Expected $v3)['portallauncher.exe'] 'nothing was changed'
Check (Test-Path -LiteralPath (Join-Path $staging 'stage.json')) 'and the update is still staged'
Stop-Fakes $dir

Section 'a game holding Portal''s files'
# Minecraft's java.exe keeps Portal's agent jars open while a game runs. PortalUpdate.exe waits for it as long as it
# takes (the Restart Manager says who holds what), names it in the launcher's own words, and closing its window
# keeps the update staged for next time.
$games = Join-Path $box 'Games'
New-Item -ItemType Directory -Force $games | Out-Null
$java = Join-Path $games 'java.exe'
Copy-Item -LiteralPath $FakeLauncher $java
$game = Start-Process -FilePath $java -ArgumentList '--hold', (Quote (Join-Path $dir 'données\thé.txt')) -PassThru
[IO.File]::WriteAllText((Join-Path $staging 'apply-words.json'), '{"lang":"de","line.waiting":"Warten, bis {holder} geschlossen ist","holder.minecraft":"Minecraft (Test)","button.cancel":"Abbrechen"}')
function Wait-GameLine($p) {
    $deadline = (Get-Date).AddSeconds(15)
    while ((Get-Date) -lt $deadline -and -not $p.HasExited) {
        $w = [TestWindow]::FindWindowW('PortalUpdate', [NullString]::Value)
        if ($w -ne [IntPtr]::Zero -and [TestWindow]::IsWindowVisible($w)) {
            $bar = [TestWindow]::FindWindowExW($w, [IntPtr]::Zero, 'msctls_progress32', [NullString]::Value)
            $said = [TestWindow]::Text($bar)
            if ($said -like 'Warten*') { return @{ window = $w; said = $said } }
        }
        Start-Sleep -Milliseconds 100
    }
    return @{ window = [IntPtr]::Zero; said = '' }
}
$p = Run $box '--apply', $staging, '--pid', "$($fake.Id)" -program $helper -NoWait
$seen = Wait-GameLine $p
Same $seen.said 'Warten, bis Minecraft (Test) geschlossen ist' 'it waits for the game, named in the launcher''s words'
$cancel = [TestWindow]::FindWindowExW($seen.window, [IntPtr]::Zero, 'Button', [NullString]::Value)
Check ($cancel -ne [IntPtr]::Zero -and [TestWindow]::IsWindowVisible($cancel)) 'with a Cancel button'
Same ([TestWindow]::Text($cancel)) 'Abbrechen' 'in those words too'
Start-Sleep -Seconds 3
Check (-not $p.HasExited) 'for as long as it takes'
$null = [TestWindow]::PostMessageW($cancel, 0x00F5, [IntPtr]::Zero, [IntPtr]::Zero)   # BM_CLICK
Check ($p.WaitForExit(15000)) 'it ended once Cancel was pressed'
if ($p.HasExited) { Same $p.ExitCode 3 'cancelled while waiting for the game exits 3' } else { $p.Kill() }
Same (Get-FileHash -LiteralPath (Join-Path $dir 'portallauncher.exe')).Hash (Expected $v3)['portallauncher.exe'] 'nothing was changed'
Check (Test-Path -LiteralPath (Join-Path $staging 'stage.json')) 'and the update is still staged'
# Another program has two of the links by now, and one of them is not there any more.
$classes = 'Software\Classes'
$other = "`"$FakeLauncher`" `"%1`""
Write-HiveValue $box "$classes\curseforge\shell\open\command" '' $other
Write-HiveValue $box "$classes\modrinth\shell\open\command" '' "$(Join-Path $box 'gone app\app.exe') `"%1`""
Write-HiveValue $box "$classes\Other.App\shell\open\command" '' $other
Write-HiveValue $box "$classes\.mrpack" '' 'Other.App'
$p = Run $box '--apply', $staging, '--pid', "$($fake.Id)" -program $helper -NoWait
$seen = Wait-GameLine $p
Check ($seen.window -ne [IntPtr]::Zero) 'waiting for the game again'
# Portal opened and closed once more: a second run. Two that wait at once would wait for each other for ever.
$second = Run $box '--apply', $staging, '--pid', "$($fake.Id)" -program $helper -NoWait
Check ($p.WaitForExit(15000)) 'a newer run takes over from the one that waits'
if ($p.HasExited) { Same $p.ExitCode 3 'which exits 3' } else { $p.Kill() }
Start-Sleep -Seconds 2
Check (-not $second.HasExited) 'and waits for the game in its place'
$p = $second
$game.Kill()
Check ($p.WaitForExit(30000)) 'once the game ends, it goes on'
if ($p.HasExited) { Same $p.ExitCode 0 'and exits 0' } else { $p.Kill() }
Test-Files $dir $v2
Check ((Get-UpdateLog $box) -match 'waiting for java\.exe') 'its log names the program it waited for'
Read-Hive $box {
    param($root)
    $portal = "`"$(Join-Path $dir 'portallauncher.exe')`" `"%1`""
    Same (Value $root "$classes\curseforge\shell\open\command") $other 'an update leaves curseforge:// with the program that has it'
    Same (Value $root "$classes\.mrpack") 'Other.App' 'and .mrpack files'
    Same (Value $root "$classes\modrinth\shell\open\command") $portal 'a link whose program is gone opens Portal'
    Same (Value $root "$classes\portal\shell\open\command") $portal 'portal:// always does'
}
Write-HiveValue $box "$classes\curseforge\shell\open\command" '' "`"$(Join-Path $dir 'portallauncher.exe')`" `"%1`""
Write-HiveValue $box "$classes\.mrpack" '' 'PortalLauncher.App'

if ($Window) {
    Section 'the new version does not open'
    # Portal crashes as it starts: PortalUpdate.exe has the installer say so, on its "Portal didn't open" screen.
    $staging = Join-Path $dir '.portal-update\2.2.0-beta.1'
    Same (Run $null $dir, $address, '2.2.0-beta.1' -program $Stage) 0 'the engine stages 2.2.0-beta.1'
    [IO.File]::WriteAllText((Join-Path $box 'fake-launcher.mode'), 'crash')
    Same (Run $box '--apply', $staging, '--pid', "$($fake.Id)", '--relaunch' -program $helper) 0 'the swap itself goes in (exit 0)'
    Remove-Item -Force (Join-Path $box 'fake-launcher.mode')
    Test-Files $dir $v3
    $deadline = (Get-Date).AddSeconds(30)
    while ((Get-Log $box) -notmatch '(?s)--not-opened: crashed while loading your instances.*page shown' -and (Get-Date) -lt $deadline) { Start-Sleep -Milliseconds 200 }
    Check ((Get-UpdateLog $box) -match 'started the installer: --not-opened') 'PortalUpdate.exe started the installer with --not-opened'
    Check ((Get-Log $box) -match '(?s)--not-opened: crashed while loading your instances.*page shown') 'which opened on what the start said'
    Get-CimInstance Win32_Process -Filter "Name = 'PortalLauncherInstaller.exe'" |
        Where-Object { $_.ExecutablePath -and $_.ExecutablePath.StartsWith($dir, 'OrdinalIgnoreCase') } |
        ForEach-Object { $q = Get-Process -Id $_.ProcessId -ErrorAction SilentlyContinue; if ($q) { $null = $q.CloseMainWindow(); if (-not $q.WaitForExit(10000)) { $q.Kill() } } }
    Stop-Fakes $dir
}

Section 'uninstall, from the copy in the install folder'
Same (Run $box '--uninstall', '--quiet' -program (Join-Path $dir 'PortalLauncherInstaller.exe')) 0 'exit 0'
Test-Removed $box $dir
Same (Run $box '--uninstall', '--quiet') 9 'a second uninstall finds nothing'

Section 'a folder with spaces and letters outside ASCII'
$box = New-Box 'unicode'
$dir = Join-Path $box 'Mes Programmes\Portál Lançeur ✓'
Same (Run $box '--quiet', '--dir', $dir, '--no-statistics' -environment $withSource) 0 'exit 0'
Test-Files $dir $v2
Test-Registration $box $dir '2.1.0' $true $false ''
Read-Hive $box {
    param($root)
    Same (Value $root 'Software\PortalLauncher\Privacy' 'Statistics') 0 '--no-statistics: Privacy\Statistics is 0'
    Check ((Value $root 'Software\PortalLauncher\Privacy' 'StatisticsOffAt') -match '^\d{4}-\d\d-\d\dT\d\d:\d\d:\d\dZ$') 'and the off is stamped, for the launcher to take up once'
}
Same (Run $box '--repair', '--quiet' -environment $withSource) 0 'a repair of that install'
Read-Hive $box {
    param($root)
    Same (Value $root 'Software\PortalLauncher\Privacy' 'Statistics') 0 'leaves the statistics choice as it was'
}
Same (Run $box '--uninstall', '--quiet' -program (Join-Path $dir 'PortalLauncherInstaller.exe')) 0 'uninstall exits 0'
Test-Removed $box $dir

Section 'a release from before portal-files.json'
# Every release up to 2.1.1: no manifest, so the engine fetches the whole zip, checks it against the sha256 in
# the release's notes, and writes the manifest itself from what it unpacked.
$box = New-Box 'legacy'
$old = @{ version = '2.1.1'; manifest = $false; files = @{
        'portallauncher.exe' = (Launcher 5); 'Qt6Core.dll' = (Random-Bytes 300000 5); 'qml/QtQuick/Window/qmldir' = $qmldir
        'données/thé.txt' = $utf8.GetBytes('legacy'); 'big.bin' = $big
    } }
$legacySource = Join-Path $Out 'source-legacy'
New-Source $legacySource @($old)
$dir = Join-Path $box 'LocalAppData\Programs\PortalLauncher'
$code = Run $box '--quiet' -environment @{ PORTAL_INSTALLER_RELEASES = (Start-Releases $legacySource) }
Same $code 0 'exit 0'
if ($code -eq 0) {
    $saved = $source; $source = $legacySource
    Test-Files $dir $old
    $source = $saved
    Same (Run $box '--uninstall', '--quiet' -program (Join-Path $dir 'PortalLauncherInstaller.exe')) 0 'uninstall exits 0'
    Test-Removed $box $dir
} else { Show-Log $box }

Section 'stale uninstall entries (2.1.1)'
$box = New-Box 'stale'
$gone = Join-Path $box 'Gone'
Write-HiveValue $box 'Software\Microsoft\Windows\CurrentVersion\Uninstall\PortalLauncher' 'InstallLocation' $gone
Write-HiveValue $box 'Software\Microsoft\Windows\CurrentVersion\Uninstall\PortalLauncher' 'UninstallString' "`"$gone\uninstall.exe`""
Write-HiveValue $box 'Software\Microsoft\Windows\CurrentVersion\Uninstall\PrismLauncher' 'DisplayName' 'Portal Launcher'
Write-HiveValue $box 'Software\Microsoft\Windows\CurrentVersion\Uninstall\PrismLauncher' 'UninstallString' "`"$gone\uninstall.exe`""
Write-HiveValue $box 'Software\Microsoft\Windows\CurrentVersion\Uninstall\PrismLauncherReal' 'DisplayName' 'Prism Launcher'
Same (Run $box '--uninstall', '--quiet') 9 'nothing is installed'
Read-Hive $box {
    param($root)
    Check (-not (HasKey $root 'Software\Microsoft\Windows\CurrentVersion\Uninstall\PortalLauncher')) 'the entry whose program is gone is removed'
    Check (-not (HasKey $root 'Software\Microsoft\Windows\CurrentVersion\Uninstall\PrismLauncher')) 'and the old one under the PrismLauncher key'
    Check (HasKey $root 'Software\Microsoft\Windows\CurrentVersion\Uninstall\PrismLauncherReal') 'other entries stay'
}

Section 'opening Portal, and knowing it opened'
$box = New-Box 'open'
$dir = Join-Path $box 'LocalAppData\Programs\PortalLauncher'
Same (Run $box '--quiet' -environment $withSource) 0 'installed'
$r = Watch-Open $box $dir 'open'
Same $r.state 'open' 'Portal 2.1.2 and later: open once startup.txt says so'
if (([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    # Run as administrator, Portal never inherits that: the desktop shell starts it, with the shell's own token.
    Same $r.parent 'explorer.exe' 'run as administrator, Portal is started by the desktop shell'
} else {
    Same $r.parent 'portal-open-watch.exe' 'Portal is started directly'
}
$r = Watch-Open $box $dir 'window'
Same $r.state 'open' 'an older Portal, with no startup.txt: open once its window is up'
$r = Watch-Open $box $dir 'opening'
Same $r.state 'open' 'the small PortalOpening window first'
Check ($r.ms -ge 1400) "is not taken for Portal's own ($($r.ms) ms)"
$r = Watch-Open $box $dir 'stuck'
Same "$($r.state) while $($r.doing)" 'stuck while loading your instances' 'a start that got stuck says so, and what it was doing'
$r = Watch-Open $box $dir 'crash'
Same "$($r.state) $($r.code)" 'crashed C0000005' 'a crash while starting, with its code'
$r = Watch-Open $box $dir 'vanish'
Same $r.state 'crashed' 'one that closes without a word did not open'
$note = Join-Path $box 'LocalAppData\PortalLauncher\startup.txt'
[IO.File]::WriteAllText($note, "open`nloading your instances`n1`n00000000`n")
(Get-Item $note).LastWriteTimeUtc = (Get-Date).ToUniversalTime().AddHours(-1)
$r = Watch-Open $box $dir 'vanish'
Same $r.state 'crashed' 'a startup.txt from an earlier start is not taken for this one'
Same (Run $box '--uninstall', '--quiet') 0 'uninstalled'

Section 'one at a time'
$box = New-Box 'mutex'
# The same releases on a slow line (2 MB/s): the first run takes a couple of seconds.
$slow = @{ PORTAL_INSTALLER_RELEASES = (Start-Releases $source -Rate 2000000) }
$first = Run $box '--quiet' -environment $slow -NoWait
Start-Sleep -Milliseconds 700
$t = [Diagnostics.Stopwatch]::StartNew()
Same (Run $box '--quiet' -environment $withSource) 0 'a second quiet run waits for the first, then runs'
Check ($first.HasExited) 'the first had finished by then'
$first.WaitForExit()
Same $first.ExitCode 0 'the first one exits 0'

Section 'the installer puts a version in while PortalUpdate.exe waits to do the same'
$box = New-Box 'both'
$dir = Join-Path $box 'LocalAppData\Programs\PortalLauncher'
Same (Run $box '--quiet', '--version', '2.0.0' -environment $withSource) 0 '2.0.0 is installed'
$staging = Join-Path $dir '.portal-update\2.1.0'
Same (Run $null $dir, $address, '2.1.0' -program $Stage) 0 'the engine stages 2.1.0'
$fake = Start-Process -FilePath (Join-Path $dir 'portallauncher.exe') -ArgumentList '--exit-after', '10' -PassThru
$fake.WaitForExit()
$helper = Join-Path $box 'PortalUpdate.exe'
Copy-Item -LiteralPath (Join-Path $dir 'PortalUpdate.exe') $helper
# A slow line (200 KB/s): the installer takes a few seconds, all of them with its lock held.
$first = Run $box '--quiet', '--version', '2.1.0' -environment @{ PORTAL_INSTALLER_RELEASES = (Start-Releases $source -Rate 200000) } -NoWait
Start-Sleep -Milliseconds 700
Same (Run $box '--apply', $staging, '--pid', "$($fake.Id)" -program $helper) 0 'the update is in already: nothing to do, and no failure'
Check ($first.WaitForExit(60000)) 'the installer ended'
if ($first.HasExited) { Same $first.ExitCode 0 'and exits 0' } else { $first.Kill() }
Test-Files $dir $v2

if ($Window) {
    Section 'the window'
    $box = New-Box 'window'
    $p = Run $box @() -environment $withSource -NoWait
    $deadline = (Get-Date).AddSeconds(30)
    while ((Get-Log $box) -notmatch 'page shown' -and (Get-Date) -lt $deadline -and -not $p.HasExited) { Start-Sleep -Milliseconds 100 }
    $log = Get-Log $box
    Check ($log -match 'backdrop painted (\d+) ms') 'the backdrop was painted'
    if ($Matches) { $script:results.Add("backdrop painted $($Matches[1]) ms after start"); Check ([int]$Matches[1] -lt 300) "under 300 ms ($($Matches[1]) ms)" }
    Check ($log -match 'page shown (\d+) ms') 'the page was shown'
    if ($log -match 'page shown (\d+) ms') { $script:results.Add("page shown $($Matches[1]) ms after start") }
    Start-Sleep -Seconds 2
    $p.Refresh()
    $script:results.Add(('installer process: {0:N1} MB private, {1:N1} MB working set' -f ($p.PrivateMemorySize64 / 1MB), ($p.WorkingSet64 / 1MB)))
    $helpers = Get-CimInstance Win32_Process -Filter "Name = 'msedgewebview2.exe'" | Where-Object { $_.CommandLine -like "*PortalLauncherInstaller.$($p.Id).webview*" }
    $private = ($helpers | ForEach-Object { (Get-Process -Id $_.ProcessId -ErrorAction SilentlyContinue).PrivateMemorySize64 } | Measure-Object -Sum).Sum
    $script:results.Add(('web view: {0} processes, {1:N1} MB private' -f @($helpers).Count, ($private / 1MB)))
    $w = [TestWindow]::FindWindowW('PortalLauncherInstaller.Window', [NullString]::Value)
    $size = [TestWindow]::ClientDips($w)
    Same "$($size[0])x$($size[1])" '800x520' 'the page gets 800 x 520'
    Check (([TestWindow]::GetWindowLongW($w, -16) -band 0x00040000) -ne 0) 'and the window can be resized'
    $null = [TestWindow]::SetWindowPos($w, [IntPtr]::Zero, 0, 0, 200, 200, 0x0016)   # SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE
    $size = [TestWindow]::ClientDips($w)
    Same "$($size[0])x$($size[1])" '640x440' 'down to 640 x 440'
    $second = Run $box @() -environment $withSource
    Same $second 0 'a second start hands over to the first and exits 0'
    Check (-not $p.HasExited) 'the first stays open'
    $null = $p.CloseMainWindow()
    Check ($p.WaitForExit(10000)) 'it closes when asked'
    $webview = Get-ChildItem (Join-Path $box 'Temp') -Directory -Filter 'PortalLauncherInstaller.*.webview' -ErrorAction SilentlyContinue
    Check (@($webview).Count -eq 0) 'the web view''s data folder is cleaned up'
}

if ($Interop) {
    if ($env:GITHUB_ACTIONS -ne 'true') { throw '-Interop installs into the real HKCU: CI runners only.' }
    . (Join-Path $PSScriptRoot 'interop.ps1')
}

# =================================================================================================

if ($env:GITHUB_STEP_SUMMARY) {
    $lines = @('### Installer tests', '')
    $lines += if ($failures.Count) { "**$($failures.Count) failed**" } else { 'All passed.' }
    $lines += $failures | ForEach-Object { "- $_" }
    if ($results.Count) { $lines += ''; $lines += $results | ForEach-Object { "- $_" } }
    Add-Content $env:GITHUB_STEP_SUMMARY ($lines -join "`n")
}
Stop-Servers
foreach ($r in $results) { Write-Host "  $r" -ForegroundColor Green }
if ($failures.Count) {
    Write-Host "`n$($failures.Count) failed:" -ForegroundColor Red
    $failures | ForEach-Object { Write-Host "  $_" -ForegroundColor Red }
    exit 1
}
Write-Host "`nall passed" -ForegroundColor Green
