# SPDX-License-Identifier: GPL-3.0-only
# A throwaway data folder shaped like a heavy real one, for measuring speed and memory:
#
#   tools\dev\perf-fixture.ps1 -Out C:\temp\perf
#
# make-fixture.ps1 with -Content and -Stress first, then, all made up here:
#   - more big packs: -Packs instances of -Mods jars each, linked to the stress
#     pack's jars (hard links, so they take no room and still read as files),
#     with long CurseForge style names
#   - screenshots: -Shots small pictures in each of two instances
#   - worlds: -Worlds folders per big pack, each with the copied level.dat
#   - settings away from their defaults, as a real folder has them, so every
#     settings section that can show a changed mark does
# Nothing here reads the real folder except through make-fixture.ps1.
param(
    [Parameter(Mandatory = $true)][string]$Out,
    [int]$Count = 0,
    [int]$StressMods = 1009,
    [int]$Packs = 5,
    [int]$Mods = 700,
    [int]$Shots = 500,
    [int]$Worlds = 6
)

$ErrorActionPreference = 'Stop'
$utf8 = New-Object Text.UTF8Encoding $false
& (Join-Path $PSScriptRoot 'make-fixture.ps1') -Out $Out -Content -Stress $StressMods -Count $Count | Out-Host
$instances = Join-Path $Out 'instances'
$stressDir = Join-Path $instances 'stress-mods\minecraft\mods'
$jars = @(Get-ChildItem -LiteralPath $stressDir -File)

