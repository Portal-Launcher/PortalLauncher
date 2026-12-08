# SPDX-License-Identifier: GPL-3.0-only
# Gives a fixture made by make-fixture.ps1 (and dressed by wardrobe-fixture.ps1) a
# skin history the way a long-time player's would look: dozens of skins seen over
# months, some worn more than once, both arm styles, some with a cape, an old
# 64 by 32 one, and a tail of undated ones picked from other launchers with the
# long untidy names people give them. Also a second account with a short history
# of its own and an offline account, and a made-up %APPDATA% with an official
# launcher's saved skins for the "Look on this PC" scan.
#
#   tools\dev\skin-history-fixture.ps1 -Fixture C:\temp\fixture
#
#   -Count N   dated entries for the main account (default 48; 16 undated come on top)
#   -Empty     no history at all, the first-run state
param(
    [Parameter(Mandatory = $true)][string]$Fixture,
    [string]$Art = 'C:\Users\tinsl\OneDrive\Documents\PrisimUPDATE\ui-lab\art',
    [int]$Count = 48,
    [switch]$Empty
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$utf8 = New-Object Text.UTF8Encoding $false
$Fixture = [IO.Path]::GetFullPath($Fixture).TrimEnd('\')
if (-not (Test-Path (Join-Path $Fixture '.portal-fixture'))) {
    throw "$Fixture was not made by make-fixture.ps1. Refusing to touch it."
}

$bases = @('account', 'copper-diver', 'ember-knight', 'moss-ranger', 'night-baker', 'old-timer', 'pixel-fox')

# A skin of the art folder with its colours turned round the wheel, so every entry is its own picture.
function New-Skin([string]$base, [single]$turn, [int]$height = 64) {
    $src = New-Object Drawing.Bitmap (Join-Path $Art "skins\$base.png")
    # Some of the art is drawn in the old 64 by 32 layout already.
    $height = [Math]::Min($height, $src.Height)
    $out = New-Object Drawing.Bitmap 64, $height, ([Drawing.Imaging.PixelFormat]::Format32bppArgb)
    for ($y = 0; $y -lt $height; $y++) {
        for ($x = 0; $x -lt 64; $x++) {
            $c = $src.GetPixel($x, $y)
            if ($c.A -eq 0) { $out.SetPixel($x, $y, [Drawing.Color]::FromArgb(0, 0, 0, 0)); continue }
            $h = ($c.GetHue() + $turn) % 360; $s = $c.GetSaturation(); $l = $c.GetBrightness()
            $q = if ($l -lt 0.5) { $l * (1 + $s) } else { $l + $s - $l * $s }; $p = 2 * $l - $q
            $rgb = foreach ($t in @(($h / 360 + 1 / 3), ($h / 360), ($h / 360 - 1 / 3))) {
                $t = ($t + 1) % 1
                $v = if ($t -lt 1 / 6) { $p + ($q - $p) * 6 * $t } elseif ($t -lt 0.5) { $q } elseif ($t -lt 2 / 3) { $p + ($q - $p) * (2 / 3 - $t) * 6 } else { $p }
                [int][Math]::Round(255 * [Math]::Max(0, [Math]::Min(1, $v)))
            }
            $out.SetPixel($x, $y, [Drawing.Color]::FromArgb($c.A, $rgb[0], $rgb[1], $rgb[2]))
        }
    }
    $src.Dispose()
    return $out
}

# The launcher knows a picture by a digest of its pixels (32-bit ARGB rows, then the height).
function Get-Digest([Drawing.Bitmap]$bmp) {
    $rect = New-Object Drawing.Rectangle 0, 0, $bmp.Width, $bmp.Height
    $data = $bmp.LockBits($rect, [Drawing.Imaging.ImageLockMode]::ReadOnly, [Drawing.Imaging.PixelFormat]::Format32bppArgb)
    $bytes = New-Object byte[] ($data.Stride * $bmp.Height)
    [Runtime.InteropServices.Marshal]::Copy($data.Scan0, $bytes, 0, $bytes.Length)
    $bmp.UnlockBits($data)
    $all = $bytes + [Text.Encoding]::ASCII.GetBytes([string]$bmp.Height)
    $sha = [Security.Cryptography.SHA1]::Create()
    return (($sha.ComputeHash($all) | ForEach-Object { $_.ToString('x2') }) -join '')
}

function Save-Png([Drawing.Bitmap]$bmp, [string]$path) {
    New-Item -ItemType Directory -Force (Split-Path $path) | Out-Null
    $bmp.Save($path, [Drawing.Imaging.ImageFormat]::Png)
}

function ConvertTo-Ms([datetime]$when) { [double]([DateTimeOffset]$when).ToUnixTimeMilliseconds() }

# ---- accounts: the fixture's own, a second one, and an offline one
$accountsPath = Join-Path $Fixture 'accounts.json'
$accounts = Get-Content $accountsPath -Raw | ConvertFrom-Json
$mainId = $accounts.accounts[0].profile.id
$altId = '00000000000040008000000000000002'
if (@($accounts.accounts).Count -lt 2) {
    $alt = [ordered]@{
        type        = 'MSA'
        entitlement = [ordered]@{ ownsMinecraft = $true; canPlayMinecraft = $true }
        profile     = [ordered]@{ id = $altId; name = 'xX_Alt_Account_Xx'; skin = [ordered]@{ id = 'alt'; url = ''; variant = 'SLIM'; data = [Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $Art 'skins\pixel-fox.png'))) }; capes = @() }
    }
    $offline = [ordered]@{
        type    = 'Offline'
        ygg     = [ordered]@{ token = '0' }
        profile = [ordered]@{ id = '00000000000030008000000000000003'; name = 'LanPartyGuest'; capes = @() }
    }
    $accounts.accounts = @($accounts.accounts) + @($alt, $offline)
    [IO.File]::WriteAllText($accountsPath, (($accounts | ConvertTo-Json -Depth 10) + "`n"), $utf8)
}

