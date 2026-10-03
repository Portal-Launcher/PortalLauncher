# SPDX-License-Identifier: GPL-3.0-only
# Builds a throwaway data folder for running the launcher without touching the
# real one: tools\dev\make-fixture.ps1 -Out C:\temp\fixture
# Then start it with  prismlauncher.exe -d C:\temp\fixture
#
# From the real data folder it copies only what shows up in the library:
# every instance's instance.cfg, mmc-pack.json and patches, the groups file,
# and the icons. It never copies accounts, tokens, game files, worlds or mods.
# It writes a small prismlauncher.cfg that keeps the setup wizard away, and an
# accounts.json holding one made-up account with no tokens (without any
# account the launcher opens its sign-in wizard).
#
# -Count N adds N generated instances (names of all lengths, a few groups) for
# testing a big library.
param(
    [Parameter(Mandatory = $true)]
    [string]$Out,
    # The data folder to read from. Defaults to the one in %APPDATA%.
    [string]$Source = (Join-Path $env:APPDATA 'PrismLauncher'),
    [int]$Count = 0
)

$ErrorActionPreference = 'Stop'
$utf8 = New-Object Text.UTF8Encoding $false

function Write-Text([string]$path, [string]$text) {
    New-Item -ItemType Directory -Force (Split-Path $path) | Out-Null
    [IO.File]::WriteAllText($path, $text, $utf8)
}