if (-not ('PortalFixture.Link' -as [type])) {
    Add-Type -Namespace PortalFixture -Name Link -MemberDefinition @'
[DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
public static extern bool CreateHardLink(string link, string existing, IntPtr security);
'@
}

$names = @(
    'All the Mods 10 - ATM10 [NeoForge 1.21.1] (Server Pack Compatible) v2.41',
    'Create: Astral - Industrial Revolution & Space Exploration Edition [Fabric 1.18.2]',
    "Prominence II: Hasturian Era RPG (Hardcore Mode, Shaders Recommended) 3.1.12",
    'Better MC [FORGE] - BMC4 ''The Best of Minecraft'' Ultimate Edition v39.5',
    'Cobblemon Official Modpack [Fabric] + Optional Performance Mods (1.21.1)',
    'Vault Hunters 3rd Edition - Official Modpack (Update 18.1.2) - Season 3',
    'Monifactory Expert Mode - GregTech Modern + Create + AE2 (Hard Progression)'
)
$loaders = @(
    @{ uid = 'net.neoforged'; name = 'NeoForge'; version = '21.1.172'; mc = '1.21.1' },
    @{ uid = 'net.fabricmc.fabric-loader'; name = 'Fabric Loader'; version = '0.16.10'; mc = '1.18.2' },
    @{ uid = 'net.minecraftforge'; name = 'Forge'; version = '47.3.0'; mc = '1.20.1' }
)
$rng = New-Object Random 23
$level = Get-ChildItem -LiteralPath $instances -Recurse -Filter level.dat -File | Select-Object -First 1
$now = [DateTimeOffset]::UtcNow.ToUnixTimeMilliseconds()

for ($p = 0; $p -lt $Packs; $p++) {
    $id = 'big-pack-{0}' -f ($p + 1)
    $name = $names[$p % $names.Count]
    $loader = $loaders[$p % $loaders.Count]
    $dir = Join-Path $instances $id
    $game = Join-Path $dir 'minecraft'
    $null = [IO.Directory]::CreateDirectory((Join-Path $game 'mods'))
    $played = $now - [long]($p + 1) * 86400000
    [IO.File]::WriteAllText((Join-Path $dir 'instance.cfg'), "[General]`nConfigVersion=1.3`nInstanceType=OneSix`nname=`"$name`"`niconKey=default`nlastLaunchTime=$played`ntotalTimePlayed=$($rng.Next(3600, 900000))`n", $utf8)
    $components = @(
        [ordered]@{ cachedName = 'Minecraft'; cachedVersion = $loader.mc; important = $true; uid = 'net.minecraft'; version = $loader.mc },
        [ordered]@{ cachedName = $loader.name; cachedVersion = $loader.version; uid = $loader.uid; version = $loader.version }
    )
    [IO.File]::WriteAllText((Join-Path $dir 'mmc-pack.json'), ((@{ components = $components; formatVersion = 1 } | ConvertTo-Json -Depth 6) + "`n"), $utf8)
    $take = [Math]::Min($Mods, $jars.Count)
    for ($i = 0; $i -lt $take; $i++) {
        $jar = $jars[$i]
        $null = [PortalFixture.Link]::CreateHardLink((Join-Path $game "mods\$($jar.Name)"), $jar.FullName, [IntPtr]::Zero)
    }
    # Worlds with long names, each with the one real level.dat the fixture has.
    if ($level) {
        for ($w = 0; $w -lt $Worlds; $w++) {
            $short = ($name.Substring(0, [Math]::Min(24, $name.Length)) -replace '[\\/:*?"<>|]', '').Trim()
            $world = Join-Path $game ('saves\{0} - Survival World {1} (backup before 1.21 update)' -f $short, ($w + 1))
            $null = [IO.Directory]::CreateDirectory($world)
            [IO.File]::Copy($level.FullName, (Join-Path $world 'level.dat'), $true)
        }
    }
    # Screenshots in the first two.
    if ($p -lt 2 -and $Shots -gt 0) {
        Add-Type -AssemblyName System.Drawing
        $shotDir = Join-Path $game 'screenshots'
        $null = [IO.Directory]::CreateDirectory($shotDir)
        # Full size, as the game saves them, so making thumbnails costs what it really does. A few
        # dozen distinct pictures, the rest copies of them under their own names and times.
        $bmp = New-Object Drawing.Bitmap 1920, 1080
        $g = [Drawing.Graphics]::FromImage($bmp)
        $made = New-Object Collections.Generic.List[string]
        for ($s = 0; $s -lt $Shots; $s++) {
            $when = (Get-Date).AddMinutes(-$s * 37)
            $file = Join-Path $shotDir ($when.ToString('yyyy-MM-dd_HH.mm.ss') + '.png')
            if ($made.Count -lt 60) {
                $g.Clear([Drawing.Color]::FromArgb(255, $rng.Next(30, 220), $rng.Next(30, 220), $rng.Next(30, 220)))
                for ($k = 0; $k -lt 40; $k++) {
                    $brush = New-Object Drawing.SolidBrush ([Drawing.Color]::FromArgb(255, $rng.Next(256), $rng.Next(256), $rng.Next(256)))
                    $g.FillRectangle($brush, $rng.Next(1800), $rng.Next(1000), $rng.Next(40, 400), $rng.Next(40, 300))
                    $brush.Dispose()
                }
                $bmp.Save($file, [Drawing.Imaging.ImageFormat]::Png)
                $made.Add($file)
            } else {
                [IO.File]::Copy($made[$s % $made.Count], $file, $true)
            }
            [IO.File]::SetLastWriteTime($file, $when)
        }
        $g.Dispose(); $bmp.Dispose()
    }
}

# Settings away from their defaults, the kinds a real folder has.
$cfg = Join-Path $Out 'portallauncher.cfg'
$more = @(
    'MaxMemAlloc=8192', 'MinMemAlloc=2048', 'JvmArgs=-XX:+UseG1GC -XX:MaxGCPauseMillis=50',
    'ShowGameTime=false', 'RecordGameTime=true', 'NumberOfConcurrentDownloads=12', 'RequestTimeout=90',
    'CloseAfterLaunch=true', 'ShowConsole=true', 'AutoCloseConsole=true', 'ConsoleMaxLines=200000',
    'MinecraftWinWidth=1600', 'MinecraftWinHeight=900', 'UseDiscreteGpu=true', 'DiscordPresenceEnabled=true'
)
[IO.File]::AppendAllText($cfg, (($more -join "`n") + "`n"), $utf8)

$total = (Get-ChildItem $instances -Directory | Measure-Object).Count
"Perf fixture in ${Out}: $total instances, $Packs big packs of $Mods mods, $Shots screenshots in two, $Worlds worlds each, $($more.Count) settings changed"
