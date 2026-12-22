# SPDX-License-Identifier: GPL-3.0-only
# Builds a throwaway data folder for running the launcher without touching the
# real one: tools\dev\make-fixture.ps1 -Out C:\temp\fixture
# Then start it with  portallauncher.exe -d C:\temp\fixture
#
# From the real data folder it copies only what shows up in the library:
# every instance's instance.cfg, mmc-pack.json and patches, the groups file,
# and the icons. It never copies accounts, tokens, game files, worlds or mods
# (-Content below is the one exception, and it is a small slice).
# It writes a small portallauncher.cfg that keeps the setup wizard away, and an
# accounts.json holding one made-up account with no tokens and a drawn skin
# (without any account the launcher opens its sign-in wizard).
#
# -Count N adds N generated instances (names of all lengths, a few groups) for
# testing a big library.
#
# -Content fills the three copied instances that have the most mod jars so the
# instance page has something to show. Read-only from the real data, capped:
#   mods         the 40 smallest .jar and 15 smallest .jar.disabled, plus the
#                .index entries that name them
#   packs        up to 6 resource packs and 6 shader packs under 5 MB each (and
#                their .index entries); up to 4 data packs under 5 MB in
#                datapacks\ (2 synthetic pack.mcmeta zips if there are none),
#                and GlobalDataPacksEnabled=true so the launcher looks there
#   saves        newest world's level.dat and icon.png only, no regions; its
#                real backups if under 30 MB, else two tiny synthetic ones
#   misc         6 newest screenshots, servers.dat, options.txt, last 4 MB of
#                logs\latest.log, newest crash report under 1 MB, the fork's
#                mod-groups.json and mod-loadouts.json if present
#   mod-updates  newest snapshot if under 30 MB, else just its manifest.json
# Access tokens in copied logs are blanked (one mod prints the live token).
# One instance also gets a made-up shared-instance.json (owner). The real one
# is never read or copied. The summary at the end lists counts and MB each.
#
# -Stress N adds one generated instance, stress-mods ("Stress test pack",
# 1.21.1 NeoForge), with N synthetic mod jars, mod-groups.json,
# mod-loadouts.json, and a few synthetic resource and shader packs, in the
# "Testing" group.
#
# -FirstRun leaves out the mark that says the new window's first-run screen was
# already seen, so the launcher shows it (the short "welcome back" one, since
# the fixture has instances). Without it the fixture opens straight on the shell.
param(
    [Parameter(Mandatory = $true)]
    [string]$Out,
    # The data folder to read from. Defaults to the one in %APPDATA%.
    [string]$Source = (Join-Path $env:APPDATA 'PortalLauncher'),
    [int]$Count = 0,
    [switch]$Content,
    [int]$Stress = 0,
    [switch]$FirstRun
)

$ErrorActionPreference = 'Stop'
$utf8 = New-Object Text.UTF8Encoding $false
if ($Content -or $Stress -gt 0) {
    Add-Type -AssemblyName System.IO.Compression
    Add-Type -AssemblyName System.IO.Compression.FileSystem
}

function Write-Text([string]$path, [string]$text) {
    New-Item -ItemType Directory -Force (Split-Path $path) | Out-Null
    [IO.File]::WriteAllText($path, $text, $utf8)
}

# Same files for -Count instances and the stress instance.
function Write-GeneratedInstance([string]$id, [string]$name, [string]$icon, [long]$played, [int]$seconds, [string]$mc, $loader) {
    # The ini reader splits an unquoted value at commas into a list, so names go in quotes.
    $quoted = '"' + $name + '"'
    Write-Text (Join-Path $instancesOut "$id\instance.cfg") ("[General]`nConfigVersion=1.3`nInstanceType=OneSix`nname=$quoted`niconKey=$icon`nlastLaunchTime=$played`ntotalTimePlayed=$seconds`n")
    $components = @([ordered]@{ cachedName = 'Minecraft'; cachedVersion = $mc; important = $true; uid = 'net.minecraft'; version = $mc })
    if ($loader.uid) {
        $components += [ordered]@{ cachedName = $loader.name; cachedVersion = $loader.version; uid = $loader.uid; version = $loader.version }
    }
    Write-Text (Join-Path $instancesOut "$id\mmc-pack.json") ((@{ components = $components; formatVersion = 1 } | ConvertTo-Json -Depth 6) + "`n")
}

# Helpers for -Content and -Stress. Paths go through .NET calls because real
# names have brackets and plus signs that the cmdlets read as wildcards.
function Get-TreeSize([string]$path) {
    $sum = (Get-ChildItem -LiteralPath $path -Recurse -File -Force -ErrorAction SilentlyContinue | Measure-Object Length -Sum).Sum
    if ($sum) { [long]$sum } else { [long]0 }
}

function Copy-One([string]$from, [string]$toDir) {
    $null = [IO.Directory]::CreateDirectory($toDir)
    [IO.File]::Copy($from, [IO.Path]::Combine($toDir, [IO.Path]::GetFileName($from)), $true)
}

