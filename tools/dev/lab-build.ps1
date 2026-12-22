# SPDX-License-Identifier: GPL-3.0-only
# Gets a lab build of a branch without a compiler on this PC: GitHub builds it with the
# scripted UI driver in (workflow "Build", input ui-driver), and this unpacks the portable
# copy where run-ui-script.ps1 looks for it. See tools\dev\LAB.md.
#
#   tools\dev\lab-build.ps1                     build the branch this tree is on, wait, unpack
#   tools\dev\lab-build.ps1 -Branch portal-next -To D:\lab\app
#   tools\dev\lab-build.ps1 -Run 50440455338    unpack a run that is already started or finished
#
# It waits for the Windows build only, about 10 to 15 minutes, and then ends the run: a lab
# build needs no Mac, no Linux and no tests. -KeepRun lets the rest of the run go on.
#
# The branch has to be pushed, and its build.yml has to have the ui-driver input.
# A lab build is never for a release: it has test stand-ins and private Qt parts in it.
# It signs in to GitHub with the sign-in git already has for this repository.
# Starting a second lab build of the same branch cancels the first one; an ordinary
# build of the branch is left alone.
param(
    [string]$Branch,
    [string]$To = (Join-Path $PSScriptRoot '..\..\_gate\lab\app'),
    [string]$Run,
    [switch]$KeepRun,
    [int]$WaitMinutes = 120
)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$To = [IO.Path]::GetFullPath($To)

$origin = (& git -C $repo remote get-url origin).Trim()
if ($origin -notmatch 'github\.com[:/]+([^/]+)/([^/]+?)(\.git)?$') { throw "origin is not on GitHub: $origin" }
$api = "https://api.github.com/repos/$($Matches[1])/$($Matches[2])"
$answer = "protocol=https`nhost=github.com`n`n" | & git credential fill 2>$null
$token = ($answer | Where-Object { $_ -like 'password=*' } | Select-Object -First 1) -replace '^password=', ''
if (-not $token) { throw 'git has no GitHub sign-in on this PC. Push once from here, then try again.' }
$headers = @{ Authorization = "Bearer $token"; Accept = 'application/vnd.github+json'; 'User-Agent' = 'lab-build' }

if (-not $Run) {
    if (-not $Branch) { $Branch = (& git -C $repo rev-parse --abbrev-ref HEAD).Trim() }
    & git -C $repo fetch -q origin $Branch
    $sha = (& git -C $repo rev-parse "origin/$Branch").Trim()
    $local = (& git -C $repo rev-parse HEAD).Trim()
    if ($Branch -eq (& git -C $repo rev-parse --abbrev-ref HEAD).Trim() -and $local -ne $sha) {
        "Note: this tree is at $($local.Substring(0, 9)) and origin/$Branch at $($sha.Substring(0, 9)). GitHub builds what was pushed."
    }
    $since = [DateTime]::UtcNow.AddSeconds(-30)
    $body = @{ ref = $Branch; inputs = @{ 'build-type' = 'Release'; 'ui-driver' = 'true'; 'keep-going' = 'true' } } | ConvertTo-Json
    try {
        Invoke-RestMethod -Method Post -Uri "$api/actions/workflows/build.yml/dispatches" -Headers $headers -Body $body -ContentType 'application/json' | Out-Null
    } catch {
        throw "GitHub did not start the build ($($_.Exception.Message)). Is $Branch pushed, and does its build.yml have the ui-driver input?"
    }
    "Started a lab build of $Branch at $($sha.Substring(0, 9))."
    for ($i = 0; $i -lt 20 -and -not $Run; $i++) {
        Start-Sleep -Seconds 6
        $runs = Invoke-RestMethod -Uri "$api/actions/runs?branch=$Branch&event=workflow_dispatch&per_page=5" -Headers $headers
        $mine = $runs.workflow_runs | Where-Object { $_.head_sha -eq $sha -and ([DateTime]$_.created_at).ToUniversalTime() -ge $since } | Select-Object -First 1
        if ($mine) { $Run = [string]$mine.id }
    }
    if (-not $Run) { throw 'The build was started but its run did not show up. Look under Actions on GitHub.' }
    "Run $Run. Waiting for it: the Windows build takes 10 to 15 minutes."
}

$deadline = [DateTime]::UtcNow.AddMinutes($WaitMinutes)
while ($true) {
    # A line that is gone for a moment is no reason to stop watching a build that goes on without it.
    try {
        $state = Invoke-RestMethod -Uri "$api/actions/runs/$Run" -Headers $headers
        $jobs = (Invoke-RestMethod -Uri "$api/actions/runs/$Run/jobs?per_page=100" -Headers $headers).jobs
    } catch {
        if ([DateTime]::UtcNow -gt $deadline) { throw }
        Start-Sleep -Seconds 30
        continue
    }
    # "Build (Windows-MSVC)", or "Windows / Build" once each platform is a workflow of its own.
    $build = $jobs | Where-Object { $_.name -match 'Windows' -and $_.name -notmatch 'Test' } | Select-Object -First 1
    if ($build -and $build.status -eq 'completed') { break }
    if ($state.status -eq 'completed') { break }
    if ([DateTime]::UtcNow -gt $deadline) { throw "Run $Run is still going after $WaitMinutes minutes. Unpack it later with -Run $Run." }
    Start-Sleep -Seconds 30
}
if (-not $build -or $build.conclusion -ne 'success') { throw "The Windows build of run $Run did not succeed ($($state.html_url))." }

$artifact = (Invoke-RestMethod -Uri "$api/actions/runs/$Run/artifacts?per_page=100" -Headers $headers).artifacts | Where-Object { $_.name -like '*Windows*-Portable-*' } | Select-Object -First 1
if (-not $artifact) { throw "Run $Run has no portable copy." }
# Only a folder this script made, or one that is not there yet, is replaced.
if ((Test-Path $To) -and (Get-ChildItem $To -Force | Select-Object -First 1) -and -not (Test-Path (Join-Path $To 'lab.txt'))) {
    throw "$To is not empty and was not made by lab-build.ps1. Choose another folder with -To."
}
$zip = "$To.zip"
New-Item -ItemType Directory -Force (Split-Path $To) | Out-Null
Invoke-WebRequest -Uri $artifact.archive_download_url -Headers $headers -OutFile $zip
if (Test-Path $To) { Remove-Item $To -Recurse -Force }
Add-Type -AssemblyName System.IO.Compression.FileSystem
[IO.Compression.ZipFile]::ExtractToDirectory($zip, $To)
Remove-Item $zip
if ($state.status -ne 'completed' -and -not $KeepRun) {
    try {
        Invoke-RestMethod -Method Post -Uri "$api/actions/runs/$Run/cancel" -Headers $headers | Out-Null
        'The rest of the run was stopped: a lab build needs only Windows.'
    } catch { "The rest of the run goes on ($($_.Exception.Message))." }
}
$sha = [string]$state.head_sha
[IO.File]::WriteAllText((Join-Path $To 'lab.txt'), "$($state.head_branch) $sha run $Run`n", (New-Object Text.UTF8Encoding $false))
"Lab build of $($state.head_branch) at $($sha.Substring(0, 9)) is in $To"
