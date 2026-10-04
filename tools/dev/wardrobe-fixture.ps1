# SPDX-License-Identifier: GPL-3.0-only
# Dresses a fixture made by make-fixture.ps1 for the wardrobe page: gives its
# made-up account a drawn skin and three capes (pictures only, no tokens, nothing
# that talks to Minecraft), and puts a few skins in its skins folder, two of them
# with slim arms and two with capes, so every state of the page has something real.
#
#   tools\dev\wardrobe-fixture.ps1 -Fixture C:\temp\fixture
#
#   -Extra N   N more skins, copies of the first ones under other names, for a long list
#   -NoSkins   no skins at all, not even one on the account (the page's "no skins yet" state)
#   -NoCapes   an account that owns no capes
#
# The pictures come from the UI lab's art folder; -Art points somewhere else.
param(
    [Parameter(Mandatory = $true)][string]$Fixture,
    [string]$Art = 'C:\Users\tinsl\OneDrive\Documents\PrisimUPDATE\ui-lab\art',
    [int]$Extra = 0,
    [switch]$NoSkins,
    [switch]$NoCapes
)

$ErrorActionPreference = 'Stop'
$utf8 = New-Object Text.UTF8Encoding $false
$Fixture = [IO.Path]::GetFullPath($Fixture).TrimEnd('\')
if (-not (Test-Path (Join-Path $Fixture '.portal-fixture'))) {
    throw "$Fixture was not made by make-fixture.ps1. Refusing to touch it."
}

function Get-Base64([string]$path) {
    [Convert]::ToBase64String([IO.File]::ReadAllBytes($path))
}

# The account: its skin and capes are kept in accounts.json with their pictures inside, as the launcher saves them.
$accountsPath = Join-Path $Fixture 'accounts.json'
$accounts = Get-Content $accountsPath -Raw | ConvertFrom-Json
$profile = $accounts.accounts[0].profile
# An account without a skin of its own has nothing the skins list could bring in, so the wardrobe is really empty.
if (-not $NoSkins) {
    $profile.skin = [ordered]@{
        id      = 'fixture'
        url     = 'https://textures.minecraft.net/texture/fixture0001'
        variant = 'CLASSIC'
        data    = Get-Base64 (Join-Path $Art 'skins\account.png')
    }
}
$capes = @()
if (-not $NoCapes) {
    foreach ($cape in @(@('vortex', 'Vortex'), @('ember', 'Ember'), @('tide', 'Tide'))) {
        $capes += [ordered]@{
            id    = $cape[0]
            url   = 'https://textures.minecraft.net/texture/fixturecape-' + $cape[0]
            alias = $cape[1]
            data  = Get-Base64 (Join-Path $Art ('capes\' + $cape[0] + '.png'))
        }
    }
    $profile | Add-Member -NotePropertyName cape -NotePropertyValue 'vortex' -Force
}
$profile.capes = $capes
[IO.File]::WriteAllText($accountsPath, (($accounts | ConvertTo-Json -Depth 10) + "`n"), $utf8)

# The skins folder: what the skins page keeps. Names are the file names; the index says arm style and cape.
$skinsDir = Join-Path $Fixture 'skins'
if (Test-Path $skinsDir) { Remove-Item $skinsDir -Recurse -Force }
New-Item -ItemType Directory -Force $skinsDir | Out-Null
if ($NoSkins) { "Fixture dressed with no skins ($Fixture)"; return }

# name, picture, slim, cape, days since it was added
$rows = @(
    @('Ember knight', 'ember-knight.png', $false, 'ember', 9),
    @('Pixel fox', 'pixel-fox.png', $true, '', 20),
    @('Moss ranger', 'moss-ranger.png', $true, '', 44),
    @('Copper diver', 'copper-diver.png', $false, 'tide', 61),
    @('Night baker', 'night-baker.png', $false, '', 130),
    @('Old timer', 'old-timer.png', $false, '', 2100)
)
$entries = @()
$made = 0
for ($i = 0; $i -lt ($rows.Count + $Extra); $i++) {
    $row = $rows[$i % $rows.Count]
    $name = if ($i -lt $rows.Count) { $row[0] } else { '{0} {1}' -f $row[0], ($i + 2) }
    $file = Join-Path $skinsDir ($name + '.png')
    Copy-Item (Join-Path $Art ('skins\' + $row[1])) $file
    $when = (Get-Date).AddDays(-($row[4] + $i))
    (Get-Item $file).CreationTime = $when
    (Get-Item $file).LastWriteTime = $when
    $entries += [ordered]@{ name = $name; capeId = $row[3]; url = ''; model = $(if ($row[2]) { 'SLIM' } else { 'CLASSIC' }) }
    $made++
}
[IO.File]::WriteAllText((Join-Path $skinsDir 'index.json'), ((@{ skins = $entries } | ConvertTo-Json -Depth 6) + "`n"), $utf8)
"Fixture dressed: $made skins, $($capes.Count) capes ($Fixture)"
