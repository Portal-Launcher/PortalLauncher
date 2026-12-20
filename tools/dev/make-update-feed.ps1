# SPDX-License-Identifier: GPL-3.0-only
# A made-up release feed for Portal's own updates, for a lab run (tools\dev\LAB.md). A lab build
# reads it through the stand-in engine (launcher\updater\standin) when PORTAL_UPDATE_FEED names
# the folder; nothing is fetched from the internet and nothing is ever installed.
#
#   tools\dev\make-update-feed.ps1 -Out C:\temp\feed
#   tools\dev\make-update-feed.ps1 -Out C:\temp\feed-broken -Broken     a fetch that fails its check
#
# Then, for the run:
#   $env:PORTAL_UPDATE_FEED = 'C:\temp\feed'
#   $env:PORTAL_UPDATE_RUNNING = '2.1.0'          the version the lab build says it is
#   $env:PORTAL_UPDATE_FEED_SPEED = '2000000'     bytes a second, slow enough to catch a fetch
#   $env:PORTAL_UPDATE_KEY = 'Software\PortalLauncher\Lab\Update-walk'   Auto, Channel, Pinned
param(
    [Parameter(Mandatory = $true)][string]$Out,
    [string]$Next = '2.2.1',
    [string]$Beta = '2.3.0-beta1',
    [int]$SizeMB = 24,
    [switch]$Broken
)

$ErrorActionPreference = 'Stop'
$Out = [IO.Path]::GetFullPath($Out)
if ((Test-Path $Out) -and (Get-ChildItem $Out -Force | Select-Object -First 1) -and -not (Test-Path (Join-Path $Out 'releases.json'))) {
    throw "$Out is not empty and is not a feed. Choose another folder."
}
if (Test-Path $Out) { Remove-Item $Out -Recurse -Force }
New-Item -ItemType Directory -Force $Out | Out-Null
$utf8 = New-Object Text.UTF8Encoding $false

function Write-Release([string]$version, [int]$megabytes, [bool]$break) {
    $dir = Join-Path $Out $version
    $files = Join-Path $dir 'files'
    New-Item -ItemType Directory -Force $files, (Join-Path $files 'lib') | Out-Null
    # The same bytes each time for the same version, so a fetch cut off half way can go on.
    $seed = [BitConverter]::ToInt32([Security.Cryptography.SHA256]::Create().ComputeHash($utf8.GetBytes($version)), 0)
    $random = New-Object Random $seed
    $parts = @(
        @{ path = 'portallauncher.exe'; share = 0.5 },
        @{ path = 'lib/portal-core.dll'; share = 0.35 },
        @{ path = 'lib/portal-art.pak'; share = 0.15 }
    )
    $list = @()
    foreach ($part in $parts) {
        $size = [int]($megabytes * 1MB * $part.share)
        $bytes = New-Object byte[] $size
        $random.NextBytes($bytes)
        $file = Join-Path $files ($part.path -replace '/', '\')
        [IO.File]::WriteAllBytes($file, $bytes)
        $sha = (Get-FileHash $file -Algorithm SHA256).Hash.ToLower()
        if ($break -and $part.path -eq 'lib/portal-core.dll') { $sha = ('0' * 64) }
        $list += [ordered]@{ path = $part.path; size = $size; sha256 = $sha }
    }
    $manifest = [ordered]@{ version = $version; files = $list } | ConvertTo-Json -Depth 4
    [IO.File]::WriteAllText((Join-Path $dir 'portal-files.json'), $manifest, $utf8)
}

Write-Release $Next $SizeMB $Broken.IsPresent
Write-Release $Beta ([Math]::Max(4, [int]($SizeMB / 2))) $false

$notes = @"
## Portal $Next

Friends' worlds open twice as fast, the library remembers where you scrolled, and controllers can reach every setting.

### Fixed
- A pack update no longer stops half way when the PC sleeps.
"@
$betaNotes = @"
A first look at shared packs that follow a friend's changes as they make them.
"@
$releases = @(
    [ordered]@{ version = $Beta; published = '2026-12-17T10:00:00Z'; notes = $betaNotes; prerelease = $true },
    [ordered]@{ version = $Next; published = '2026-12-15T10:00:00Z'; notes = $notes; prerelease = $false },
    [ordered]@{ version = '2.1.0'; published = '2026-11-20T10:00:00Z'; notes = 'The version the lab says it runs.'; prerelease = $false }
) | ConvertTo-Json -Depth 4
[IO.File]::WriteAllText((Join-Path $Out 'releases.json'), $releases, $utf8)
"A feed with $Next ($SizeMB MB$(if ($Broken) { ', one file fails its check' })) and $Beta is in $Out"