$root = Join-Path $Fixture 'portal-skin-history'
if (Test-Path $root) { Remove-Item $root -Recurse -Force }

function Write-History([string]$profileId, $entries, [string]$wearing) {
    $folder = Join-Path $root (($profileId.ToLower() -replace '[^0-9a-f]', ''))
    $doc = [ordered]@{ version = 1; wearing = $wearing; entries = @($entries) }
    New-Item -ItemType Directory -Force $folder | Out-Null
    [IO.File]::WriteAllText((Join-Path $folder 'history.json'), ($doc | ConvertTo-Json -Depth 8 -Compress), $utf8)
    return $folder
}

$now = Get-Date
$capes = @('vortex', 'ember', 'tide')
$entries = @()
$mainFolder = Join-Path $root (($mainId.ToLower() -replace '[^0-9a-f]', ''))
$seen = @{}

# Dated: what Portal saw, newest first, a few days apart, some worn more than once.
for ($i = 0; $i -lt $Count; $i++) {
    $base = $bases[($i + 1) % $bases.Count]
    $bmp = New-Skin $base (29 * $i + 11) $(if ($i -eq 31) { 32 } else { 64 })
    $legacy = $bmp.Height -eq 32
    $key = Get-Digest $bmp
    if ($seen.ContainsKey($key)) { $bmp.Dispose(); continue }
    $seen[$key] = $true
    Save-Png $bmp (Join-Path $mainFolder "textures\$key.png")
    $bmp.Dispose()
    $last = $now.AddDays(-(1.5 + $i * 3.7)).AddHours(-($i % 5))
    $spells = if ($i % 11 -eq 3) { 3 } elseif ($i % 7 -eq 2) { 2 } else { 1 }
    $first = if ($spells -gt 1) { $last.AddDays(-(40 + 9 * $i)) } else { $last.AddDays(-($i % 4)) }
    $lastOn = if ($spells -gt 1) { $last.AddDays(-2) } else { $first }
    $sources = @([ordered]@{ kind = 'portal'; detail = $(if ($i % 3 -eq 0) { 'wore' } else { 'account' }); when = (ConvertTo-Ms $first) })
    # The same picture kept by the official launcher too: one entry, both credited.
    if ($i % 5 -eq 1) { $sources += [ordered]@{ kind = 'official'; detail = ''; when = 0 } }
    if ($i % 9 -eq 4) { $sources += [ordered]@{ kind = 'launcher'; detail = 'Prism Launcher'; when = 0 } }
    $e = [ordered]@{ key = $key; slim = ($i % 3 -eq 1); firstSeen = (ConvertTo-Ms $first); lastOn = (ConvertTo-Ms $lastOn); lastSeen = (ConvertTo-Ms $last); spells = $spells; sources = $sources }
    if ($i % 4 -eq 2) { $e.cape = $capes[$i % 3] }
    if ($legacy) { $e.legacy = $true }
    $e.texture = $key.Substring(0, 40) + 'f00d'
    $entries += $e
}

