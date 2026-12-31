# Installs a Setup build on a clean machine and tries every way Portal could fail to open: it must open or say why.
$ErrorActionPreference = 'Continue'
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
Add-Type @"
using System; using System.Runtime.InteropServices;
public static class Nt { [DllImport("ntdll.dll")] public static extern int NtSuspendProcess(IntPtr h);
  [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
  public delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc f, IntPtr l);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern int GetClassNameW(IntPtr h, System.Text.StringBuilder s, int n);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern int GetDlgItemTextW(IntPtr h, int id, System.Text.StringBuilder s, int n);
  // The message boxes of one process, found without asking any window anything (a frozen window would hold that up).
  public static System.Collections.Generic.List<IntPtr> Boxes(uint of) {
    var found = new System.Collections.Generic.List<IntPtr>();
    EnumWindows((h, l) => { uint pid; GetWindowThreadProcessId(h, out pid); var c = new System.Text.StringBuilder(64); GetClassNameW(h, c, 64);
      if (pid == of && IsWindowVisible(h) && c.ToString() == "#32770") found.Add(h); return true; }, IntPtr.Zero);
    return found;
  }
  public static bool Opening() {
    bool seen = false;
    EnumWindows((h, l) => { var c = new System.Text.StringBuilder(64); GetClassNameW(h, c, 64);
      if (IsWindowVisible(h) && c.ToString() == "PortalOpening") { seen = true; return false; } return true; }, IntPtr.Zero);
    return seen;
  }
  public static string BoxText(IntPtr h) { var s = new System.Text.StringBuilder(1024); GetDlgItemTextW(h, 0xFFFF, s, 1024); return s.ToString(); } }
"@
$base = $env:BASELINE -eq '1'
$results = [ordered]@{}
$exe = "$env:LOCALAPPDATA\Programs\PortalLauncher\portallauncher.exe"
$A = [Windows.Automation.AutomationElement]

function Portals { @(Get-Process portallauncher -ErrorAction SilentlyContinue) }
function Stop-Portals { Portals | Stop-Process -Force -ErrorAction SilentlyContinue; Start-Sleep 2 }
function Top-Windows {
  $ids = Portals | ForEach-Object Id
  $A::RootElement.FindAll([Windows.Automation.TreeScope]::Children, [Windows.Automation.Condition]::TrueCondition) |
    Where-Object { $ids -contains $_.Current.ProcessId }
}
# Portal's own window (not one of the startup guard's message boxes)
function Wait-Window($seconds, $mustSay) {
  $deadline = (Get-Date).AddSeconds($seconds)
  while ((Get-Date) -lt $deadline) {
    foreach ($w in Top-Windows) {
      if ($w.Current.ClassName -ne '#32770' -and $w.Current.ClassName -ne 'PortalOpening' -and $w.Current.Name -match 'Portal Launcher' -and -not $w.Current.IsOffscreen -and $w.Current.BoundingRectangle.Width -gt 300) {
        if (-not $mustSay -or $w.Current.Name -match $mustSay) { Write-Host "  window: '$($w.Current.Name)'"; return $true }
      }
    }
    Start-Sleep -Milliseconds 500
  }
  $names = (Top-Windows | ForEach-Object { "$($_.Current.ClassName):'$($_.Current.Name)'" }) -join ', '
  Write-Host "  no window in $seconds s; processes: $((Portals | ForEach-Object Id) -join ',') top windows: $names"
  return $false
}
# One of the startup guard's message boxes, answered with the given button
function Answer-Box($seconds, $mustSay, $button) {
  $deadline = (Get-Date).AddSeconds($seconds)
  while ((Get-Date) -lt $deadline) {
    foreach ($w in Top-Windows) {
      if ($w.Current.ClassName -ne '#32770') { continue }
      $text = ($w.FindAll([Windows.Automation.TreeScope]::Descendants, [Windows.Automation.Condition]::TrueCondition) | ForEach-Object { $_.Current.Name }) -join ' | '
      if ($text -notmatch $mustSay) { continue }
      Write-Host "  asked: $($text.Substring(0, [Math]::Min(220, $text.Length)))"
      foreach ($name in @("&$button", $button)) {
        $b = $w.FindFirst([Windows.Automation.TreeScope]::Descendants, (New-Object Windows.Automation.PropertyCondition ($A::NameProperty), $name))
        if ($b) {
          # A button press the way the box itself takes it (WM_COMMAND with the button's id): an automated click on a box
          # that is not the active window can be dropped, which a person's click never is.
          $id = [int]$b.Current.AutomationId
          [Nt]::PostMessageW([IntPtr]$w.Current.NativeWindowHandle, 0x0111, [IntPtr]$id, [IntPtr]::Zero) | Out-Null
          Write-Host "  pressed $button ($id)"
          return $true
        }
      }
    }
    Start-Sleep -Milliseconds 500
  }
  Write-Host "  no box saying '$mustSay' in $seconds s"
  return $false
}
# safe mode: asked for on the command line, or chosen in the box a start after a crash shows (then the log says so)
function Safe-Running {
  if (Get-CimInstance Win32_Process -Filter "Name='portallauncher.exe'" | Where-Object { $_.CommandLine -match "--safe-mode" }) { return $true }
  Start-Sleep 3
  return [bool](Select-String -Path "$env:APPDATA\PortalLauncher\logs\PortalLauncher-0.log" -Pattern 'Safe mode:' -Quiet)
}
function State { if (Test-Path "$env:LOCALAPPDATA\PortalLauncher\startup.txt") { (Get-Content "$env:LOCALAPPDATA\PortalLauncher\startup.txt" -Raw).Trim() -replace "`r?`n", ' / ' } else { '(no note)' } }