function Copy-Tree([string]$from, [string]$to) {
    $from = $from.TrimEnd('\')
    $null = [IO.Directory]::CreateDirectory($to)
    foreach ($f in Get-ChildItem -LiteralPath $from -Recurse -File -Force) {
        $dest = [IO.Path]::Combine($to, $f.FullName.Substring($from.Length + 1))
        $null = [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($dest))
        [IO.File]::Copy($f.FullName, $dest, $true)
    }
}

function Get-GameName([string]$instanceDir) {
    foreach ($name in 'minecraft', '.minecraft') {
        if ([IO.Directory]::Exists([IO.Path]::Combine($instanceDir, $name))) { return $name }
    }
    return $null
}

function Get-JarCount([string]$instanceDir) {
    $game = Get-GameName $instanceDir
    if (-not $game) { return 0 }
    $mods = [IO.Path]::Combine($instanceDir, $game, 'mods')
    if (-not [IO.Directory]::Exists($mods)) { return 0 }
    return @(Get-ChildItem -LiteralPath $mods -File -Force | Where-Object { $_.Name -like '*.jar' -or $_.Name -like '*.jar.disabled' }).Count
}

function Set-CfgValue([string]$path, [string]$key, [string]$value) {
    $text = [IO.File]::ReadAllText($path)
    $pattern = "(?m)^$key=[^\r\n]*"
    if ([regex]::IsMatch($text, $pattern)) {
        $text = [regex]::Replace($text, $pattern, "$key=$value")
    } else {
        $text = $text.TrimEnd() + "`n$key=$value`n"
    }
    [IO.File]::WriteAllText($path, $text, $utf8)
}

# Writes a zip from name -> bytes. Entry names use forward slashes.
function New-Zip([string]$path, $entries) {
    $null = [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($path))
    $fs = [IO.File]::Create($path)
    try {
        $zip = [IO.Compression.ZipArchive]::new($fs, [IO.Compression.ZipArchiveMode]::Create, $false)
        try {
            foreach ($name in $entries.Keys) {
                $entry = $zip.CreateEntry($name, [IO.Compression.CompressionLevel]::Optimal)
                $stream = $entry.Open()
                try {
                    $bytes = $entries[$name]
                    $stream.Write($bytes, 0, $bytes.Length)
                } finally { $stream.Dispose() }
            }
        } finally { $zip.Dispose() }
    } finally { $fs.Dispose() }
}

# filename inside the .pw.toml -> the index files that name it.
function Get-IndexMap([string]$dir) {
    $map = @{}
    if (-not [IO.Directory]::Exists($dir)) { return $map }
    $rx = [regex]'(?m)^\s*filename\s*=\s*(?:''([^'']*)''|"((?:[^"\\]|\\.)*)")'
    foreach ($f in Get-ChildItem -LiteralPath $dir -File -Force) {
        if (-not $f.Name.EndsWith('.pw.toml')) { continue }
        $m = $rx.Match([IO.File]::ReadAllText($f.FullName))
        if (-not $m.Success) { continue }
        $name = if ($m.Groups[1].Success) { $m.Groups[1].Value } else { $m.Groups[2].Value -replace '\\(.)', '$1' }
        if (-not $map.ContainsKey($name)) { $map[$name] = New-Object Collections.Generic.List[string] }
        $map[$name].Add($f.FullName)
    }
    return $map
}

# Copies the index files that belong to the copied files; a .disabled suffix is ignored.
function Copy-IndexEntries($map, [string[]]$names, [string]$toDir) {
    $done = New-Object Collections.Generic.HashSet[string]
    foreach ($name in $names) {
        $key = if ($name.EndsWith('.disabled')) { $name.Substring(0, $name.Length - 9) } else { $name }
        if (-not $map.ContainsKey($key)) { continue }
        foreach ($path in $map[$key]) {
            if ($done.Add($path)) { Copy-One $path $toDir }
        }
    }
    return $done.Count
}

# Up to $max newest zips or folders under 5 MB. Returns how many and which.
function Copy-PackSlice([string]$from, [string]$to, [int]$max) {
    $result = [pscustomobject]@{ Count = 0; Names = @(); Index = 0 }
    if (-not [IO.Directory]::Exists($from)) { return $result }
    $found = foreach ($e in Get-ChildItem -LiteralPath $from -Force) {
        if ($e.Name.StartsWith('.')) { continue }
        if (-not ($e.PSIsContainer -or $e.Extension -ieq '.zip')) { continue }
        $size = if ($e.PSIsContainer) { Get-TreeSize $e.FullName } else { $e.Length }
        if ($size -lt 5MB) { [pscustomobject]@{ Item = $e; Size = $size } }
    }
    $picked = @($found | Sort-Object { $_.Item.LastWriteTime } -Descending | Select-Object -First $max)
    foreach ($p in $picked) {
        if ($p.Item.PSIsContainer) {
            Copy-Tree $p.Item.FullName ([IO.Path]::Combine($to, $p.Item.Name))
        } else {
            Copy-One $p.Item.FullName $to
        }
        $result.Names += $p.Item.Name
    }
    $result.Count = $picked.Count
    if ($picked.Count -gt 0) {
        $result.Index = Copy-IndexEntries (Get-IndexMap ([IO.Path]::Combine($from, '.index'))) $result.Names ([IO.Path]::Combine($to, '.index'))
    }
    return $result
}

# Game logs can carry a live access token (one mod prints its startup args).
$script:blanked = 0
function Hide-Secrets([string]$text) {
    $jwt = [Text.RegularExpressions.MatchEvaluator] { param($m) $script:blanked++; '<redacted>' }
    $text = [regex]::Replace($text, 'eyJ[A-Za-z0-9_\-\.]{20,}', $jwt)
    # Whatever else follows an access token argument goes too (not counted).
    $arg = [Text.RegularExpressions.MatchEvaluator] { param($m) $m.Groups[1].Value + '<redacted>' }
    return [regex]::Replace($text, '(?i)(access[_-]?token(?:=|,\s*))([^,}\]\s]+)', $arg)
}

# Copies a text file (the last $tail bytes when $tail is set) with secrets blanked.
function Copy-TextClean([string]$from, [string]$to, [long]$tail) {
    $fs = [IO.File]::Open($from, 'Open', 'Read', 'ReadWrite')
    try {
        $len = $fs.Length
        $take = if ($tail -gt 0 -and $len -gt $tail) { $tail } else { $len }
        $null = $fs.Seek($len - $take, 'Begin')
        $buf = New-Object byte[] ([int]$take)
        $got = 0
        while ($got -lt $take) {
            $n = $fs.Read($buf, $got, [int]($take - $got))
            if ($n -le 0) { break }
            $got += $n
        }
    } finally { $fs.Dispose() }
    $text = $utf8.GetString($buf, 0, $got)
    if ($take -lt $len) {
        # The cut lands mid-line, so start at the next whole one.
        $nl = $text.IndexOf("`n")
        if ($nl -ge 0) { $text = $text.Substring($nl + 1) }
    }
    $null = [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($to))
    [IO.File]::WriteAllText($to, (Hide-Secrets $text), $utf8)
    [IO.File]::SetLastWriteTime($to, [IO.File]::GetLastWriteTime($from))
}

# Two small zips laid out the way WorldBackup writes them: <world>\level.dat inside.
function New-WorldBackups([string]$worldDir, [string]$worldName, [string]$outDir) {
    $entries = [ordered]@{}
    foreach ($name in 'level.dat', 'icon.png') {
        $path = [IO.Path]::Combine($worldDir, $name)
        if ([IO.File]::Exists($path)) { $entries["$worldName/$name"] = [IO.File]::ReadAllBytes($path) }
    }
    foreach ($days in 1, 4) {
        $when = (Get-Date).AddDays(-$days)
        $zip = [IO.Path]::Combine($outDir, $when.ToString('yyyy-MM-dd-HHmmss') + '.zip')
        New-Zip $zip $entries
        [IO.File]::SetLastWriteTime($zip, $when)
    }
    return 2
}

# Synthetic: made-up data packs holding only pack.mcmeta, for instances that have none.
function New-SyntheticDataPacks([string]$dir) {
    $packs = [ordered]@{ 'fixture-better-loot.zip' = 'Fixture data pack: tweaked loot tables'; 'fixture-quiet-mobs.zip' = 'Fixture data pack: calmer mob spawns' }
    foreach ($name in $packs.Keys) {
        $meta = '{"pack":{"pack_format":48,"description":"' + $packs[$name] + '"}}'
        New-Zip ([IO.Path]::Combine($dir, $name)) ([ordered]@{ 'pack.mcmeta' = $utf8.GetBytes($meta) })
    }
    return $packs.Count
}

# A made-up owner attachment. The real shared-instance.json is never copied.
# The format keeps no member list (members come from the service), so none here.
function Write-SyntheticShare([string]$target, [string]$game, [string[]]$mods) {
    $managed = @()
    $optional = @()
    foreach ($name in @($mods | Where-Object { $_ -notlike '*.disabled' } | Select-Object -First 6)) {
        $path = [IO.Path]::Combine($target, $game, 'mods', $name)
        $entry = [ordered]@{
            rel    = "mods/$name"
            sha1   = (Get-FileHash -LiteralPath $path -Algorithm SHA1).Hash.ToLower()
            size   = (Get-Item -LiteralPath $path).Length
            source = 'external'
        }
        if ($managed.Count -eq 0) { $entry['optionalKey'] = $name; $optional = @($name) }
        $managed += $entry
    }
    $share = [ordered]@{
        id                  = 'FixtureShare01'
        role                = 'owner'
        appliedVersion      = 3
        configSpec          = 'all'
        lastPushSignature   = '0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef'
        iconSha1            = ''
        iconCheckedAt       = 0
        autoPush            = $false
        quickFingerprint    = '0123456789abcdef0123456789abcdef01234567'
        lastPushEnvironment = ''
        lastChangeLog       = @()
        lastChangeVersion   = -1
        lastInviteLink      = 'https://example.invalid/invite/FixtureShare01'
        managedFiles        = @($managed)
        managedConfigs      = @()
        optionalProjects    = @()
        optionalFiles       = @($optional)
        disabledOptional    = @()
        sharedServers       = @([ordered]@{ name = 'Fixture SMP'; ip = 'play.fixture.test' })
    }
    Write-Text ([IO.Path]::Combine($target, 'shared-instance.json')) (($share | ConvertTo-Json -Depth 6) + "`n")
}

function Copy-InstanceContent([IO.DirectoryInfo]$folder, [string]$target, [bool]$withShare) {
    $s = [pscustomobject]@{
        Name = $folder.Name; Game = ''; Mods = 0; ModsOff = 0; ModIndex = 0; ModNames = @()
        ResourcePacks = 0; ResourceIndex = 0; ShaderPacks = 0; DataPacks = 0; DataPacksSynthetic = $false
        World = ''; WorldBackups = 0; WorldBackupsNote = ''; Screenshots = 0; Extras = @()
        ModUpdate = 'none'; Share = $false; MB = 0
    }
    $game = Get-GameName $folder.FullName
    if (-not $game) { return $s }
    $s.Game = $game
    $from = [IO.Path]::Combine($folder.FullName, $game)
    $to = [IO.Path]::Combine($target, $game)

    # Mods
    $modsFrom = [IO.Path]::Combine($from, 'mods')
    if ([IO.Directory]::Exists($modsFrom)) {
        $all = @(Get-ChildItem -LiteralPath $modsFrom -File -Force | Where-Object { $_.Length -gt 0 })
        $jars = @($all | Where-Object { $_.Name -like '*.jar' } | Sort-Object Length, Name | Select-Object -First 40)
        $off = @($all | Where-Object { $_.Name -like '*.jar.disabled' } | Sort-Object Length, Name | Select-Object -First 15)
        $modsTo = [IO.Path]::Combine($to, 'mods')
        $names = @()
        foreach ($f in @($jars) + @($off)) {
            Copy-One $f.FullName $modsTo
            $names += $f.Name
        }
        $s.Mods = $jars.Count
        $s.ModsOff = $off.Count
        $s.ModNames = $names
        $s.ModIndex = Copy-IndexEntries (Get-IndexMap ([IO.Path]::Combine($modsFrom, '.index'))) $names ([IO.Path]::Combine($modsTo, '.index'))
    }

    # Resource packs, shader packs
    $r = Copy-PackSlice ([IO.Path]::Combine($from, 'resourcepacks')) ([IO.Path]::Combine($to, 'resourcepacks')) 6
    $s.ResourcePacks = $r.Count
    $s.ResourceIndex = $r.Index
    $s.ShaderPacks = (Copy-PackSlice ([IO.Path]::Combine($from, 'shaderpacks')) ([IO.Path]::Combine($to, 'shaderpacks')) 6).Count

    # Data packs: the launcher reads <game>\datapacks (GlobalDataPacksPath) once
    # GlobalDataPacksEnabled is on, so real ones also look under saves\*\datapacks.
    $dataTo = [IO.Path]::Combine($to, 'datapacks')
    $s.DataPacks = (Copy-PackSlice ([IO.Path]::Combine($from, 'datapacks')) $dataTo 4).Count
    if ($s.DataPacks -eq 0 -and [IO.Directory]::Exists([IO.Path]::Combine($from, 'saves'))) {
        foreach ($w in Get-ChildItem -LiteralPath ([IO.Path]::Combine($from, 'saves')) -Directory -Force) {
            if ($s.DataPacks -ge 4) { break }
            $s.DataPacks += (Copy-PackSlice ([IO.Path]::Combine($w.FullName, 'datapacks')) $dataTo (4 - $s.DataPacks)).Count
        }
    }
    if ($s.DataPacks -eq 0) {
        $s.DataPacks = New-SyntheticDataPacks $dataTo
        $s.DataPacksSynthetic = $true
    }
    $cfgOut = [IO.Path]::Combine($target, 'instance.cfg')
    Set-CfgValue $cfgOut 'GlobalDataPacksEnabled' 'true'
    Set-CfgValue $cfgOut 'GlobalDataPacksPath' ''

    # The newest world, level.dat and icon.png only
    $savesFrom = [IO.Path]::Combine($from, 'saves')
    if ([IO.Directory]::Exists($savesFrom)) {
        $world = Get-ChildItem -LiteralPath $savesFrom -Directory -Force |
            Where-Object { [IO.File]::Exists([IO.Path]::Combine($_.FullName, 'level.dat')) } |
            Sort-Object { [IO.File]::GetLastWriteTime([IO.Path]::Combine($_.FullName, 'level.dat')) } -Descending |
            Select-Object -First 1
        if ($world) {
            $s.World = $world.Name
            $worldTo = [IO.Path]::Combine($to, 'saves', $world.Name)
            foreach ($name in 'level.dat', 'icon.png') {
                $path = [IO.Path]::Combine($world.FullName, $name)
                if ([IO.File]::Exists($path)) { Copy-One $path $worldTo }
            }
            # Backups sit outside the game folder: <instance>\backups\worlds\<world>\*.zip
            $backupFrom = [IO.Path]::Combine($folder.FullName, 'backups', 'worlds', $world.Name)
            $backupTo = [IO.Path]::Combine($target, 'backups', 'worlds', $world.Name)
            $zips = @()
            if ([IO.Directory]::Exists($backupFrom)) { $zips = @(Get-ChildItem -LiteralPath $backupFrom -File -Filter *.zip -Force) }
            if ($zips.Count -eq 0) {
                # Nothing real to copy, so two small zips of the copied files stand in.
                $s.WorldBackups = New-WorldBackups $worldTo $world.Name $backupTo
                $s.WorldBackupsNote = ' (synthetic, none in the real data)'
            } elseif (($zips | Measure-Object Length -Sum).Sum -lt 30MB) {
                foreach ($z in $zips) { Copy-One $z.FullName $backupTo }
                $s.WorldBackups = $zips.Count
            } else {
                $s.WorldBackupsNote = ' (real ones over 30 MB, skipped)'
            }
        }
    }

    # Screenshots: the launcher lists screenshots\*.png. Some mods bury theirs
    # in subfolders, so fall back to those, small ones only.
    $shotsFrom = [IO.Path]::Combine($from, 'screenshots')
    if ([IO.Directory]::Exists($shotsFrom)) {
        $shots = @(Get-ChildItem -LiteralPath $shotsFrom -File -Filter *.png -Force)
        if ($shots.Count -eq 0) {
            $shots = @(Get-ChildItem -LiteralPath $shotsFrom -File -Filter *.png -Recurse -Force | Where-Object { $_.Length -lt 3MB })
        }
        foreach ($f in @($shots | Sort-Object LastWriteTime -Descending | Select-Object -First 6)) {
            Copy-One $f.FullName ([IO.Path]::Combine($to, 'screenshots'))
            $s.Screenshots++
        }
    }

    # Single files
    foreach ($name in 'servers.dat', 'options.txt') {
        $path = [IO.Path]::Combine($from, $name)
        if ([IO.File]::Exists($path)) { Copy-One $path $to; $s.Extras += $name }
    }
    $log = [IO.Path]::Combine($from, 'logs', 'latest.log')
    if ([IO.File]::Exists($log)) {
        Copy-TextClean $log ([IO.Path]::Combine($to, 'logs', 'latest.log')) (4MB)
        $s.Extras += 'logs\latest.log'
    }
    $crashFrom = [IO.Path]::Combine($from, 'crash-reports')
    if ([IO.Directory]::Exists($crashFrom)) {
        $crash = Get-ChildItem -LiteralPath $crashFrom -File -Force | Sort-Object LastWriteTime -Descending | Select-Object -First 1
        if ($crash -and $crash.Length -lt 1MB) {
            Copy-TextClean $crash.FullName ([IO.Path]::Combine($to, 'crash-reports', $crash.Name)) 0
            $s.Extras += 'crash report'
        }
    }
    foreach ($name in 'mod-groups.json', 'mod-loadouts.json') {
        $path = [IO.Path]::Combine($folder.FullName, $name)
        if ([IO.File]::Exists($path)) { Copy-One $path $target; $s.Extras += $name }
    }

    # The newest mod update snapshot, whole if small, else just its manifest
    $updates = [IO.Path]::Combine($folder.FullName, 'backups', 'mod-updates')
    if ([IO.Directory]::Exists($updates)) {
        $snap = Get-ChildItem -LiteralPath $updates -Directory -Force |
            Where-Object { [IO.File]::Exists([IO.Path]::Combine($_.FullName, 'manifest.json')) } |
            Sort-Object Name -Descending | Select-Object -First 1
        if ($snap) {
            $snapTo = [IO.Path]::Combine($target, 'backups', 'mod-updates', $snap.Name)
            if ((Get-TreeSize $snap.FullName) -lt 30MB) {
                Copy-Tree $snap.FullName $snapTo
                $s.ModUpdate = 'whole snapshot'
            } else {
                Copy-One ([IO.Path]::Combine($snap.FullName, 'manifest.json')) $snapTo
                $s.ModUpdate = 'manifest only'
            }
        }
    }

    if ($withShare) {
        Write-SyntheticShare $target $game $s.ModNames
        $s.Share = $true
    }
    $s.MB = [Math]::Round((Get-TreeSize $target) / 1MB, 1)
    return $s
}

# Stress instance data. Names are a spread of real ones plus generated ones.
$stressCatalog = [ordered]@{
    'Libraries'        = 'Architectury API', 'Cloth Config API', 'Curios API', 'Balm', 'Bookshelf', 'Collective', 'GeckoLib', 'Patchouli', 'Placebo', 'Puzzles Lib', 'Moonlight Lib', 'Citadel', 'Resourceful Lib', 'Resourceful Config', 'Configured', 'TerraBlender', 'Kotlin for Forge', 'Prickle'
    'Performance'      = 'Embeddium', 'FerriteCore', 'ModernFix', 'Immediately Fast', 'Entity Culling', 'Radium', 'Saturn', 'Sodium Extra', 'Noisium', 'Memory Leak Fix', 'Spark', 'Let Me Despawn'
    'Quality of life'  = 'Jade', 'Just Enough Items', 'Roughly Enough Items', 'EMI', 'AppleSkin', "Xaero's Minimap", "Xaero's World Map", 'Mouse Tweaks', 'Controlling', 'Inventory Sorter', 'Searchables', 'Jade Addons', 'Shulker Box Tooltip', 'Light Overlay'
    'Technology'       = 'Create', 'Mekanism', 'Mekanism Generators', 'Mekanism Tools', 'Thermal Expansion', 'Thermal Foundation', 'Immersive Engineering', 'Applied Energistics 2', 'Refined Storage', 'Industrial Foregoing', 'Powah', 'Flux Networks', 'Pipez', 'Ender IO', 'Draconic Evolution', 'Create Crafts and Additions', 'Create Steam n Rails'
    'Magic'            = 'Botania', 'Ars Nouveau', "Iron's Spells 'n Spellbooks", 'Occultism', 'Blood Magic', 'Hexerei', 'Apotheosis', 'Eidolon Repraised', 'Malum', 'Forbidden and Arcanus'
    'Building'         = "Macaw's Doors", "Macaw's Windows", "Macaw's Bridges", "Macaw's Trapdoors", "Macaw's Fences and Walls", "Macaw's Roofs", "Macaw's Furniture", "Macaw's Paths and Pavings", 'Chipped', 'Handcrafted', 'Chisels and Bits', 'Supplementaries', 'Every Compat', 'Framed Blocks'
    'Storage'          = 'Sophisticated Backpacks', 'Sophisticated Storage', 'Iron Chests', 'Functional Storage', 'Storage Drawers', 'Expanded Storage', "Traveler's Backpack", "Tom's Simple Storage Mod", 'Lootr'
    'World generation' = "Biomes O' Plenty", 'Terralith', 'Regions Unexplored', 'Tectonic', "YUNG's API", "YUNG's Better Dungeons", "YUNG's Better Mineshafts", 'When Dungeons Arise', 'Repurposed Structures', 'Towns and Towers'
    'Food and farming' = "Farmer's Delight", 'Create Confectionery', 'Cooking for Blockheads', 'Croptopia', "Brewin' and Chewin'", 'Fruits Delight', 'Delightful', 'Aquaculture 2'
    'Adventure'        = "Alex's Mobs", 'Twilight Forest', 'Aether', 'Deep Aether', 'Born in Chaos', 'Cataclysm', "Mowzie's Mobs", 'Goblin Traders', 'Artifacts', 'Relics', 'Ice and Fire'
    'Visual'           = 'Oculus', 'Iris', 'Continuity', 'Better Clouds', 'Falling Leaves', 'Presence Footsteps', 'Visuality', 'Dynamic Lights', 'Sound Physics Remastered', 'Ambient Sounds', 'Cull Leaves', 'Not Enough Animations'
    'Server tools'     = 'FTB Chunks', 'FTB Ranks', 'FTB Quests', 'FTB Teams', 'FTB Essentials', 'Open Parties and Claims', 'LuckPerms', 'Simple Voice Chat', 'Chunky', 'Ledger'
}
$stressNouns = @{
    'Libraries'        = 'Core', 'Lib', 'API', 'Library', 'Toolkit', 'Utils', 'Config', 'Network'
    'Performance'      = 'Optimizer', 'Culling', 'Cache', 'Tweaks', 'Threading', 'Loader', 'Fixes', 'Rendering'
    'Quality of life'  = 'Tooltips', 'Hotkeys', 'Search', 'Sorting', 'Menus', 'Waypoints', 'Tweaks', 'Overlay'
    'Technology'       = 'Machines', 'Reactors', 'Cables', 'Generators', 'Pipes', 'Circuits', 'Turbines', 'Automation'
    'Magic'            = 'Spells', 'Runes', 'Rituals', 'Wands', 'Potions', 'Enchanting', 'Alchemy', 'Sigils'
    'Building'         = 'Blocks', 'Bricks', 'Stairs', 'Windows', 'Pillars', 'Roofs', 'Gates', 'Lanterns'
    'Storage'          = 'Chests', 'Barrels', 'Drawers', 'Backpacks', 'Crates', 'Shelves', 'Vaults', 'Containers'
    'World generation' = 'Biomes', 'Villages', 'Caves', 'Dungeons', 'Ruins', 'Mountains', 'Structures', 'Oceans'
    'Food and farming' = 'Cuisine', 'Crops', 'Kitchen', 'Orchard', 'Brewery', 'Bakery', 'Fishing', 'Cheese'
    'Adventure'        = 'Mobs', 'Bosses', 'Weapons', 'Armor', 'Relics', 'Quests', 'Monsters', 'Artifacts'
    'Visual'           = 'Shaders', 'Particles', 'Animations', 'Skies', 'Lighting', 'Clouds', 'Sounds', 'Ambience'
    'Server tools'     = 'Ranks', 'Claims', 'Chat', 'Teams', 'Permissions', 'Logging', 'Voice', 'Backups'
}
$stressAdjectives = 'Better', 'Simple', 'Tiny', 'Fancy', 'Cozy', 'Rustic', 'Ancient', 'Modern', 'Advanced', 'Extra', 'Quick', 'Hidden', 'Wild', 'Golden', 'Iron', 'Crystal', 'Nether', 'Ender', 'Frozen', 'Sunny', 'Mystic', 'Humble', 'Grand', 'Lucky', 'Silent', 'Sturdy', 'Bright', 'Dusty', 'Twisted', 'Verdant', 'Amber', 'Copper', 'Lunar', 'Stormy', 'Gentle', 'Nimble'
$stressCreate = 'Steam', 'Cogs', 'Clockwork', 'Ironworks', 'Brass Tools', 'Logistics', 'Trains', 'Cannons', 'Garden', 'Fluid Tweaks', 'Mixers', 'Conveyors', 'Kinetic Lights', 'Bells and Whistles', 'Deco', 'Enchantment Industry', 'Ore Excavation', 'Interiors', 'Slice and Dice', 'Jetpack', 'Ender Transmission', 'Dragons Plus', 'Power Loader', 'Hypertube'
$stressMek = 'Additions', 'Tools', 'Generators', 'Weapons', 'Gauges', 'Jetpacks', 'Logistics', 'Extras'
$stressMacaw = 'Stairs', 'Lights', 'Paintings', 'Doors', 'Bridges', 'Gates', 'Walls', 'Floors', 'Pillars', 'Shutters', 'Awnings', 'Mailboxes'
$stressAuthors = 'Aldric', 'mossyfern', 'TheRedstoneGuy', 'Kestrel', 'ironbark', 'Lumi', 'northwind', 'PixelPine', 'cobaltstudio', 'Quillfeather', 'driftwood_dev', 'Marigold', 'bluefox', 'tallgrass', 'Ferrous', 'Orla', 'saltmarsh', 'Hollowtree', 'embercap', 'Juniper', 'Wren', 'blockbuilder42', 'Tamsin', 'rustyhinge', 'Calloway', 'mistral', 'Odd Pocket', 'Sorrel', 'greycloak', 'Bram'
$stressBlurb = @{
    'Libraries'        = 'A shared library that other mods build on. It does nothing on its own.'
    'Performance'      = 'Cuts frame time and memory use without changing how the game looks.'
    'Quality of life'  = 'Small interface improvements that save a few clicks.'
    'Technology'       = 'Adds machines, power and automation to the late game.'
    'Magic'            = 'Adds spells, rituals and a handful of new materials to chase.'
    'Building'         = 'More blocks and variants for builders.'
    'Storage'          = 'Bigger and better ways to keep your stuff.'
    'World generation' = 'Reworks terrain, biomes and structures.'
    'Food and farming' = 'New crops, recipes and meals.'
    'Adventure'        = 'New mobs, bosses and loot to find.'
    'Visual'           = 'Polishes how the game looks and sounds.'
    'Server tools'     = 'Tools for running and moderating a multiplayer server.'
}

function New-ModVersion([Random]$rng) {
    switch ($rng.Next(6)) {
        0 { return '{0}.{1}.{2}' -f $rng.Next(0, 6), $rng.Next(0, 30), $rng.Next(0, 20) }
        1 { return '21.1.{0}' -f $rng.Next(1, 130) }
        2 { return '1.21.1-{0}.{1}.{2}' -f $rng.Next(0, 5), $rng.Next(0, 25), $rng.Next(0, 10) }
        3 { return '{0}.{1}.{2}-beta' -f $rng.Next(0, 4), $rng.Next(1, 20), $rng.Next(0, 9) }
        4 { return '{0}.{1}' -f $rng.Next(1, 12), $rng.Next(0, 40) }
        default { return '{0}.{1}.{2}.{3}' -f $rng.Next(1, 4), $rng.Next(0, 10), $rng.Next(0, 10), $rng.Next(1, 40) }
    }
}

function New-ModFileName($mod, [Random]$rng) {
    $slug = ($mod.Name.ToLower() -replace '[^a-z0-9 ]', '') -replace ' +', '-'
    $title = ($mod.Name -replace '[^A-Za-z0-9 ]', '') -replace ' +', '-'
    $ver = $mod.Version
    $loader = if ($mod.LoaderId -eq 'forge') { 'forge' } else { 'neoforge' }
    switch ($rng.Next(4)) {
        0 { return "$slug-$loader-$($mod.McFile)-$ver.jar" }
        1 { return "$slug-$($mod.McFile)-$ver.jar" }
        2 { return "$slug-$ver+mc$($mod.McFile).jar" }
        default { return "$title-$loader-$ver.jar" }
    }
}

function Get-ModToml($mod) {
    $lines = New-Object Collections.Generic.List[string]
    $lines.Add('modLoader="javafml"')
    $lines.Add('loaderVersion="[4,)"')
    $lines.Add('license="MIT"')
    $lines.Add('')
    $lines.Add('[[mods]]')
    $lines.Add('modId="' + $mod.Id + '"')
    $lines.Add('version="' + $mod.Version + '"')
    $lines.Add('displayName="' + $mod.Name + '"')
    $lines.Add('authors="' + $mod.Authors + '"')
    if ($mod.Icon) { $lines.Add('logoFile="icon.png"') }
    $lines.Add("description='''")
    $lines.Add($mod.Description)
    $lines.Add("'''")
    foreach ($dep in @(@($mod.LoaderId, $mod.LoaderRange), @('minecraft', $mod.McRange))) {
        $lines.Add('')
        $lines.Add('[[dependencies.' + $mod.Id + ']]')
        $lines.Add('modId="' + $dep[0] + '"')
        $lines.Add('type="required"')
        $lines.Add('versionRange="' + $dep[1] + '"')
        $lines.Add('ordering="NONE"')
        $lines.Add('side="BOTH"')
    }
    return (($lines -join "`n") + "`n")
}

function New-IconPool([int]$count, [Random]$rng) {
    Add-Type -AssemblyName System.Drawing
    $pool = New-Object Collections.Generic.List[byte[]]
    for ($i = 0; $i -lt $count; $i++) {
        $r = $rng.Next(40, 190); $g = $rng.Next(40, 190); $b = $rng.Next(40, 190)
        $bmp = New-Object Drawing.Bitmap 32, 32
        $gfx = [Drawing.Graphics]::FromImage($bmp)
        $light = [Drawing.SolidBrush]::new([Drawing.Color]::FromArgb(255, $r + 60, $g + 60, $b + 60))
        $dark = [Drawing.SolidBrush]::new([Drawing.Color]::FromArgb(255, $r - 30, $g - 30, $b - 30))
        $gfx.Clear([Drawing.Color]::FromArgb(255, $r, $g, $b))
        $gfx.FillEllipse($light, 5, 5, 22, 22)
        $gfx.FillRectangle($dark, 12, 12, 8, 8)
        $ms = New-Object IO.MemoryStream
        $bmp.Save($ms, [Drawing.Imaging.ImageFormat]::Png)
        $pool.Add($ms.ToArray())
        $ms.Dispose(); $light.Dispose(); $dark.Dispose(); $gfx.Dispose(); $bmp.Dispose()
    }
    return , $pool
}

function New-StressInstance([int]$n) {
    $id = 'stress-mods'
    $rng = New-Object Random 11
    $started = Get-Date
    $now = [DateTimeOffset]::UtcNow.ToUnixTimeMilliseconds()
    Write-GeneratedInstance $id 'Stress test pack' 'gear' ($now - 2 * 3600000) 90000 '1.21.1' @{ uid = 'net.neoforged'; name = 'NeoForge'; version = '21.1.172' }
    $modsDir = Join-Path $instancesOut "$id\minecraft\mods"
    $null = [IO.Directory]::CreateDirectory($modsDir)
    $icons = New-IconPool 24 $rng

    $dupPairs = [Math]::Min(4, [int][Math]::Floor($n / 6))
    $oddOnes = [Math]::Min(3, [int][Math]::Floor($n / 6))
    $disabledCount = [int][Math]::Round($n * 0.03)
    $baseCount = $n - $dupPairs
    $cats = @($stressCatalog.Keys)

    # Real-sounding names first (shuffled), then generated ones.
    $queue = New-Object Collections.Generic.List[object]
    foreach ($cat in $cats) { foreach ($name in $stressCatalog[$cat]) { $queue.Add([pscustomobject]@{ Name = $name; Cat = $cat }) } }
    $queue = @($queue | Sort-Object { $rng.Next() })
    $seen = New-Object Collections.Generic.HashSet[string]
    $mods = New-Object Collections.Generic.List[object]
    $qi = 0
    while ($mods.Count -lt $baseCount) {
        $pick = $null
        if ($qi -lt $queue.Count) {
            $pick = $queue[$qi++]
        } else {
            for ($try = 0; $try -lt 30 -and -not $pick; $try++) {
                $roll = $rng.Next(100)
                if ($roll -lt 10) { $name = 'Create: ' + $stressCreate[$rng.Next($stressCreate.Count)]; $cat = 'Technology' }
                elseif ($roll -lt 15) { $name = 'Mekanism: ' + $stressMek[$rng.Next($stressMek.Count)]; $cat = 'Technology' }
                elseif ($roll -lt 21) { $name = "Macaw's " + $stressMacaw[$rng.Next($stressMacaw.Count)]; $cat = 'Building' }
                else {
                    $cat = $cats[$rng.Next($cats.Count)]
                    $nouns = $stressNouns[$cat]
                    $name = $stressAdjectives[$rng.Next($stressAdjectives.Count)] + ' ' + $nouns[$rng.Next($nouns.Count)]
                }
                $slug = ($name.ToLower() -replace '[^a-z0-9 ]', '') -replace ' +', '-'
                if (-not $seen.Contains($slug)) { $pick = [pscustomobject]@{ Name = $name; Cat = $cat } }
            }
            if (-not $pick) {
                # The word lists ran dry, so number the name.
                $pick = [pscustomobject]@{ Name = ('{0} {1}' -f $stressAdjectives[$rng.Next($stressAdjectives.Count)], $mods.Count); Cat = $cats[$rng.Next($cats.Count)] }
            }
        }
        $slug = ($pick.Name.ToLower() -replace '[^a-z0-9 ]', '') -replace ' +', '-'
        if (-not $seen.Add($slug)) { continue }
        $authors = $stressAuthors[$rng.Next($stressAuthors.Count)]
        if ($rng.Next(5) -eq 0) { $authors += ', ' + $stressAuthors[$rng.Next($stressAuthors.Count)] }
        $mods.Add([pscustomobject]@{
            Id = ($slug -replace '-', '_'); Name = $pick.Name; Cat = $pick.Cat; Version = (New-ModVersion $rng); Authors = $authors
            Description = $pick.Name + '. ' + $stressBlurb[$pick.Cat]
            Icon = ($rng.NextDouble() -lt 0.33); Disabled = $false; Special = $false; Primary = $true
            McRange = '[1.21.1,1.22)'; McFile = '1.21.1'; LoaderId = 'neoforge'; LoaderRange = '[21.1.0,)'; File = ''
        })
    }

    # Deliberate duplicate pairs: same modId, two versions.
    $order = @(0..($mods.Count - 1) | Sort-Object { $rng.Next() })
    for ($i = 0; $i -lt $dupPairs; $i++) {
        $first = $mods[$order[$i]]
        $copy = $first.PSObject.Copy()
        do { $copy.Version = New-ModVersion $rng } while ($copy.Version -eq $first.Version)
        $copy.Primary = $false
        $first.Special = $true
        $copy.Special = $true
        $mods.Add($copy)
    }
    # Odd ones out: toml asks for another Minecraft version, or another loader.
    $odd = @(
        @{ Mc = '[1.20.1,1.20.2)'; McFile = '1.20.1'; Loader = 'neoforge'; Range = '[21.1.0,)' },
        @{ Mc = '[1.19.2,1.19.3)'; McFile = '1.19.2'; Loader = 'forge'; Range = '[43,)' },
        @{ Mc = '[1.20.4,1.20.5)'; McFile = '1.20.4'; Loader = 'neoforge'; Range = '[20.4.0,20.5)' }
    )
    for ($i = 0; $i -lt $oddOnes; $i++) {
        $m = $mods[$order[$dupPairs + $i]]
        $m.Special = $true
        $m.McRange = $odd[$i].Mc; $m.McFile = $odd[$i].McFile
        $m.LoaderId = $odd[$i].Loader; $m.LoaderRange = $odd[$i].Range
    }
    $plain = @(0..($mods.Count - 1) | Where-Object { -not $mods[$_].Special } | Sort-Object { $rng.Next() })
    for ($i = 0; $i -lt [Math]::Min($disabledCount, $plain.Count); $i++) { $mods[$plain[$i]].Disabled = $true }

    # The jars themselves, built in memory, no processes.
    $usedNames = New-Object 'Collections.Generic.HashSet[string]' ([StringComparer]::OrdinalIgnoreCase)
    $iconCount = 0
    foreach ($m in $mods) {
        do { $m.File = New-ModFileName $m $rng } while (-not $usedNames.Add($m.File))
        $entries = [ordered]@{}
        $entries['META-INF/MANIFEST.MF'] = $utf8.GetBytes("Manifest-Version: 1.0`nImplementation-Title: $($m.Name)`nImplementation-Version: $($m.Version)`n`n")
        $entries['META-INF/neoforge.mods.toml'] = $utf8.GetBytes((Get-ModToml $m))
        $entries["assets/$($m.Id)/lang/en_us.json"] = $utf8.GetBytes('{"item.' + $m.Id + '.example":"' + $m.Name.Replace('"', '') + ' Example"}')
        if ($m.Icon) { $entries['icon.png'] = $icons[$rng.Next($icons.Count)]; $iconCount++ }
        $path = Join-Path $modsDir ($m.File + $(if ($m.Disabled) { '.disabled' } else { '' }))
        New-Zip $path $entries
        [IO.File]::SetLastWriteTime($path, (Get-Date).AddMinutes(-$rng.Next(60, 129600)))
    }

    # Groups: about a third of the mods, keyed the way ModGroups does for mods without metadata.
    $keyOf = { param($m) 'file:' + $m.File }
    $chance = [Math]::Min(0.5, 350.0 / [Math]::Max(1, $n))
    $groups = [ordered]@{}
    foreach ($m in $mods) {
        if (-not $m.Primary -or $rng.NextDouble() -ge $chance) { continue }
        if (-not $groups.Contains($m.Cat)) { $groups[$m.Cat] = New-Object Collections.Generic.List[string] }
        $groups[$m.Cat].Add((& $keyOf $m))
    }
    $groupJson = [ordered]@{}
    foreach ($name in $groups.Keys) { $groupJson[$name] = [string[]]($groups[$name] | Sort-Object { $_ }) }
    $grouped = ($groups.Values | ForEach-Object { $_.Count } | Measure-Object -Sum).Sum
    Write-Text (Join-Path $instancesOut "$id\mod-groups.json") ((@{ formatVersion = 1; groups = $groupJson } | ConvertTo-Json -Depth 6) + "`n")

    # Loadouts: what is enabled now, and a lighter set.
    $allKeys = [string[]]@($mods | ForEach-Object { & $keyOf $_ } | Sort-Object { $_ })
    $onKeys = [string[]]@($mods | Where-Object { -not $_.Disabled } | ForEach-Object { & $keyOf $_ } | Sort-Object { $_ })
    $lightKeys = [string[]]@($onKeys | Where-Object { $rng.NextDouble() -lt 0.55 })
    $loadouts = [ordered]@{
        'Daily driver'          = [ordered]@{ enabled = $onKeys; known = $allKeys }
        'Light (low end PC)'    = [ordered]@{ enabled = $lightKeys; known = $allKeys }
    }
    Write-Text (Join-Path $instancesOut "$id\mod-loadouts.json") ((@{ format = 1; loadouts = $loadouts } | ConvertTo-Json -Depth 6) + "`n")

    # Resource and shader packs: tiny made-up zips so those lists are not empty.
    $packRoot = Join-Path $instancesOut "$id\minecraft"
    foreach ($name in 'Crisp 32x', 'Pastel UI', 'Bare Bones Lite', 'Dark Mode GUI', 'Fresh Leaves', 'Cozy Sounds') {
        $meta = '{"pack":{"pack_format":34,"description":"Fixture resource pack: ' + $name + '"}}'
        New-Zip (Join-Path $packRoot "resourcepacks\$name.zip") ([ordered]@{ 'pack.mcmeta' = $utf8.GetBytes($meta); 'pack.png' = $icons[$rng.Next($icons.Count)] })
    }
    foreach ($name in 'Lumen Lite v1.4', 'Soft Glow r2.1', 'Vanilla Plus Shaders') {
        New-Zip (Join-Path $packRoot "shaderpacks\$name.zip") ([ordered]@{
            'shaders/shaders.properties' = $utf8.GetBytes("# Fixture shader pack`nsun=true`n")
            'shaders/composite.vsh'      = $utf8.GetBytes("#version 120`nvoid main() { gl_Position = ftransform(); }`n")
            'shaders/composite.fsh'      = $utf8.GetBytes("#version 120`nvoid main() { gl_FragData[0] = vec4(1.0); }`n")
            'shaders/final.fsh'          = $utf8.GetBytes("#version 120`nvoid main() { gl_FragColor = vec4(1.0); }`n")
        })
    }

    $dir = Join-Path $instancesOut $id
    return [pscustomobject]@{
        Id = $id; Jars = $mods.Count; Disabled = @($mods | Where-Object { $_.Disabled }).Count; Icons = $iconCount
        DupPairs = $dupPairs; Odd = $oddOnes; Groups = $groups.Count; Grouped = [int]$grouped
        MB = [Math]::Round((Get-TreeSize $dir) / 1MB, 1); Seconds = [Math]::Round(((Get-Date) - $started).TotalSeconds, 1)
    }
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
$realCfg = Join-Path $Source 'portallauncher.cfg'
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
$copiedFolders = New-Object Collections.Generic.List[IO.DirectoryInfo]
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
        $copiedFolders.Add($folder)
        $copied++
    }
}

