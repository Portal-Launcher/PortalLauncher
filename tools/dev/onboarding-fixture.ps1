# SPDX-License-Identifier: GPL-3.0-only
# Throwaway folders for running the first-run flow and the import panel unseen.
#
#   tools\dev\onboarding-fixture.ps1 -Fresh C:\temp\fresh
#   tools\dev\onboarding-fixture.ps1 -Launchers C:\temp\other-launchers
#
# -Fresh makes a data folder as a new user has it: no settings to speak of, no
# accounts, no instances. It holds the marker run-ui-script.ps1 asks for and
# two settings that keep a scripted run quiet and small: no update check (the
# updater would open a window), and creating an instance only writes its
# files instead of downloading the game. Neither has a say in whether the
# first-run flow shows.
#
# -Launchers makes a folder that looks like two other launchers, in the layout
# the launcher's scanner reads (launcher\modplatform\import_launchers):
#   MultiMC\instances\<three instances>          instance.cfg + mmc-pack.json + .minecraft
#   curseforge\minecraft\Instances\<two>         minecraftinstance.json + the game files
# with a few megabytes of made-up mods, packs and a world in each, so sizes,
# copying and linking have something to work on. A build with the scripted
# driver looks there when PORTAL_IMPORT_ROOTS names the two roots (the script
# prints the value); a scripted run never looks at the real launchers on this PC.
param(
    [string]$Fresh,
    [string]$Launchers
)

$ErrorActionPreference = 'Stop'
$utf8 = New-Object Text.UTF8Encoding $false

function Write-Text([string]$path, [string]$text) {
    New-Item -ItemType Directory -Force (Split-Path $path) | Out-Null
    [IO.File]::WriteAllText($path, $text, $utf8)
}

# A file of made-up bytes; the seed keeps a rerun identical.
function Write-Filler([string]$path, [int]$kb, [int]$seed) {
    New-Item -ItemType Directory -Force (Split-Path $path) | Out-Null
    $bytes = New-Object byte[] ($kb * 1024)
    (New-Object Random $seed).NextBytes($bytes)
    [IO.File]::WriteAllBytes($path, $bytes)
}

function Reset-Folder([string]$path, [string]$marker) {
    if (Test-Path $path) {
        if (-not (Test-Path (Join-Path $path $marker))) { throw "$path exists and was not made by this script. Refusing to replace it." }
        Remove-Item -Recurse -Force $path
    }
    New-Item -ItemType Directory -Force $path | Out-Null
    Write-Text (Join-Path $path $marker) "made by tools\dev\onboarding-fixture.ps1`n"
}

function Write-GameFiles([string]$game, [int]$seed, [int]$modKb) {
    Write-Filler (Join-Path $game 'mods\sodium-fabric-0.6.13.jar') $modKb $seed
    Write-Filler (Join-Path $game 'mods\lithium-fabric-0.15.1.jar') ([int]($modKb / 2)) ($seed + 1)
    Write-Filler (Join-Path $game 'resourcepacks\Faithful 32x.zip') 900 ($seed + 2)
    Write-Filler (Join-Path $game 'saves\New World\level.dat') 12 ($seed + 3)
    Write-Filler (Join-Path $game 'saves\New World\region\r.0.0.mca') 700 ($seed + 4)
    Write-Text (Join-Path $game 'options.txt') "version:3955`nfov:0.5`nrenderDistance:16`n"
}

if ($Fresh) {
    $Fresh = [IO.Path]::GetFullPath($Fresh)
    Reset-Folder $Fresh '.portal-fixture'
    Write-Text (Join-Path $Fresh 'portallauncher.cfg') "[General]`nDownloadGameFilesDuringInstanceCreation=false`n"
    Write-Text (Join-Path $Fresh 'portallauncher_update.cfg') "[General]`nauto_check=false`nupdate_interval=86400`n"
    "Fresh data folder in $Fresh"
}

if ($Launchers) {
    $Launchers = [IO.Path]::GetFullPath($Launchers)
    Reset-Folder $Launchers '.portal-fake-launchers'

    $multimc = Join-Path $Launchers 'MultiMC'
    $n = 0
    foreach ($inst in @(
            @{ id = 'Fabulously Optimized'; mc = '1.21.4'; uid = 'net.fabricmc.fabric-loader'; loader = '0.16.10'; kb = 2600 },
            @{ id = 'Survival since 2019'; mc = '1.20.1'; uid = ''; loader = ''; kb = 300 },
            @{ id = 'Create Above and Beyond'; mc = '1.16.5'; uid = 'net.minecraftforge'; loader = '36.2.39'; kb = 4200 })) {
        $n++
        $dir = Join-Path $multimc ('instances\' + $inst.id)
        Write-Text (Join-Path $dir 'instance.cfg') ("[General]`nConfigVersion=1.2`nInstanceType=OneSix`nname=" + $inst.id + "`niconKey=default`n")
        $components = @([ordered]@{ cachedName = 'Minecraft'; cachedVersion = $inst.mc; important = $true; uid = 'net.minecraft'; version = $inst.mc })
        if ($inst.uid) { $components += [ordered]@{ cachedVersion = $inst.loader; uid = $inst.uid; version = $inst.loader } }
        Write-Text (Join-Path $dir 'mmc-pack.json') ((@{ components = $components; formatVersion = 1 } | ConvertTo-Json -Depth 6) + "`n")
        Write-GameFiles (Join-Path $dir '.minecraft') (100 * $n) $inst.kb
    }
    Write-Text (Join-Path $multimc 'multimc.cfg') "[General]`nLanguage=en_US`n"

    $curse = Join-Path $Launchers 'curseforge'
    foreach ($inst in @(
            @{ id = 'All the Mods 10'; mc = '1.21.1'; loader = 'neoforge-21.1.65'; kb = 5200; project = 925200; file = 5900000 },
            @{ id = 'RLCraft'; mc = '1.12.2'; loader = 'forge-14.23.5.2860'; kb = 1800; project = 0; file = 0 })) {
        $n++
        $dir = Join-Path $curse ('minecraft\Instances\' + $inst.id)
        $meta = [ordered]@{ name = $inst.id; projectID = $inst.project; fileID = $inst.file; gameVersion = $inst.mc; baseModLoader = [ordered]@{ name = $inst.loader; minecraftVersion = $inst.mc } }
        Write-Text (Join-Path $dir 'minecraftinstance.json') (($meta | ConvertTo-Json -Depth 6) + "`n")
        Write-GameFiles $dir (100 * $n) $inst.kb
    }

    "Fake launchers in $Launchers"
    '  set PORTAL_IMPORT_ROOTS=' + $multimc + ';' + $curse
}