# 1. install
$setup = Get-ChildItem setup -Recurse -Filter *.exe | Select-Object -First 1
$p = Start-Process $setup.FullName -ArgumentList '/S' -PassThru; $p.WaitForExit(600000) | Out-Null
$ver = (Get-Item $exe).VersionInfo.ProductVersion
Write-Host "installed $ver"
$crt = Get-ChildItem (Split-Path $exe) -Filter *.dll | Where-Object { $_.Name -match '^(msvcp140|vcruntime140)' }
Write-Host "runtime next to Portal: $(($crt | ForEach-Object { "$($_.Name) $($_.VersionInfo.FileVersion)" }) -join ', ')"
$results['runtime comes with it'] = [bool]($crt | Where-Object Name -eq 'msvcp140.dll')

# 2. a plain start opens
Write-Host "== plain start"
Start-Process $exe
$results['plain start opens'] = Wait-Window 120
Write-Host "  note: $(State)"
Stop-Portals

# 3. a lock file this user cannot open (what a start as administrator leaves behind)
Write-Host "== lock file nobody can open"
$locks = Get-ChildItem $env:TEMP -Filter 'pl*-lockfile'
Write-Host "  lock files: $(($locks | ForEach-Object Name) -join ', ')"
foreach ($l in $locks) { icacls $l.FullName /inheritance:r /deny "$($env:USERNAME):(F)" | Out-Null }
Start-Process $exe
$results['opens past a lock file it cannot open'] = Wait-Window 90
Stop-Portals
foreach ($l in $locks) { icacls $l.FullName /remove:d "$($env:USERNAME)" | Out-Null; icacls $l.FullName /grant "$($env:USERNAME):(F)" | Out-Null }

# 3b. what a user had: an older Portal's "update succeeded" marker copied into the data folder without its log
Write-Host "== update marker without its log"
Stop-Portals
$data = "$env:APPDATA\PortalLauncher"
New-Item -ItemType Directory -Force $data | Out-Null
Set-Content "$data\.prism_launcher_update.success" ''
Remove-Item "$data\logs\prism_launcher_update.log" -ErrorAction SilentlyContinue
Start-Process $exe
$results['opens past an update marker whose log is not there'] = (Wait-Window 90)
Write-Host "  marker left: $(Test-Path "$data\.prism_launcher_update.success")"
Stop-Portals
Remove-Item "$data\.prism_launcher_update.success" -ErrorAction SilentlyContinue

