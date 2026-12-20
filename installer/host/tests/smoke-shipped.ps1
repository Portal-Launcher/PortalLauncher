# SPDX-License-Identifier: GPL-3.0-only
# The exact bytes that ship, run as people run them: the published build of PortalLauncherInstaller.exe (no test
# hooks; in a run that may publish, Portal's own manifest keys) against the real GitHub. tests/run.ps1 tests the test
# builds; this is the one run of the file itself. web-installer.yml runs it as a standard user
# (as-standard-user.ps1 -Script smoke-shipped.ps1) on every run, again with Windows' revocation servers out of reach
# (revocation-offline.ps1), and once more in the publish job on the very file it uploads.
#
#   1. --help
#   2. a quiet install of 2.1.2, from before manifests (its zip, checked by the sha256 in portal-latest.txt)
#   3. an update to the newest signed release (portal-files.json and its .sig): the manifest, its signature, the
#      version it names, ranges and the delta, as the engine takes them; then every file is checked against the
#      manifest, and portal-install.json must name that version
#   4. a repair, after one of Portal's files is damaged: it must come back as it was
#   5. a quiet uninstall
#
# Until a signed release is out, step 3 is skipped with a word saying so; -RequireSigned makes there being none a
# failure (no run of web-installer.yml asks for it: the installer is published before the first signed release). A failed run is tried once more from the start (the real GitHub is not always
# there), unless -NoRetry. -LimitSeconds fails a try that takes longer.
#
# It installs Portal into C:\PortalShipSmoke and registers it in this user's HKCU, so it runs only on a CI runner.
param(
    [Parameter(Mandatory = $true)][string]$Exe,
    [Parameter(Mandatory = $true)][string]$Out,
    [string]$Version = '2.1.2',
    [switch]$RequireSigned,
    [switch]$NoRetry,
    [int]$LimitSeconds = 900
)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
if ($env:GITHUB_ACTIONS -ne 'true') { throw 'smoke-shipped.ps1 installs Portal for this user: CI runners only.' }
$Exe = (Resolve-Path $Exe).Path
$dir = 'C:\PortalShipSmoke\p'
$log = Join-Path $env:TEMP 'PortalLauncherInstaller.log'
$repo = 'Portal-Launcher/PortalLauncher'

# Each run of the installer is timed: the step's line says how long it took (with revocation servers out of reach,
# where the time goes is the question).
function Run([string[]]$argv) {
    $watch = [Diagnostics.Stopwatch]::StartNew()
    $p = Start-Process -FilePath $Exe -ArgumentList $argv -Wait -PassThru -WindowStyle Hidden
    $script:lastTook = [math]::Round($watch.Elapsed.TotalSeconds, 1)
    return $p.ExitCode
}

# The newest release that is not a draft or a pre-release and carries a signed manifest. This script's own question
# to the API takes the run's token when there is one (runners share addresses, and the limit without one is low);
# the installer asks without one, and falls back to the website's list and portal-latest.txt as it does for anyone.
function Get-SignedRelease {
    $headers = @{ Accept = 'application/vnd.github+json'; 'User-Agent' = 'portal-installer-smoke' }
    if ($env:GH_TOKEN) { $headers.Authorization = "Bearer $env:GH_TOKEN" }
    $list = Invoke-RestMethod "https://api.github.com/repos/$repo/releases?per_page=40" -Headers $headers
    $signed = foreach ($r in $list) {
        $names = @($r.assets | ForEach-Object name)
        $tag = $r.tag_name -replace '^v', ''
        if (-not $r.draft -and -not $r.prerelease -and $names -contains 'portal-files.json' -and $names -contains 'portal-files.json.sig' -and
            $tag -match '^\d+\.\d+\.\d+$') {
            [pscustomobject]@{ Version = $tag; Order = [version]$tag; Manifest = ($r.assets | Where-Object name -EQ 'portal-files.json').browser_download_url }
        }
    }
    return $signed | Sort-Object Order -Descending | Select-Object -First 1
}