$Out = [IO.Path]::GetFullPath($Out).TrimEnd('\')
$Source = [IO.Path]::GetFullPath($Source).TrimEnd('\')

# Never write into, over or around the real data.
if ($Out -eq $Source -or $Out.StartsWith($Source + '\') -or $Source.StartsWith($Out + '\')) {
    throw "The output folder must be separate from the source folder ($Source)."
}
$marker = Join-Path $Out '.portal-fixture'
if ((Test-Path $Out) -and (Get-ChildItem $Out -Force | Select-Object -First 1)) {
    if (-not (Test-Path $marker)) {
        throw "$Out is not empty and was not made by this script. Pick a new folder."
    }
    Get-ChildItem $Out -Force | Remove-Item -Recurse -Force
}
New-Item -ItemType Directory -Force $Out | Out-Null
Write-Text $marker "Made by tools\dev\make-fixture.ps1. Safe to delete.`n"

$instancesOut = Join-Path $Out 'instances'
New-Item -ItemType Directory -Force $instancesOut | Out-Null

# Where the real instances live: InstanceDir from the real config, else instances\.
$instancesSrc = Join-Path $Source 'instances'
$realCfg = Join-Path $Source 'prismlauncher.cfg'
$realSettings = @{}
if (Test-Path $realCfg) {
    foreach ($line in Get-Content $realCfg) {
        if ($line -match '^([A-Za-z0-9_]+)=(.*)$') { $realSettings[$Matches[1]] = $Matches[2] }
    }
    $dir = $realSettings['InstanceDir']
    if ($dir) {
        $candidate = if ([IO.Path]::IsPathRooted($dir)) { $dir } else { Join-Path $Source $dir }
        if (Test-Path $candidate) { $instancesSrc = $candidate }
    }
}

# Instances: three small files at most.
$copied = 0
if (Test-Path $instancesSrc) {
    foreach ($folder in Get-ChildItem -LiteralPath $instancesSrc -Directory) {
        $cfg = Join-Path $folder.FullName 'instance.cfg'
        if (-not (Test-Path -LiteralPath $cfg)) { continue }
        $target = Join-Path $instancesOut $folder.Name
        New-Item -ItemType Directory -Force $target | Out-Null
        Copy-Item -LiteralPath $cfg -Destination $target
        $pack = Join-Path $folder.FullName 'mmc-pack.json'
        if (Test-Path -LiteralPath $pack) { Copy-Item -LiteralPath $pack -Destination $target }
        $patches = Join-Path $folder.FullName 'patches'
        if (Test-Path -LiteralPath $patches) { Copy-Item -LiteralPath $patches -Destination $target -Recurse }
        $copied++
    }
}

# Groups: the file sits with the instances, or in the data folder in older setups.
$groups = $null
foreach ($candidate in @((Join-Path $instancesSrc 'instgroups.json'), (Join-Path $Source 'instgroups.json'))) {
    if (Test-Path -LiteralPath $candidate) {
        $groups = Get-Content -LiteralPath $candidate -Raw | ConvertFrom-Json
        break
    }
}
if (-not $groups) {
    $groups = [pscustomobject]@{ formatVersion = '1'; groups = [pscustomobject]@{} }
}

# Icons: custom pictures people added.
$iconsSrc = Join-Path $Source 'icons'
if (Test-Path $iconsSrc) {
    Copy-Item -LiteralPath $iconsSrc -Destination (Join-Path $Out 'icons') -Recurse
}

# Generated instances, for volume.
if ($Count -gt 0) {
    $versions = '1.21.1', '1.20.1', '1.19.2', '1.18.2', '1.16.5', '1.12.2', '26.1', '26.1.2', '26.2'
    $loaders = @(
        @{ uid = $null; name = $null; version = $null },
        @{ uid = 'net.fabricmc.fabric-loader'; name = 'Fabric Loader'; version = '0.16.10' },
        @{ uid = 'net.neoforged'; name = 'NeoForge'; version = '21.1.172' },
        @{ uid = 'net.minecraftforge'; name = 'Forge'; version = '47.3.0' },
        @{ uid = 'org.quiltmc.quilt-loader'; name = 'Quilt Loader'; version = '0.27.1' }
    )
    $icons = 'grass', 'dirt', 'stone', 'planks', 'brick', 'iron', 'gold', 'diamond', 'tnt', 'creeper', 'skeleton', 'enderman', 'chicken', 'bee', 'fox', 'steve', 'gear', 'flame', 'no_such_icon'
    $names = 'Survival', 'Create: Above and Beyond', 'All the Mods 10', 'Fabulously Optimized', 'Cobblemon', 'Skyblock', 'Test world',
        'Server pack for the weekend', 'Redstone lab', 'Builder', 'Parkour', 'RLCraft', 'Vault Hunters', 'Better MC', 'Prominence II',
        'Create: Arcane Engineering with every optional mod, shader and resource pack the community recommends for a long winter'
    $groupNames = '', '', 'Survival', 'Modpacks', 'Servers', 'Testing'
    $random = New-Object Random 7
    $now = [DateTimeOffset]::UtcNow.ToUnixTimeMilliseconds()
    $byGroup = @{}
    for ($i = 1; $i -le $Count; $i++) {
        $id = 'gen-{0:D4}' -f $i
        $name = '{0} {1}' -f $names[$random.Next($names.Count)], $i
        $mc = $versions[$random.Next($versions.Count)]
        $loader = $loaders[$random.Next($loaders.Count)]
        $icon = $icons[$random.Next($icons.Count)]
        $played = if ($random.Next(5) -eq 0) { 0 } else { $now - [long]$random.Next(1, 300) * 86400000 - $random.Next(86400000) }
        $seconds = if ($played -eq 0) { 0 } else { $random.Next(60, 400000) }
        # The ini reader splits an unquoted value at commas into a list, so names go in quotes.
        $quoted = '"' + $name + '"'
        Write-Text (Join-Path $instancesOut "$id\instance.cfg") ("[General]`nConfigVersion=1.3`nInstanceType=OneSix`nname=$quoted`niconKey=$icon`nlastLaunchTime=$played`ntotalTimePlayed=$seconds`n")
        $components = @([ordered]@{ cachedName = 'Minecraft'; cachedVersion = $mc; important = $true; uid = 'net.minecraft'; version = $mc })
        if ($loader.uid) {
            $components += [ordered]@{ cachedName = $loader.name; cachedVersion = $loader.version; uid = $loader.uid; version = $loader.version }
        }
        Write-Text (Join-Path $instancesOut "$id\mmc-pack.json") ((@{ components = $components; formatVersion = 1 } | ConvertTo-Json -Depth 6) + "`n")
        $group = $groupNames[$random.Next($groupNames.Count)]
        if ($group) {
            if (-not $byGroup.ContainsKey($group)) { $byGroup[$group] = New-Object Collections.Generic.List[string] }
            $byGroup[$group].Add($id)
        }
    }
    foreach ($group in $byGroup.Keys) {
        $existing = $groups.groups.PSObject.Properties[$group]
        if ($existing) {
            $existing.Value.instances = @($existing.Value.instances) + $byGroup[$group].ToArray()
        } else {
            $groups.groups | Add-Member -NotePropertyName $group -NotePropertyValue ([pscustomobject]@{ hidden = $false; instances = $byGroup[$group].ToArray() })
        }
    }
}
Write-Text (Join-Path $instancesOut 'instgroups.json') (($groups | ConvertTo-Json -Depth 8) + "`n")

# The settings that keep first-run wizards away. A wizard is a dialog, and the
# fixture is meant to run unseen. See Application::createSetupWizard.
$java = Get-ChildItem (Join-Path $Source 'java') -Recurse -Filter javaw.exe -ErrorAction SilentlyContinue | Select-Object -First 1
$theme = if ($realSettings['ApplicationTheme']) { $realSettings['ApplicationTheme'] } else { 'dark' }
$iconTheme = if ($realSettings['IconTheme']) { $realSettings['IconTheme'] } else { 'pe_colored' }
$cfg = @(
    '[General]',
    'Language=en_US',
    "ApplicationTheme=$theme",
    "IconTheme=$iconTheme",
    ('InstanceDir=' + $instancesOut.Replace('\', '/')),
    'IgnoreJavaWizard=true',
    'AutomaticJavaDownload=false',
    'AutomaticJavaSwitch=false',
    'UserAskedAboutAutomaticJavaDownload=true',
    ('LastHostname=' + [System.Net.Dns]::GetHostName()),
    # Creating an instance then only writes its files; the game is not downloaded.
    'DownloadGameFilesDuringInstanceCreation=false'
)
if ($java) { $cfg += 'JavaPath=' + $java.FullName.Replace('\', '/') }
Write-Text (Join-Path $Out 'prismlauncher.cfg') (($cfg -join "`n") + "`n")

# No update checks: the updater would open its own window.
Write-Text (Join-Path $Out 'prismlauncher_update.cfg') "[General]`nauto_check=false`nupdate_interval=86400`n"

# One made-up account, no tokens, so the launcher sees a signed-in player.
$account = [ordered]@{
    formatVersion = 3
    accounts      = @(
        [ordered]@{
            type        = 'MSA'
            active      = $true
            entitlement = [ordered]@{ ownsMinecraft = $true; canPlayMinecraft = $true }
            profile     = [ordered]@{
                id    = '00000000000040008000000000000001'
                name  = 'FixturePlayer'
                skin  = [ordered]@{ id = 'fixture'; url = ''; variant = 'CLASSIC' }
                capes = @()
            }
        }
    )
}
Write-Text (Join-Path $Out 'accounts.json') (($account | ConvertTo-Json -Depth 8) + "`n")

$total = (Get-ChildItem $instancesOut -Directory | Measure-Object).Count
"Fixture in $Out"
"  $copied instances copied, $Count generated, $total in all"
"  java: " + $(if ($java) { $java.FullName } else { 'none found' })