# 4. a start that hangs before its window: asked, and safe mode opens
Write-Host "== start that hangs"
$env:PORTAL_TEST_STALL_START = '300'
Start-Process $exe
# within a few seconds the click is answered: a window says Portal is opening, and what it is doing
$shown = $false
for ($i = 0; $i -lt 20 -and -not $shown; $i++) { Start-Sleep -Milliseconds 500; $shown = [Nt]::Opening() }
Write-Host "  opening window shown: $shown"
$results['a slow start shows at once that it is opening'] = $shown
$asked = Answer-Box 60 'longer than usual' 'No'
$results['a stuck start asks, and safe mode opens'] = $asked -and (Wait-Window 120) -and (Safe-Running)
Remove-Item Env:PORTAL_TEST_STALL_START
Stop-Portals

# 5. a start that crashes: the next start offers safe mode, which opens
foreach ($how in 'crash', 'abort', 'terminate') {
  Write-Host "== start that goes down ($how)"
  $env:PORTAL_TEST_CRASH_START = $how
  Start-Process $exe
  $asked = Answer-Box 60 'stopped while it was opening' 'Yes'
  $results["a $how while starting offers safe mode, which opens"] = $asked -and (Wait-Window 120) -and (Safe-Running)
  Remove-Item Env:PORTAL_TEST_CRASH_START
  Stop-Portals
}

# 6. the usual start after all that opens the usual way
Write-Host "== usual start again"
Start-Process $exe
$results['the next usual start opens normally'] = Wait-Window 120
Write-Host "  note: $(State)"

# 7. a Portal that hangs with its window up: a second start says so and can end it
Write-Host "== a Portal that hangs"
$hung = Portals | Select-Object -First 1
if ($hung) {
  $st = [Nt]::NtSuspendProcess($hung.Handle)
  Write-Host "  froze $($hung.Id): status $st"
  $second = Start-Process $exe -PassThru -RedirectStandardError "$env:TEMP\second-err.txt"
  Start-Sleep 12
  Write-Host "  second start $($second.Id): exited $($second.HasExited) $(if ($second.HasExited) { $second.ExitCode }); said: $(Get-Content "$env:TEMP\second-err.txt" -Raw -ErrorAction SilentlyContinue)"
  Write-Host "  windows now: $((Top-Windows | ForEach-Object { "$($_.Current.ProcessId) $($_.Current.ClassName):'$($_.Current.Name)'" }) -join ', ')"
  # Windows' own automation waits on every window, the frozen one too: the box is found and pressed with plain calls.
  $asked = $false
  for ($i = 0; $i -lt 60 -and -not $asked; $i++) {
    foreach ($box in [Nt]::Boxes([uint32]$second.Id)) {
      $said = [Nt]::BoxText($box)
      Write-Host "  asked: $said"
      if ($said -match 'not answering') { [Nt]::PostMessageW($box, 0x0111, [IntPtr]6, [IntPtr]::Zero) | Out-Null; Write-Host "  pressed Yes (6)"; $asked = $true }
    }
    if (-not $asked) { Start-Sleep 1 }
  }
  Start-Sleep 3
  $results['a hung Portal is offered to be ended, and a new one opens'] = $asked -and -not (Get-Process -Id $hung.Id -ErrorAction SilentlyContinue) -and (Wait-Window 120)
} else { $results['a hung Portal is offered to be ended, and a new one opens'] = $false }
Stop-Portals

Write-Host ""
$results.GetEnumerator() | ForEach-Object { "{0,-6} {1}" -f $(if ($_.Value) { 'PASS' } else { 'FAIL' }), $_.Key }
if ($base) {
  # 2.1.1: the lock file case is what failed for a user, and must fail here too, or this check does not see it
  if ($results['opens past a lock file it cannot open']) { Write-Host "::error::2.1.1 opened past the lock file: this check does not reproduce the problem"; exit 1 }
  if ($results['opens past an update marker whose log is not there']) { Write-Host "::error::2.1.1 opened past the update marker: this check does not reproduce the problem"; exit 1 }
  Write-Host "2.1.1 fails the update marker case, as it did for the user"
  Write-Host "2.1.1 fails the lock file case, as it did for the user"
  exit 0
}
if ($results.Values -contains $false) { exit 1 }