# Content for the three copied instances with the most mod jars.
$contentReport = @()
if ($Content) {
    $ranked = @($copiedFolders |
        ForEach-Object { [pscustomobject]@{ Folder = $_; Jars = (Get-JarCount $_.FullName) } } |
        Sort-Object -Property @{ Expression = 'Jars'; Descending = $true }, @{ Expression = { $_.Folder.Name }; Descending = $false } |
        Select-Object -First 3)
    # The made-up attachment goes on one that really is shared, if there is one.
    $shared = @($ranked | Where-Object { [IO.File]::Exists([IO.Path]::Combine($_.Folder.FullName, 'shared-instance.json')) } | Select-Object -First 1)
    if ($shared.Count -eq 0) { $shared = @($ranked | Select-Object -First 1) }
    foreach ($r in $ranked) {
        $isShared = ($shared.Count -gt 0 -and $r.Folder.FullName -eq $shared[0].Folder.FullName)
        $contentReport += Copy-InstanceContent $r.Folder (Join-Path $instancesOut $r.Folder.Name) $isShared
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
$byGroup = @{}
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
    for ($i = 1; $i -le $Count; $i++) {
        $id = 'gen-{0:D4}' -f $i
        $name = '{0} {1}' -f $names[$random.Next($names.Count)], $i
        $mc = $versions[$random.Next($versions.Count)]
        $loader = $loaders[$random.Next($loaders.Count)]
        $icon = $icons[$random.Next($icons.Count)]
        $played = if ($random.Next(5) -eq 0) { 0 } else { $now - [long]$random.Next(1, 300) * 86400000 - $random.Next(86400000) }
        $seconds = if ($played -eq 0) { 0 } else { $random.Next(60, 400000) }
        Write-GeneratedInstance $id $name $icon $played $seconds $mc $loader
        $group = $groupNames[$random.Next($groupNames.Count)]
        if ($group) {
            if (-not $byGroup.ContainsKey($group)) { $byGroup[$group] = New-Object Collections.Generic.List[string] }
            $byGroup[$group].Add($id)
        }
    }
}

# One heavy instance for scrolling and filtering a long mod list.
$stressReport = $null
if ($Stress -gt 0) {
    $stressReport = New-StressInstance $Stress
    if (-not $byGroup.ContainsKey('Testing')) { $byGroup['Testing'] = New-Object Collections.Generic.List[string] }
    $byGroup['Testing'].Add('stress-mods')
}

foreach ($group in $byGroup.Keys) {
    $existing = $groups.groups.PSObject.Properties[$group]
    if ($existing) {
        $existing.Value.instances = @($existing.Value.instances) + $byGroup[$group].ToArray()
    } else {
        $groups.groups | Add-Member -NotePropertyName $group -NotePropertyValue ([pscustomobject]@{ hidden = $false; instances = $byGroup[$group].ToArray() })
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
# The first-run screen would cover every page; see launcher\onboarding\FirstRun.h.
if (-not $FirstRun) { $cfg += 'ShellOnboarding=returning' }
Write-Text (Join-Path $Out 'portallauncher.cfg') (($cfg -join "`n") + "`n")

# No update checks: the updater would open its own window.
Write-Text (Join-Path $Out 'portallauncher_update.cfg') "[General]`nauto_check=false`nupdate_interval=86400`n"

# A made-up skin, so the head the page shows for the signed in account is a real picture:
# hair, a face and two eyes on the 8x8 square the launcher cuts the head from.
function New-FixtureSkin {
    Add-Type -AssemblyName System.Drawing
    $bmp = New-Object Drawing.Bitmap 64, 64
    $face = [Drawing.Color]::FromArgb(255, 226, 170, 128)
    $hair = [Drawing.Color]::FromArgb(255, 74, 48, 30)
    $eye = [Drawing.Color]::FromArgb(255, 58, 86, 160)
    for ($y = 0; $y -lt 8; $y++) {
        for ($x = 0; $x -lt 8; $x++) {
            $c = if ($y -lt 2 -or ($y -lt 4 -and ($x -eq 0 -or $x -eq 7))) { $hair } else { $face }
            $bmp.SetPixel(8 + $x, 8 + $y, $c)
        }
    }
    $bmp.SetPixel(10, 12, $eye)
    $bmp.SetPixel(13, 12, $eye)
    $ms = New-Object IO.MemoryStream
    $bmp.Save($ms, [Drawing.Imaging.ImageFormat]::Png)
    $bmp.Dispose()
    return [Convert]::ToBase64String($ms.ToArray())
}

# One made-up account, no tokens, so the launcher sees a signed-in player.
$account = [ordered]@{
    formatVersion = 3
    accounts      = @(
        [ordered]@{
            type        = 'MSA'
            # A lab build takes this player's sign-in as good (AuthFlow.cpp); no other build knows the word.
            'msa-client-id' = 'lab-player'
            active      = $true
            entitlement = [ordered]@{ ownsMinecraft = $true; canPlayMinecraft = $true }
            profile     = [ordered]@{
                id    = '00000000000040008000000000000001'
                name  = 'WrenHollow'
                skin  = [ordered]@{ id = 'fixture'; url = ''; variant = 'CLASSIC'; data = (New-FixtureSkin) }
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
if ($Content) {
    "  -Content, a read-only slice of real data (no accounts, tokens or region files; $($script:blanked) JWT access tokens blanked in logs):"
    foreach ($r in $contentReport) {
        $parts = @(
            "$($r.Mods) mods + $($r.ModsOff) disabled ($($r.ModIndex) index files)",
            "$($r.ResourcePacks) resource packs ($($r.ResourceIndex) index)",
            "$($r.ShaderPacks) shader packs",
            "$($r.DataPacks) $(if ($r.DataPacksSynthetic) { 'synthetic ' })data packs"
        )
        if ($r.World) { $parts += "world '$($r.World)' (level.dat and icon only)" }
        $parts += "$($r.WorldBackups) world backups$($r.WorldBackupsNote)"
        $parts += "$($r.Screenshots) screenshots"
        if ($r.Extras.Count) { $parts += ($r.Extras -join ' + ') }
        $parts += "mod-updates: $($r.ModUpdate)"
        if ($r.Share) { $parts += 'synthetic shared-instance.json (owner)' }
        "    $($r.Name): " + ($parts -join ', ') + ", $($r.MB) MB"
    }
}
if ($stressReport) {
    "  -Stress: $($stressReport.Id) with $($stressReport.Jars) jars ($($stressReport.Disabled) disabled, $($stressReport.Icons) with icons, $($stressReport.DupPairs) duplicate pairs, $($stressReport.Odd) with another loader or Minecraft version), $($stressReport.Groups) groups over $($stressReport.Grouped) mods, 2 loadouts, 6 resource packs, 3 shader packs, $($stressReport.MB) MB, built in $($stressReport.Seconds) s"
}