function Test-Manifest([string]$manifestUrl) {
    $manifest = Invoke-RestMethod $manifestUrl -Headers @{ 'User-Agent' = 'portal-installer-smoke' }
    $bad = 0
    foreach ($f in $manifest.files) {
        $path = Join-Path $dir ($f.path -replace '/', '\')
        if (-not (Test-Path -LiteralPath $path)) { $bad++; Write-Host "    missing: $($f.path)"; continue }
        $sha = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
        if ($sha -ne "$($f.sha256)".ToLowerInvariant()) { $bad++; Write-Host "    not as the manifest says: $($f.path)" }
    }
    return [pscustomobject]@{ Bad = $bad; Count = @($manifest.files).Count; Files = @($manifest.files) }
}

function Expect([string]$what, [int]$got, [int]$want) {
    if ($got -eq $want) { Write-Host "  ok   $what ($($script:lastTook) s)" -ForegroundColor Green; return }
    Write-Host "  FAIL $what (exit $got, expected $want, after $($script:lastTook) s)" -ForegroundColor Red
    $script:failures++
}
function Check([bool]$ok, [string]$what) {
    if ($ok) { Write-Host "  ok   $what" -ForegroundColor Green } else { Write-Host "  FAIL $what" -ForegroundColor Red; $script:failures++ }
}
function Says([string]$want) {
    $record = Join-Path $dir 'portal-install.json'
    $said = if (Test-Path -LiteralPath $record) { (Get-Content -Raw -LiteralPath $record | ConvertFrom-Json).version } else { '(none)' }
    Check ($said -eq $want) "portal-install.json says $want (it says $said)"
}

function Invoke-Smoke {
    $script:failures = 0
    $started = Get-Date
    # A try before this one may have left Portal in place.
    if (Test-Path -LiteralPath $dir) {
        $null = Run '--quiet', '--uninstall', '--dir', "`"$dir`""
        Remove-Item -Recurse -Force -LiteralPath $dir -ErrorAction SilentlyContinue
    }

    Expect '--help' (Run '--quiet', '--help') 0
    Expect "a quiet install of $Version from GitHub" (Run '--quiet', '--version', $Version, '--dir', "`"$dir`"") 0
    Says $Version

    $signed = $null
    $files = $null
    try { $signed = Get-SignedRelease } catch { Check $false "GitHub's list of releases, for a signed one: $_" }
    if (-not $signed) {
        if ($RequireSigned) { Check $false 'a signed release to update to: publishing needs one, and there is none yet' }
        else { Write-Host '  --   no signed release yet: the update to one is skipped until there is' -ForegroundColor Yellow }
    } elseif ([version]$signed.Version -le [version]$Version) {
        Check $false "the newest signed release ($($signed.Version)) is newer than $Version"
    } else {
        Expect "an update to $($signed.Version), the newest signed release" (Run '--quiet', '--version', $signed.Version, '--dir', "`"$dir`"") 0
        Says $signed.Version
        $m = Test-Manifest $signed.Manifest
        Check ($m.Bad -eq 0 -and $m.Count -gt 0) "all $($m.Count) files are as its manifest says"
        $files = $m.Files
    }

    # A repair of a damaged file: a small one at the top that the manifest names when there is one, else the launcher.
    $victim = Join-Path $dir 'portallauncher.exe'
    if ($files) {
        $pick = @($files | Where-Object { $_.path -notmatch '/' -and $_.path -match '\.dll$' } | Sort-Object { [long]$_.size } | Select-Object -First 1)
        if ($pick.Count) { $victim = Join-Path $dir $pick[0].path }
    }
    $before = if (Test-Path -LiteralPath $victim) { (Get-FileHash -LiteralPath $victim -Algorithm SHA256).Hash } else { '' }
    if ($before) { [IO.File]::WriteAllBytes($victim, [byte[]](1, 2, 3)) }
    Expect "a quiet repair, after $(Split-Path -Leaf $victim) was damaged" (Run '--quiet', '--repair', '--dir', "`"$dir`"") 0
    $after = if (Test-Path -LiteralPath $victim) { (Get-FileHash -LiteralPath $victim -Algorithm SHA256).Hash } else { '' }
    Check ($before -and $after -eq $before) 'and it is whole again'
    if ($files) {
        $m = Test-Manifest $signed.Manifest
        Check ($m.Bad -eq 0) 'every file is as the manifest says after the repair'
    }

    Expect 'a quiet uninstall' (Run '--quiet', '--uninstall', '--dir', "`"$dir`"") 0
    Check (-not (Test-Path -LiteralPath (Join-Path $dir 'portallauncher.exe'))) 'Portal is gone'

    $took = [int]((Get-Date) - $started).TotalSeconds
    Check ($took -le $LimitSeconds) "it took $took s (at most $LimitSeconds)"
    return $script:failures
}

Write-Host "smoke test of $Exe ($((Get-FileHash $Exe -Algorithm SHA256).Hash))"
$failed = Invoke-Smoke
if ($failed -and -not $NoRetry) {
    Write-Host "$failed failed; the real GitHub is not always there, so once more from the start" -ForegroundColor Yellow
    $failed = Invoke-Smoke
}

New-Item -ItemType Directory -Force $Out | Out-Null
if (Test-Path $log) { Copy-Item $log (Join-Path $Out 'PortalLauncherInstaller.log') -Force }
if ($failed) {
    if (Test-Path $log) { Get-Content $log | Select-Object -Last 80 | ForEach-Object { Write-Host "    $_" } }
    Write-Host "$failed failed" -ForegroundColor Red
    exit 1
}
Write-Host 'the shipped installer installs, updates, repairs and removes Portal' -ForegroundColor Green
exit 0
