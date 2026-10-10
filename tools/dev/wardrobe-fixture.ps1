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
#   -CapeCount N  an account with N capes: the three drawn ones recolored over and over, one of them
#              drawn at twice the size and one with two frames stacked, the way an animated cape is stored
#
# The pictures come from the UI lab's art folder; -Art points somewhere else.
param(
    [Parameter(Mandatory = $true)][string]$Fixture,
    [string]$Art = 'C:\Users\tinsl\OneDrive\Documents\PrisimUPDATE\ui-lab\art',
    [int]$Extra = 0,
    [switch]$NoSkins,
    [switch]$NoCapes,
    [int]$CapeCount = 3,
    # One more cape, "busy": a picture laid over the whole sheet with no regard for where a cape or its
    # wings go, the way some custom capes are made.
    [switch]$BusyCape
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
    if ($CapeCount -ge 1 -and $CapeCount -lt 3) { $capes = @($capes[0..($CapeCount - 1)]) }
    if ($CapeCount -gt 3) {
        Add-Type -AssemblyName System.Drawing
        $names = @('Migrator', 'Vanilla', 'Cherry Blossom', '15th Anniversary', 'Purple Heart', 'Follower', 'MCC 15th Year', 'Minecraft Experience',
            'Mojang Office', 'Home', 'Menace', 'Yearn', 'Common', 'Pan', 'Founder', 'Copper', 'Zombie Horse', 'Snail', 'Frog', 'Mooshroom', 'Birthday',
            'Translator', 'Scrolls Champion', 'Cobalt', 'Mojira Moderator', 'MapMaker', 'Turtle', 'Realms MapMaker', 'Millionth Customer', 'Prismarine',
            'Spade', 'Bacon', 'dB', 'Snowman', 'Valentine', 'Oxeye', 'Field Day', 'Sniffer', 'Lantern', 'Harvest', 'Night Owl', 'Cartographer',
            'A cape with a very long name indeed', 'Glacier', 'Meadow', 'Kiln', 'Tidewater', 'Ashfall')
        $sources = @('vortex', 'ember', 'tide')
        function Tint([string]$path, [single]$turn, [int]$scale, [int]$frames) {
            $src = New-Object Drawing.Bitmap $path
            $out = New-Object Drawing.Bitmap ($src.Width * $scale), ($src.Height * $scale * $frames)
            for ($f = 0; $f -lt $frames; $f++) {
                for ($y = 0; $y -lt $src.Height; $y++) {
                    for ($x = 0; $x -lt $src.Width; $x++) {
                        $c = $src.GetPixel($x, $y)
                        if ($c.A -eq 0) { continue }
                        # turn the hue: a cheap way to get a cape that looks like another one
                        $h = ($c.GetHue() + $turn + 40 * $f) % 360; $s = $c.GetSaturation(); $l = $c.GetBrightness()
                        $q = if ($l -lt 0.5) { $l * (1 + $s) } else { $l + $s - $l * $s }; $p = 2 * $l - $q
                        $rgb = foreach ($t in @(($h / 360 + 1 / 3), ($h / 360), ($h / 360 - 1 / 3))) {
                            $t = ($t + 1) % 1
                            $v = if ($t -lt 1 / 6) { $p + ($q - $p) * 6 * $t } elseif ($t -lt 0.5) { $q } elseif ($t -lt 2 / 3) { $p + ($q - $p) * (2 / 3 - $t) * 6 } else { $p }
                            [int][Math]::Round(255 * [Math]::Max(0, [Math]::Min(1, $v)))
                        }
                        $n = [Drawing.Color]::FromArgb($c.A, $rgb[0], $rgb[1], $rgb[2])
                        for ($dy = 0; $dy -lt $scale; $dy++) { for ($dx = 0; $dx -lt $scale; $dx++) { $out.SetPixel($x * $scale + $dx, ($f * $src.Height + $y) * $scale + $dy, $n) } }
                    }
                }
            }
            $ms = New-Object IO.MemoryStream
            $out.Save($ms, [Drawing.Imaging.ImageFormat]::Png); $src.Dispose(); $out.Dispose()
            [Convert]::ToBase64String($ms.ToArray())
        }
        for ($i = 3; $i -lt $CapeCount; $i++) {
            $scale = if ($i -eq 5) { 2 } else { 1 }
            $frames = if ($i -eq 7) { 2 } else { 1 }
            $capes += [ordered]@{
                id    = 'many-{0}' -f $i
                url   = 'https://textures.minecraft.net/texture/fixturecape-many-{0}' -f $i
                alias = $names[($i - 3) % $names.Count] + $(if ($i - 3 -ge $names.Count) { ' {0}' -f ($i - 2) } else { '' })
                data  = Tint (Join-Path $Art ('capes\' + $sources[$i % 3] + '.png')) (23 * $i) $scale $frames
            }
        }
    }
    if ($BusyCape) {
        Add-Type -AssemblyName System.Drawing
        $sheet = New-Object Drawing.Bitmap 64, 32
        $dice = New-Object Random 7
        for ($y = 0; $y -lt 32; $y++) {
            for ($x = 0; $x -lt 64; $x++) {
                $v = $dice.Next(-14, 15)
                $c = if (($y % 16) -lt 3 + ($x * 7 % 3)) { [Drawing.Color]::FromArgb(255, 70 + $v, 150 + $v, 50 + $v) }
                     elseif ($dice.Next(0, 14) -eq 0) { [Drawing.Color]::FromArgb(255, 130 + $v, 130 + $v, 130 + $v) }
                     else { [Drawing.Color]::FromArgb(255, 120 + $v, 84 + $v, 56 + $v) }
                $sheet.SetPixel($x, $y, $c)
            }
        }
        $ms = New-Object IO.MemoryStream
        $sheet.Save($ms, [Drawing.Imaging.ImageFormat]::Png); $sheet.Dispose()
        $capes += [ordered]@{ id = 'busy'; url = 'https://textures.minecraft.net/texture/fixturecape-busy'; alias = 'Grass block'; data = [Convert]::ToBase64String($ms.ToArray()) }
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