# Undated: picked from other launchers on this PC, with the names people really give skins.
$odd = @(
    'my skin (final) FINAL v2 use this one',
    'Skin_from_that_server_in_2019_with_the_red_hoodie_and_the_tiny_sword',
    'untitled',
    'Copy of Copy of Copy of knight',
    'jeb_ but blue',
    'Halloween 2021 pumpkin head [do not delete]',
    'test',
    'A skin with a name so long that nobody could ever read it in one go on any screen at all',
    "Fr$([char]0xFC)hlingsjacke gr$([char]0xFC)n",
    'skin (1)',
    'skin (2)',
    'GRADUATION.png',
    'my brothers skin dont use',
    'xX_Sweaty_Tryhard_Xx winter',
    'Steve but tired',
    'Alex but cozy'
)
$kinds = @(@('official', ''), @('launcher', 'Prism Launcher'), @('official', ''), @('launcher', 'ATLauncher'), @('kept', ''), @('launcher', 'Fjord Launcher'))
for ($j = 0; $j -lt $odd.Count; $j++) {
    $bmp = New-Skin $bases[$j % $bases.Count] (200 + 41 * $j)
    $key = Get-Digest $bmp
    if ($seen.ContainsKey($key)) { $bmp.Dispose(); continue }
    $seen[$key] = $true
    Save-Png $bmp (Join-Path $mainFolder "textures\$key.png")
    $bmp.Dispose()
    $k = $kinds[$j % $kinds.Count]
    $sources = @([ordered]@{ kind = $k[0]; detail = $k[1]; when = (ConvertTo-Ms $now.AddDays(-(400 + 30 * $j))) })
    if ($j % 5 -eq 0) { $sources += [ordered]@{ kind = 'launcher'; detail = 'Shattered Prism'; when = 0 } }
    $entries += [ordered]@{ key = $key; slim = ($j % 2 -eq 0); name = $odd[$j]; firstSeen = 0; lastOn = 0; lastSeen = 0; spells = 0; sources = $sources }
}
Write-History $mainId $entries '' | Out-Null

# The second account: three skins of its own, none of which are the first account's.
$altEntries = @()
$altFolder = Join-Path $root (($altId.ToLower() -replace '[^0-9a-f]', ''))
for ($i = 0; $i -lt 3; $i++) {
    $bmp = New-Skin $bases[($i + 3) % $bases.Count] (90 + 77 * $i)
    $key = Get-Digest $bmp
    Save-Png $bmp (Join-Path $altFolder "textures\$key.png")
    $bmp.Dispose()
    $last = $now.AddDays(-(3 + 20 * $i))
    $altEntries += [ordered]@{ key = $key; slim = $true; firstSeen = (ConvertTo-Ms $last); lastOn = (ConvertTo-Ms $last); lastSeen = (ConvertTo-Ms $last); spells = 1; sources = @([ordered]@{ kind = 'portal'; detail = 'account'; when = (ConvertTo-Ms $last) }) }
}
Write-History $altId $altEntries '' | Out-Null

# A made-up %APPDATA% for the scan: the official launcher's saved skins, some already in the history.
$roaming = Join-Path $Fixture 'roaming'
if (Test-Path $roaming) { Remove-Item $roaming -Recurse -Force }
New-Item -ItemType Directory -Force (Join-Path $roaming '.minecraft') | Out-Null
$custom = [ordered]@{}
$names = @('Beach day', 'Mum''s birthday skin (she made it)', 'Old school knight from the 2016 server with a cape that was never mine', 'Creeper hoodie', 'Winter coat', 'untitled')
for ($j = 0; $j -lt $names.Count; $j++) {
    $bmp = New-Skin $bases[($j + 2) % $bases.Count] (500 + 53 * $j)
    $ms = New-Object IO.MemoryStream
    $bmp.Save($ms, [Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
    $custom["skin-$j"] = [ordered]@{ name = $names[$j]; slim = ($j % 2 -eq 1); skinImage = 'data:image/png;base64,' + [Convert]::ToBase64String($ms.ToArray()); created = $now.AddDays(-300 * ($j + 1)).ToString('o') }
}
# One the history has already (the first undated one), so the scan says so.
$firstUndated = $entries | Where-Object { $_.lastSeen -eq 0 } | Select-Object -First 1
$custom['already'] = [ordered]@{ name = $firstUndated.name; slim = $firstUndated.slim; skinImage = 'data:image/png;base64,' + [Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $mainFolder ("textures\" + $firstUndated.key + '.png')))) }
# And one whose picture is cut short, which the scan leaves out.
$custom['broken'] = [ordered]@{ name = 'Broken download'; slim = $false; skinImage = 'data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAEAAAABA' }
[IO.File]::WriteAllText((Join-Path $roaming '.minecraft\launcher_custom_skins.json'), (([ordered]@{ customSkins = $custom; version = 1 }) | ConvertTo-Json -Depth 6), $utf8)

# The first day: the other launchers' skins are there to be found, but Portal has kept nothing yet.
if ($Empty) {
    Remove-Item $root -Recurse -Force
    "No skin history, an offline account and a second one, and $($names.Count + 2) skins in $roaming"
    return
}
"Skin history: $(@($entries).Count) entries for $mainId, $(@($altEntries).Count) for $altId, an offline account, and $($names.Count + 2) skins in $roaming"
