# SPDX-License-Identifier: GPL-3.0-only
# A throwaway data folder for the statistics views, all of it made up here:
#
#   tools\dev\stats-fixture.ps1 -Out C:\temp\stats
#   tools\dev\stats-fixture.ps1 -Out C:\temp\stats-big -Large     hundreds of instances, many big worlds
#   tools\dev\stats-fixture.ps1 -Out C:\temp\stats-new -Empty     nothing played yet
#
# make-fixture.ps1 first, reading an empty source folder, so no real instance, account or world is
# in it. Then six instances of different kinds, nine months of play history in portal-sessions.json
# (how each game ended, and its version, for the newer ones), worlds with a level.dat, the game's own
# statistics and advancements files (one in the flat shape of 1.12, one damaged, one hardcore, mods'
# own namespaces), servers in the shape the statistics agent writes them, mod files that came in
# over time, two clean sets of mods and timed launches.
param(
    [Parameter(Mandatory = $true)][string]$Out,
    [switch]$Large,
    [switch]$Empty
)

$ErrorActionPreference = 'Stop'
$utf8 = New-Object Text.UTF8Encoding $false
$Out = [IO.Path]::GetFullPath($Out)
$source = Join-Path ([IO.Path]::GetTempPath()) ('portal-stats-source-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force (Join-Path $source 'instances') | Out-Null
$count = if ($Large) { 300 } else { 0 }
& (Join-Path $PSScriptRoot 'make-fixture.ps1') -Out $Out -Source $source -Count $count | Out-Host
Remove-Item -Recurse -Force $source

# The fixture's one account (make-fixture.ps1).
$uuid = '00000000-0000-4000-8000-000000000001'
$instances = Join-Path $Out 'instances'
$random = New-Object Random 11
$now = [DateTimeOffset]::Now
$nowMs = $now.ToUnixTimeMilliseconds()

function Write-Text([string]$path, [string]$text) {
    New-Item -ItemType Directory -Force (Split-Path $path) | Out-Null
    [IO.File]::WriteAllText($path, $text, $utf8)
}
function Write-Json([string]$path, $value) {
    Write-Text $path (($value | ConvertTo-Json -Depth 12 -Compress) + "`n")
}

# ---- level.dat: gzipped NBT, big-endian
function New-Nbt {
    $ms = New-Object IO.MemoryStream
    return $ms
}
function Add-Bytes($ms, [byte[]]$bytes) { $ms.Write($bytes, 0, $bytes.Length) }
function Add-BE($ms, [byte[]]$bytes) { [Array]::Reverse($bytes); Add-Bytes $ms $bytes }
function Add-Name($ms, [byte]$type, [string]$name) {
    $ms.WriteByte($type)
    $b = $utf8.GetBytes($name)
    Add-BE $ms ([BitConverter]::GetBytes([uint16]$b.Length))
    Add-Bytes $ms $b
}
function Add-String($ms, [string]$name, [string]$value) {
    Add-Name $ms 8 $name
    $b = $utf8.GetBytes($value)
    Add-BE $ms ([BitConverter]::GetBytes([uint16]$b.Length))
    Add-Bytes $ms $b
}
function Add-Int($ms, [string]$name, [int]$value) { Add-Name $ms 3 $name; Add-BE $ms ([BitConverter]::GetBytes($value)) }
function Add-Long($ms, [string]$name, [long]$value) { Add-Name $ms 4 $name; Add-BE $ms ([BitConverter]::GetBytes($value)) }
function Add-Byte($ms, [string]$name, [byte]$value) { Add-Name $ms 1 $name; $ms.WriteByte($value) }

function Write-LevelDat([string]$dir, [string]$name, [long]$lastPlayed, [int]$mode, [bool]$hardcore, [string]$version) {
    $ms = New-Nbt
    Add-Name $ms 10 ''
    Add-Name $ms 10 'Data'
    Add-String $ms 'LevelName' $name
    Add-Long $ms 'LastPlayed' $lastPlayed
    Add-Int $ms 'GameType' $mode
    Add-Byte $ms 'hardcore' ([byte]$(if ($hardcore) { 1 } else { 0 }))
    Add-Long $ms 'RandomSeed' ([long]$random.Next())
    Add-Name $ms 10 'Version'
    Add-String $ms 'Name' $version
    $ms.WriteByte(0)
    $ms.WriteByte(0)
    $ms.WriteByte(0)
    $raw = $ms.ToArray()
    New-Item -ItemType Directory -Force $dir | Out-Null
    $file = [IO.File]::Create((Join-Path $dir 'level.dat'))
    $gz = New-Object IO.Compression.GZipStream($file, [IO.Compression.CompressionMode]::Compress)
    $gz.Write($raw, 0, $raw.Length)
    $gz.Dispose()
    $file.Dispose()
}

# A small drawn icon for a world: a few flat bands, nothing from the game.
Add-Type -AssemblyName System.Drawing
function Write-WorldIcon([string]$dir, [int]$seed) {
    $bmp = New-Object Drawing.Bitmap 64, 64
    $r = New-Object Random $seed
    $sky = [Drawing.Color]::FromArgb(255, 90 + $r.Next(60), 140 + $r.Next(60), 200 + $r.Next(50))
    $ground = [Drawing.Color]::FromArgb(255, 60 + $r.Next(60), 110 + $r.Next(60), 50 + $r.Next(40))
    $deep = [Drawing.Color]::FromArgb(255, 80 + $r.Next(30), 70 + $r.Next(30), 60 + $r.Next(30))
    $horizon = 26 + $r.Next(14)
    for ($x = 0; $x -lt 64; $x++) {
        $h = $horizon + [int](4 * [Math]::Sin(($x + $seed) / 7.0))
        for ($y = 0; $y -lt 64; $y++) {
            $c = if ($y -lt $h) { $sky } elseif ($y -lt $h + 6) { $ground } else { $deep }
            $bmp.SetPixel($x, $y, $c)
        }
    }
    $bmp.Save((Join-Path $dir 'icon.png'), [Drawing.Imaging.ImageFormat]::Png)
    $bmp.Dispose()
}

function Get-Counts([string[]]$ids, [double]$scale) {
    $o = [ordered]@{}
    $i = 0
    foreach ($id in $ids) {
        $o[$id] = [long][Math]::Max(1, [Math]::Round($scale / [Math]::Pow($i + 1, 0.9) * (0.7 + $random.NextDouble() * 0.6)))
        $i++
    }
    return $o
}

$blocks = 'minecraft:stone', 'minecraft:deepslate', 'minecraft:dirt', 'minecraft:grass_block', 'minecraft:oak_log', 'minecraft:coal_ore',
    'minecraft:iron_ore', 'minecraft:deepslate_iron_ore', 'minecraft:sand', 'minecraft:gravel', 'minecraft:netherrack', 'minecraft:copper_ore',
    'minecraft:spruce_log', 'minecraft:andesite', 'minecraft:diorite', 'minecraft:granite', 'minecraft:deepslate_diamond_ore', 'minecraft:oak_leaves',
    'minecraft:tuff', 'minecraft:redstone_ore', 'minecraft:lapis_ore', 'minecraft:ancient_debris'
$placedBlocks = 'minecraft:cobblestone', 'minecraft:oak_planks', 'minecraft:torch', 'minecraft:stone_bricks', 'minecraft:glass', 'minecraft:dirt',
    'minecraft:cobbled_deepslate', 'minecraft:oak_stairs', 'minecraft:chest', 'minecraft:crafting_table', 'minecraft:furnace', 'minecraft:spruce_planks',
    'minecraft:lantern', 'minecraft:white_wool', 'minecraft:oak_slab'
$tools = 'minecraft:diamond_pickaxe', 'minecraft:iron_pickaxe', 'minecraft:netherite_sword', 'minecraft:bow', 'minecraft:cooked_beef', 'minecraft:bread',
    'minecraft:shield', 'minecraft:water_bucket', 'minecraft:ender_pearl'
$crafted = 'minecraft:torch', 'minecraft:oak_planks', 'minecraft:stick', 'minecraft:stone_bricks', 'minecraft:iron_ingot', 'minecraft:chest',
    'minecraft:furnace', 'minecraft:bread', 'minecraft:iron_pickaxe', 'minecraft:diamond_pickaxe', 'minecraft:bucket', 'minecraft:rail', 'minecraft:lantern'
$mobs = 'minecraft:zombie', 'minecraft:skeleton', 'minecraft:creeper', 'minecraft:spider', 'minecraft:enderman', 'minecraft:cow', 'minecraft:sheep',
    'minecraft:drowned', 'minecraft:witch', 'minecraft:pillager', 'minecraft:blaze', 'minecraft:wither_skeleton', 'minecraft:ender_dragon'
$killers = 'minecraft:creeper', 'minecraft:skeleton', 'minecraft:zombie', 'minecraft:drowned', 'minecraft:enderman', 'minecraft:witch'
$advancements = 'minecraft:story/root', 'minecraft:story/mine_stone', 'minecraft:story/upgrade_tools', 'minecraft:story/smelt_iron',
    'minecraft:story/obtain_armor', 'minecraft:story/lava_bucket', 'minecraft:story/iron_tools', 'minecraft:story/deflect_arrow',
    'minecraft:story/form_obsidian', 'minecraft:story/mine_diamond', 'minecraft:story/enter_the_nether', 'minecraft:story/shiny_gear',
    'minecraft:story/enchant_item', 'minecraft:story/cure_zombie_villager', 'minecraft:story/follow_ender_eye', 'minecraft:story/enter_the_end',
    'minecraft:nether/root', 'minecraft:nether/find_fortress', 'minecraft:nether/obtain_blaze_rod', 'minecraft:nether/brew_potion',
    'minecraft:end/root', 'minecraft:end/kill_dragon', 'minecraft:end/enter_end_gateway', 'minecraft:adventure/root', 'minecraft:adventure/kill_a_mob',
    'minecraft:adventure/trade', 'minecraft:adventure/sleep_in_bed', 'minecraft:adventure/shoot_arrow', 'minecraft:husbandry/root',
    'minecraft:husbandry/breed_an_animal', 'minecraft:husbandry/plant_seed', 'minecraft:husbandry/tame_an_animal', 'minecraft:husbandry/fishy_business'

function Write-WorldStats([string]$dir, [double]$scale, [int]$advCount, [long]$firstMs, [long]$lastMs, [string[]]$extraMined, [string[]]$extraUsed, [string]$extraWay) {
    $mined = Get-Counts ($blocks + $extraMined) (2400 * $scale)
    $used = Get-Counts ($placedBlocks + $tools + $extraUsed) (900 * $scale)
    # A mod's own placed blocks were mined back now and then.
    foreach ($id in $extraUsed) { if ($id -notmatch 'wrench|goggles') { $mined[$id] = [long](10 * $scale + 1) } }
    $playTicks = [long](20 * 3600 * 30 * $scale)
    $custom = [ordered]@{
        'minecraft:play_time' = $playTicks; 'minecraft:total_world_time' = [long]($playTicks * 1.05)
        'minecraft:walk_one_cm' = [long](180000000 * $scale); 'minecraft:sprint_one_cm' = [long](90000000 * $scale)
        'minecraft:crouch_one_cm' = [long](4000000 * $scale); 'minecraft:swim_one_cm' = [long](9000000 * $scale)
        'minecraft:fly_one_cm' = [long](20000000 * $scale); 'minecraft:aviate_one_cm' = [long](60000000 * $scale)
        'minecraft:boat_one_cm' = [long](12000000 * $scale); 'minecraft:horse_one_cm' = [long](3000000 * $scale)
        'minecraft:minecart_one_cm' = [long](2500000 * $scale); 'minecraft:climb_one_cm' = [long](900000 * $scale)
        'minecraft:fall_one_cm' = [long](8000000 * $scale); 'minecraft:jump' = [long](42000 * $scale)
        'minecraft:deaths' = [long](14 * $scale + 1); 'minecraft:mob_kills' = [long](820 * $scale); 'minecraft:player_kills' = 0
        'minecraft:damage_dealt' = [long](190000 * $scale); 'minecraft:damage_taken' = [long](52000 * $scale)
        'minecraft:sleep_in_bed' = [long](60 * $scale); 'minecraft:fish_caught' = [long](40 * $scale); 'minecraft:animals_bred' = [long](70 * $scale)
        'minecraft:traded_with_villager' = [long](55 * $scale); 'minecraft:enchant_item' = [long](30 * $scale); 'minecraft:open_chest' = [long](2600 * $scale)
        'minecraft:time_since_death' = 160000; 'minecraft:leave_game' = [long](90 * $scale)
    }
    if ($extraWay) { $custom[$extraWay] = [long](15000000 * $scale) }
    $stats = [ordered]@{
        'minecraft:mined' = $mined
        'minecraft:used' = $used
        'minecraft:crafted' = Get-Counts $crafted (500 * $scale)
        'minecraft:broken' = Get-Counts @('minecraft:iron_pickaxe', 'minecraft:stone_pickaxe', 'minecraft:bow') (6 * $scale + 1)
        'minecraft:picked_up' = Get-Counts ($blocks[0..8]) (2000 * $scale)
        'minecraft:dropped' = Get-Counts @('minecraft:dirt', 'minecraft:gravel', 'minecraft:rotten_flesh') (300 * $scale)
        'minecraft:killed' = Get-Counts $mobs (220 * $scale)
        'minecraft:killed_by' = Get-Counts $killers (4 * $scale + 1)
        'minecraft:custom' = $custom
    }
    Write-Json (Join-Path $dir "stats\$uuid.json") ([ordered]@{ stats = $stats; DataVersion = 3955 })

    $adv = [ordered]@{}
    $n = [Math]::Min($advCount, $advancements.Count)
    for ($i = 0; $i -lt $n; $i++) {
        $at = $firstMs + [long](($lastMs - $firstMs) * [Math]::Pow($i / [Math]::Max(1, $n - 1), 1.4))
        $when = [DateTimeOffset]::FromUnixTimeMilliseconds($at).ToLocalTime().ToString('yyyy-MM-dd HH:mm:ss zz00')
        $adv[$advancements[$i]] = [ordered]@{ criteria = [ordered]@{ done = $when }; done = $true }
    }
    $adv['minecraft:recipes/misc/torch'] = [ordered]@{ criteria = [ordered]@{ has = $now.ToString('yyyy-MM-dd HH:mm:ss zz00') }; done = $true }
    $adv['minecraft:adventure/adventuring_time'] = [ordered]@{ criteria = [ordered]@{ plains = $now.ToString('yyyy-MM-dd HH:mm:ss zz00') }; done = $false }
    $adv['DataVersion'] = 3955
    Write-Json (Join-Path $dir "advancements\$uuid.json") $adv
}

function Write-Instance([string]$id, [string]$name, [string]$icon, [string]$mc, $loader, [long]$lastLaunch, [long]$seconds) {
    $quoted = '"' + $name + '"'
    Write-Text (Join-Path $instances "$id\instance.cfg") ("[General]`nConfigVersion=1.3`nInstanceType=OneSix`nname=$quoted`niconKey=$icon`nlastLaunchTime=$lastLaunch`ntotalTimePlayed=$seconds`n")
    $components = @([ordered]@{ cachedName = 'Minecraft'; cachedVersion = $mc; important = $true; uid = 'net.minecraft'; version = $mc })
    if ($loader) {
        $components += [ordered]@{ cachedName = $loader.name; cachedVersion = $loader.version; uid = $loader.uid; version = $loader.version }
    }
    Write-Text (Join-Path $instances "$id\mmc-pack.json") ((@{ components = $components; formatVersion = 1 } | ConvertTo-Json -Depth 6) + "`n")
    New-Item -ItemType Directory -Force (Join-Path $instances "$id\minecraft") | Out-Null
}

$forge = @{ uid = 'net.minecraftforge'; name = 'Forge'; version = '47.3.0' }
$fabric = @{ uid = 'net.fabricmc.fabric-loader'; name = 'Fabric Loader'; version = '0.16.10' }
$neo = @{ uid = 'net.neoforged'; name = 'NeoForge'; version = '21.1.172' }
$legacyForge = @{ uid = 'net.minecraftforge'; name = 'Forge'; version = '14.23.5.2860' }

# id, name, icon, mc, loader, the share of the play, and how the play is spread
$kinds = @(
    @{ id = 'stats-create'; name = 'Create: Above and Beyond'; icon = 'gear'; mc = '1.20.1'; loader = $forge; loaderKey = 'forge'; share = 0.42; from = 200; to = 0 },
    @{ id = 'stats-vanilla'; name = 'Vanilla survival'; icon = 'grass'; mc = '1.21.4'; loader = $null; loaderKey = ''; share = 0.26; from = 270; to = 3 },
    @{ id = 'stats-cobble'; name = 'Cobblemon'; icon = 'fox'; mc = '1.21.1'; loader = $fabric; loaderKey = 'fabric'; share = 0.16; from = 120; to = 1 },
    @{ id = 'stats-atm'; name = 'All the Mods 10'; icon = 'diamond'; mc = '1.21.1'; loader = $neo; loaderKey = 'neoforge'; share = 0.10; from = 60; to = 9 },
    @{ id = 'stats-legacy'; name = 'Old school 1.12'; icon = 'stone'; mc = '1.12.2'; loader = $legacyForge; loaderKey = 'forge'; share = 0.06; from = 270; to = 150 },
    @{ id = 'stats-fresh'; name = 'Fresh pack'; icon = 'bee'; mc = '1.21.4'; loader = $fabric; loaderKey = 'fabric'; share = 0; from = 0; to = 0 }
)

# ---- the play history
$sessions = New-Object System.Collections.ArrayList
$totals = @{}
$last = @{}
if (-not $Empty) {
    $today = $now.Date
    for ($d = 270; $d -ge 0; $d--) {
        $day = $today.AddDays(-$d)
        $weekend = $day.DayOfWeek -eq 'Saturday' -or $day.DayOfWeek -eq 'Sunday'
        # Played most days lately, on and off before; the last nine days in a row.
        $chance = if ($d -le 8) { 1.0 } elseif ($d -lt 60) { 0.7 } else { 0.45 }
        if ($weekend) { $chance = [Math]::Min(1.0, $chance + 0.25) }
        if ($random.NextDouble() -gt $chance) { continue }
        $games = if ($weekend) { 1 + $random.Next(3) } else { 1 + $random.Next(2) }
        for ($g = 0; $g -lt $games; $g++) {
            # Which instance, by share, among the ones played around then.
            $pick = $null
            $roll = $random.NextDouble()
            $acc = 0
            $live = @($kinds | Where-Object { $_.share -gt 0 -and $d -le $_.from -and $d -ge $_.to })
            if ($live.Count -eq 0) { continue }
            $sum = 0.0
            foreach ($k in $live) { $sum += $k.share }
            foreach ($k in $live) { $acc += $k.share / $sum; if ($roll -le $acc) { $pick = $k; break } }
            if (-not $pick) { $pick = $live[-1] }
            $hour = if ($weekend) { 10 + $random.Next(12) } else { 18 + $random.Next(5) }
            $start = $day.AddHours($hour).AddMinutes($random.Next(60))
            if ($d -eq 0) { $start = $day.AddHours([Math]::Max(0, [Math]::Min($now.Hour - 2, 9))).AddMinutes(10) }
            $minutes = if ($weekend) { 40 + $random.Next(200) } else { 20 + $random.Next(110) }
            $startMs = ([DateTimeOffset]$start).ToUnixTimeMilliseconds()
            if ($startMs + $minutes * 60000 -gt $nowMs) { $minutes = [Math]::Max(5, [int](($nowMs - $startMs) / 60000) - 1) }
            $ended = 'closed'
            $r = $random.NextDouble()
            if ($pick.id -eq 'stats-create' -and $r -lt 0.07) { $ended = 'crashed' }
            elseif ($pick.id -eq 'stats-atm' -and $r -lt 0.15) { $ended = 'crashed' }
            elseif ($r -lt 0.03) { $ended = 'killed' }
            $s = [ordered]@{ id = $pick.id; start = $startMs; seconds = $minutes * 60 }
            # The older sessions were written before Portal noted how a game ended.
            if ($d -le 120) {
                $s.ended = $ended
                $s.mc = $pick.mc
                if ($pick.loaderKey) { $s.loader = $pick.loaderKey }
            }
            [void]$sessions.Add($s)
            $totals[$pick.id] = [long]$totals[$pick.id] + $minutes * 60
            $last[$pick.id] = [Math]::Max([long]$last[$pick.id], $startMs + $minutes * 60000)
        }
    }
    # The very long one, on a Saturday two months back.
    $longStart = ([DateTimeOffset]$today.AddDays(-58 - [int]$today.AddDays(-58).DayOfWeek + 6).AddHours(11)).ToUnixTimeMilliseconds()
    [void]$sessions.Add([ordered]@{ id = 'stats-create'; start = $longStart; seconds = 7 * 3600 + 40 * 60; ended = 'closed'; mc = '1.20.1'; loader = 'forge' })
    $totals['stats-create'] = [long]$totals['stats-create'] + 7 * 3600 + 40 * 60
}
$sorted = @($sessions | Sort-Object { $_.start })
Write-Json (Join-Path $Out 'portal-sessions.json') ([ordered]@{ formatVersion = 1; sessions = $sorted })

# ---- the instances, their worlds, servers, mods and launches
foreach ($k in $kinds) {
    # The instance's own counter goes back before the history did.
    $lifetime = [long]$totals[$k.id] + $(if ($k.id -eq 'stats-legacy') { 140 * 3600 } elseif ($k.share -gt 0) { 6 * 3600 } else { 0 })
    if ($Empty) { $lifetime = 0 }
    Write-Instance $k.id $k.name $k.icon $k.mc $k.loader ([long]$last[$k.id]) $lifetime
}

if (-not $Empty) {
    $game = { param($id) Join-Path $instances "$id\minecraft" }
    $day = 86400000L

    # Create: a big survival world with the mod's own blocks and its own way of moving, and a creative one.
    $g = & $game 'stats-create'
    $w = Join-Path $g 'saves\Brass works'
    Write-LevelDat $w 'Brass works' ($nowMs - 2 * 3600000) 0 $false '1.20.1'
    Write-WorldIcon $w 3
    Write-WorldStats $w 3.2 30 ($nowMs - 190 * $day) ($nowMs - 1 * $day) @('create:zinc_ore', 'create:deepslate_zinc_ore', 'create:scoria') @('create:cogwheel', 'create:shaft', 'create:andesite_casing', 'create:mechanical_press', 'create:belt_connector', 'create:wrench', 'create:goggles') 'create:train_one_cm'
    $w = Join-Path $g 'saves\Creative test'
    Write-LevelDat $w 'Creative test' ($nowMs - 40 * $day) 1 $false '1.20.1'
    Write-WorldStats $w 0.15 4 ($nowMs - 80 * $day) ($nowMs - 40 * $day) @() @('create:cogwheel', 'create:fluid_pipe') $null

    # Vanilla: the home world with years of numbers, an island, one damaged world, and a server.
    $g = & $game 'stats-vanilla'
    $w = Join-Path $g 'saves\Home'
    Write-LevelDat $w 'Home' ($nowMs - 3 * $day) 0 $false '1.21.4'
    Write-WorldIcon $w 7
    Write-WorldStats $w 9.5 33 ($nowMs - 260 * $day) ($nowMs - 4 * $day) @() @() $null
    $w = Join-Path $g 'saves\Island'
    Write-LevelDat $w 'Island' ($nowMs - 20 * $day) 0 $false '1.21.4'
    Write-WorldIcon $w 12
    Write-WorldStats $w 0.6 9 ($nowMs - 30 * $day) ($nowMs - 20 * $day) @() @() $null
    $w = Join-Path $g 'saves\Broken'
    Write-LevelDat $w 'Broken' ($nowMs - 90 * $day) 0 $false '1.21.4'
    Write-Text (Join-Path $w "stats\$uuid.json") '{"stats":{"minecraft:mined":{"minecraft:sto'
    $server = [ordered]@{
        v = 1; kind = 'server'; uuid = $uuid; host = 'play.blockfield.net:25565'; at = $nowMs - 6 * $day
        stats = [ordered]@{
            'minecraft:mined' = Get-Counts ($blocks[0..10]) 900
            'minecraft:used' = Get-Counts ($placedBlocks[0..8]) 400
            'minecraft:killed' = Get-Counts ($mobs[0..5]) 60
            'minecraft:killed_by' = Get-Counts ($killers[0..2]) 3
            'minecraft:custom' = [ordered]@{ 'minecraft:play_time' = 20 * 3600 * 14; 'minecraft:walk_one_cm' = 52000000; 'minecraft:sprint_one_cm' = 21000000; 'minecraft:deaths' = 6; 'minecraft:mob_kills' = 140; 'minecraft:jump' = 9000 }
        }
        advancements = [ordered]@{ 'minecraft:story/mine_stone' = $nowMs - 40 * $day; 'minecraft:story/smelt_iron' = $nowMs - 38 * $day; 'minecraft:adventure/trade' = $nowMs - 12 * $day }
    }
    Write-Json (Join-Path $g '.portal\stats\server-3f9a1c.json') $server
    $realm = [ordered]@{ v = 1; kind = 'realms'; uuid = $uuid; at = $nowMs - 30 * $day
        stats = [ordered]@{ 'minecraft:mined' = Get-Counts ($blocks[0..5]) 300; 'minecraft:custom' = [ordered]@{ 'minecraft:play_time' = 20 * 3600 * 5; 'minecraft:walk_one_cm' = 9000000 } }
        advancements = [ordered]@{} }
    Write-Json (Join-Path $g '.portal\stats\realms-88213.json') $realm

    # Cobblemon: the mod's own namespace in the mobs and the blocks.
    $g = & $game 'stats-cobble'
    $w = Join-Path $g 'saves\Kanto'
    Write-LevelDat $w 'Kanto' ($nowMs - 1 * $day) 0 $false '1.21.1'
    Write-WorldIcon $w 21
    Write-WorldStats $w 1.4 18 ($nowMs - 110 * $day) ($nowMs - 2 * $day) @('cobblemon:apricorn_log', 'cobblemon:tumblestone_ore') @('cobblemon:pc', 'cobblemon:healing_machine', 'cobblemon:poke_ball') $null

    # All the Mods: hardcore.
    $g = & $game 'stats-atm'
    $w = Join-Path $g 'saves\One life'
    Write-LevelDat $w 'One life' ($nowMs - 9 * $day) 0 $true '1.21.1'
    Write-WorldIcon $w 33
    Write-WorldStats $w 0.8 12 ($nowMs - 55 * $day) ($nowMs - 10 * $day) @('allthemodium:allthemodium_ore') @('mekanism:digital_miner', 'ae2:controller') $null

    # 1.12: the flat statistics file of before 1.13, and no advancements file.
    $g = & $game 'stats-legacy'
    $w = Join-Path $g 'saves\Old world'
    Write-LevelDat $w 'Old world' ($nowMs - 150 * $day) 0 $false '1.12.2'
    $flat = [ordered]@{
        'stat.playOneMinute' = 20 * 3600 * 160; 'stat.walkOneCm' = 410000000; 'stat.sprintOneCm' = 120000000; 'stat.boatOneCm' = 30000000
        'stat.deaths' = 41; 'stat.mobKills' = 2300; 'stat.jump' = 120000
        'stat.mineBlock.minecraft.stone' = 51000; 'stat.mineBlock.minecraft.dirt' = 12000; 'stat.mineBlock.minecraft.log' = 4000
        'stat.useItem.minecraft.cobblestone' = 21000; 'stat.useItem.minecraft.planks' = 9000; 'stat.useItem.minecraft.torch' = 3000
        'stat.craftItem.minecraft.torch' = 3400; 'stat.craftItem.minecraft.planks' = 9800
        'stat.killEntity.Zombie' = 800; 'stat.killEntity.Skeleton' = 640; 'stat.killEntity.Creeper' = 300; 'stat.entityKilledBy.Creeper' = 12
        'achievement.openInventory' = 1
    }
    Write-Json (Join-Path $w "stats\$uuid.json") $flat

    # Mods that came in over time, and two clean sets of them.
    $mods = Join-Path (& $game 'stats-create') 'mods'
    New-Item -ItemType Directory -Force $mods | Out-Null
    $names = @('create', 'jei', 'flywheel', 'kubejs', 'rhino', 'architectury', 'cloth_config', 'farmers_delight', 'create_crafts', 'supplementaries',
        'moonlight', 'quark', 'zeta', 'jade', 'appleskin', 'waystones', 'balm', 'ftb_quests', 'ftb_library', 'ftb_teams', 'sophisticated_backpacks',
        'sophisticated_core', 'create_enchantment_industry', 'createaddition', 'mekanism', 'iron_chests', 'storage_drawers', 'xaero_minimap', 'xaero_worldmap', 'embeddium')
    $i = 0
    foreach ($m in $names) {
        $f = Join-Path $mods "$m-1.0.$i.jar"
        # Each file its own bytes: the launcher keeps one copy of identical files, and they would share one date.
        [IO.File]::WriteAllBytes($f, $utf8.GetBytes("stand-in for $m"))
        $born = $now.AddDays(-200 + [Math]::Floor([Math]::Pow($i / $names.Count, 1.6) * 195)).LocalDateTime
        [IO.File]::SetCreationTime($f, $born)
        [IO.File]::SetLastWriteTime($f, $born)
        $i++
    }
    $sets = Join-Path $instances 'stats-create\backups\good-sets'
    function Get-Set([int]$upTo, [string]$changed) {
        $list = @()
        for ($j = 0; $j -lt $upTo; $j++) {
            $v = if ($names[$j] -eq $changed) { '1.1.0' } else { '1.0.0' }
            $list += [ordered]@{ key = $names[$j]; name = ((Get-Culture).TextInfo.ToTitleCase($names[$j].Replace('_', ' '))); version = $v; file = "$($names[$j]).jar"; enabled = $true }
        }
        return $list
    }
    Write-Json (Join-Path $sets 'set-1\set.json') ([ordered]@{ formatVersion = 1; id = 'set-1'; when = $nowMs - 21 * $day; reason = 'closed'; mods = (Get-Set 26 '') })
    Write-Json (Join-Path $sets 'set-2\set.json') ([ordered]@{ formatVersion = 1; id = 'set-2'; when = $nowMs - 4 * $day; reason = 'closed'; mods = (Get-Set 30 'create') })

    # Launches Portal Runtime timed: getting quicker.
    $launches = @()
    for ($j = 0; $j -lt 10; $j++) {
        $when = $now.AddDays(-30 + $j * 3).ToString('yyyy-MM-ddTHH:mm:ss.fffzzz')
        $launches += [ordered]@{ when = $when; totalMillis = [long](92000 - $j * 4800 + $random.Next(6000)); complete = $true; gateWaitMillis = 0; phases = [ordered]@{}; label = '' }
    }
    Write-Json (Join-Path $Out 'portal\launches\launches-stats-create.json') ([ordered]@{ formatVersion = 1; launches = $launches })
}

# ---- many worlds of many instances, for timing
if ($Large -and -not $Empty) {
    $gen = @(Get-ChildItem -LiteralPath $instances -Directory | Where-Object { $_.Name -like 'gen-*' })
    $k = 0
    foreach ($inst in $gen) {
        $g = Join-Path $inst.FullName 'minecraft'
        $worlds = if ($k % 10 -eq 0) { 12 } elseif ($k % 3 -eq 0) { 3 } else { 1 }
        for ($j = 0; $j -lt $worlds; $j++) {
            $w = Join-Path $g "saves\World $j"
            Write-LevelDat $w "World $j" ($nowMs - [long]$random.Next(1, 300) * 86400000L) 0 $false '1.21.1'
            Write-WorldStats $w (0.5 + $random.NextDouble() * 4) 20 ($nowMs - 200 * 86400000L) ($nowMs - 86400000L) @() @() $null
        }
        # Every tenth: a modpack's worth of blocks, two thousand of them.
        if ($k % 10 -eq 0) {
            $w = Join-Path $g 'saves\World 0'
            $file = Join-Path $w "stats\$uuid.json"
            $big = Get-Content -Raw $file | ConvertFrom-Json
            $mined = [ordered]@{}
            for ($b = 0; $b -lt 2000; $b++) { $mined["bigpack:block_$b"] = 1 + $random.Next(5000) }
            $big.stats.'minecraft:mined' = $mined
            Write-Json $file $big
        }
        $k++
    }
    # Sessions for the generated ones too, so the global charts have hundreds to rank.
    $doc = Get-Content -Raw (Join-Path $Out 'portal-sessions.json') | ConvertFrom-Json
    $more = New-Object System.Collections.ArrayList
    foreach ($s in $doc.sessions) { [void]$more.Add($s) }
    for ($j = 0; $j -lt 3000; $j++) {
        $inst = $gen[$random.Next($gen.Count)].Name
        $start = $nowMs - [long]$random.Next(1, 390) * 86400000L - $random.Next(86400000)
        [void]$more.Add([ordered]@{ id = $inst; start = $start; seconds = 600 + $random.Next(7200); ended = 'closed'; mc = '1.21.1' })
    }
    Write-Json (Join-Path $Out 'portal-sessions.json') ([ordered]@{ formatVersion = 1; sessions = @($more | Sort-Object { $_.start }) })
}

"Statistics fixture in $Out"
"  sessions: $($sorted.Count)$(if ($Large) { ' (and 3000 more for the generated instances)' })"
