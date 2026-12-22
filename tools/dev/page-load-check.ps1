# SPDX-License-Identifier: GPL-3.0-only
# What the window does with a page that cannot be loaded. In a copy of the interface the Statistics page is broken
# before the start: it has to be tried twice, then the window has to say so. While Portal runs the file is put
# right, "Try again" is pressed, and the page has to come. Last, nothing read from disk may have gone through Qt's
# cache of compiled pages, which is what broke pages for good when memory ran short (see Window::load).
#
#   powershell -File tools\dev\page-load-check.ps1 -Fixture C:\temp\fixture -Out C:\temp\page-load
#
# Takes about half a minute. The pictures "broken" and "back" are kept in -Out for a look.
param(
    [Parameter(Mandatory = $true)][string]$Fixture,
    [Parameter(Mandatory = $true)][string]$Out,
    [string]$Exe
)
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$Out = [IO.Path]::GetFullPath($Out)
New-Item -ItemType Directory -Force $Out | Out-Null

& (Join-Path $PSScriptRoot 'write-qmldir.ps1') | Out-Null
$qml = Join-Path $Out 'qml'
$cache = Join-Path $Out 'qmlcache'
foreach ($old in $qml, $cache) { if (Test-Path $old) { Remove-Item $old -Recurse -Force } }
Copy-Item (Join-Path $repo 'launcher\qml') $qml -Recurse
New-Item -ItemType Directory $cache | Out-Null
$page = Join-Path $qml 'Portal\stats\StatsPage.qml'
$good = Join-Path $repo 'launcher\qml\Portal\stats\StatsPage.qml'
[IO.File]::AppendAllText($page, "`n} broken on purpose`n")

$log = Join-Path $Out 'stderr.txt'
Remove-Item $log -ErrorAction SilentlyContinue
$steps = Join-Path $Out 'steps.json'
@'
[
  {"do": "resize", "w": 1300, "h": 850},
  {"do": "wait", "ms": 2000},
  {"do": "call", "cmd": "go", "page": "stats"},
  {"do": "until", "call": {"cmd": "where"}, "key": "broken", "ms": 15000, "name": "said"},
  {"do": "wait", "ms": 1500},
  {"do": "shot", "name": "broken", "now": true},
  {"do": "click", "object": "pageAgain"},
  {"do": "until", "call": {"cmd": "where"}, "key": "there", "ms": 15000, "name": "came"},
  {"do": "wait", "ms": 1000},
  {"do": "shot", "name": "back", "now": true}
]
'@ | Out-File $steps -Encoding ascii

# Puts the file right as soon as the window has given up on it.
$mend = Start-Job -ArgumentList $log, $good, $page {
    param($log, $good, $page)
    for ($i = 0; $i -lt 900; $i++) {
        if ((Test-Path $log) -and (Select-String -LiteralPath $log -Pattern 'could not be loaded again' -Quiet)) { Copy-Item $good $page -Force; return 'mended' }
        Start-Sleep -Milliseconds 100
    }
}
$before = $env:QML_DISK_CACHE_PATH
try {
    $env:QML_DISK_CACHE_PATH = $cache
    $run = @{ Fixture = $Fixture; Script = $steps; Out = $Out; FromSource = $true; QmlDir = $qml; Plain = $true; Lenient = $true; TimeoutSec = 90 }
    if ($Exe) { $run.Exe = $Exe }
    & (Join-Path $PSScriptRoot 'run-ui-script.ps1') @run | Out-Host
} finally {
    $env:QML_DISK_CACHE_PATH = $before
    Stop-Job $mend; $mended = Receive-Job $mend; Remove-Job $mend
}

$bad = 0
function Expect([bool]$ok, [string]$what) { if ($ok) { "  ok      $what" } else { "  FAILED  $what"; $script:bad++ } }
$results = Get-Content (Join-Path $Out 'results.json') -Raw | ConvertFrom-Json
$text = @(Get-Content $log)
$tries = @($text -match 'The page .*StatsPage.qml could not be loaded').Count
Expect (@($results.steps | Where-Object { $_.do -eq 'until' -and $_.name -eq 'said' -and $_.reached }).Count -eq 1) 'a page that cannot be loaded is said to be so'
Expect ($tries -eq 2) "it was tried twice before that (tried $tries times)"
Expect ($mended -eq 'mended') 'the file was put right while Portal ran'
Expect (@($results.steps | Where-Object { $_.do -eq 'until' -and $_.name -eq 'came' -and $_.reached }).Count -eq 1) 'after "Try again" the page is there'
$kept = @(Get-ChildItem $cache -Recurse -File).Count
Expect ($kept -eq 0) "nothing read from disk went through the cache of compiled pages ($kept files)"
if ($bad) { "page load: $bad of 5 failed"; exit 1 }
'page load: all 5 as they should be'
