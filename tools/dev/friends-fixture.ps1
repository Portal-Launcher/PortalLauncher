# SPDX-License-Identifier: GPL-3.0-only
# Dresses a fixture made by make-fixture.ps1 for the friends page. The fixture has
# no Modrinth session and must never get one, so this writes down what Modrinth
# would answer for a made-up account, in the shapes its services use, for the
# launcher's scripted runs to replay (lab command "friends", what "replay").
# Nothing here talks to Modrinth and no token is written anywhere.
#
#   tools\dev\friends-fixture.ps1 -Fixture C:\temp\fixture
#
# It makes one instance a pack the account owns (version 3, with changes that
# were not pushed) and another a pack it joined (version 7, with version 8
# waiting), and writes the replies to <fixture>\friends-replies:
#   real       twelve friends (one a deleted account), two requests, one sent, one pack invite,
#              two packs, and Minecraft players for eight of them (see below)
#   newcomer   no friends yet, requests waiting
#   none       signed in, nobody there
# (A list of any length comes from the launcher itself: dataset "many".)
param(
    [Parameter(Mandatory = $true)][string]$Fixture
)

$ErrorActionPreference = 'Stop'
$utf8 = New-Object Text.UTF8Encoding $false
$Fixture = [IO.Path]::GetFullPath($Fixture).TrimEnd('\')
if (-not (Test-Path (Join-Path $Fixture '.portal-fixture'))) {
    throw "$Fixture was not made by make-fixture.ps1. Refusing to touch it."
}

function Write-Json([string]$path, $value) {
    $dir = Split-Path $path -Parent
    if (-not (Test-Path -LiteralPath $dir)) { New-Item -ItemType Directory -Force $dir | Out-Null }
    [IO.File]::WriteAllText($path, ((ConvertTo-Json -InputObject $value -Depth 12) + "`n"), $utf8)
}

function Get-InstanceName([string]$dir) {
    $line = Get-Content -LiteralPath (Join-Path $dir 'instance.cfg') | Where-Object { $_ -match '^name=' } | Select-Object -First 1
    if (-not $line) { return (Split-Path $dir -Leaf) }
    return ($line.Substring(5).Trim().Trim('"'))
}

function Get-GameDir([string]$dir) {
    foreach ($game in 'minecraft', '.minecraft') {
        if (Test-Path -LiteralPath (Join-Path $dir $game)) { return (Join-Path $dir $game) }
    }
    $made = Join-Path $dir 'minecraft'
    New-Item -ItemType Directory -Force $made | Out-Null
    return $made
}

function Get-Sha1([string]$path) {
    (Get-FileHash -LiteralPath $path -Algorithm SHA1).Hash.ToLower()
}

function Iso([double]$hoursAgo) {
    [DateTime]::UtcNow.AddHours(-$hoursAgo).ToString('yyyy-MM-ddTHH:mm:ss.fffZ')
}

function Ms([double]$hoursAgo) {
    [long]([DateTimeOffset]::UtcNow.AddHours(-$hoursAgo).ToUnixTimeMilliseconds())
}

# "sodium-fabric-0.6.9+mc1.21.1.jar" reads as "Sodium Fabric": the name up to the first number.
function Get-Title([string]$file) {
    $stem = [IO.Path]::GetFileNameWithoutExtension($file)
    $words = @()
    foreach ($word in ($stem -split '[-_ +]')) {
        if ($word -match '^\d' -or $word -match '^(mc|v)\d') { break }
        if ($word.Length -gt 0) { $words += ($word.Substring(0, 1).ToUpper() + $word.Substring(1)) }
    }
    if ($words.Count -eq 0) { return $stem }
    return ($words -join ' ')
}

function Get-Number([string]$file) {
    $m = [regex]::Match([IO.Path]::GetFileNameWithoutExtension($file), '\d+(\.\d+)+')
    if ($m.Success) { return $m.Value }
    return '1.0.0'
}

$instances = @(Get-ChildItem -LiteralPath (Join-Path $Fixture 'instances') -Directory |
    Where-Object { -not $_.Name.StartsWith('.') -and (Test-Path -LiteralPath (Join-Path $_.FullName 'instance.cfg')) } | Sort-Object Name)
if ($instances.Count -lt 2) { throw 'The fixture needs at least two instances.' }

# The pack this account owns: the instance make-fixture.ps1 -Content gave an attachment, else the first one.
$ownerDir = $instances | Where-Object { Test-Path -LiteralPath (Join-Path $_.FullName 'shared-instance.json') } | Select-Object -First 1
if (-not $ownerDir) { $ownerDir = $instances[0] }
$memberDir = $instances | Where-Object { $_.FullName -ne $ownerDir.FullName } | Select-Object -First 1
$ownerName = Get-InstanceName $ownerDir.FullName
$memberName = Get-InstanceName $memberDir.FullName
$ownerGame = Get-GameDir $ownerDir.FullName
$memberGame = Get-GameDir $memberDir.FullName

$me = 'FxMe0001'
$people = [ordered]@{
    u1  = @('FxNova01', 'Novaa', 'face-01.png')
    u2  = @('FxKelp02', 'KelpForest', 'face-03.png')
    u3  = @('FxBrik03', 'brickmason_', 'face-08.png')
    u4  = @('FxWren04', 'Wren', $null)
    u5  = @('FxLong05', 'an_extremely_long_username_here', 'face-14.png')
    u6  = @('FxDusk06', 'Dusk', 'face-10.png')
    u7  = @('FxPim007', 'Pim', 'face-12.png')
    u8  = @('FxJuni08', 'Juniper', 'face-06.png')
    u9  = @('FxOak009', 'oak_and_iron', $null)
    u10 = @('FxMoss10', 'Mossback', 'face-19.png')
    u11 = @('FxPota11', 'TheRealPotatoKing', 'face-21.png')
    u12 = @('FxQ00012', 'q', $null)
    u13 = @('FxSalt13', 'saltmarsh_dev', $null)
    u14 = @('FxHalc14', 'Halcyon', 'face-16.png')
    # People Modrinth knows who are nobody's friend yet, for adding.
    d1  = @('FxJell21', 'jellysquid3', 'face-05.png')
    d2  = @('FxModm22', 'modmuss50', 'face-07.png')
    d3  = @('FxPros23', 'Prospector', $null)
}
function Id([string]$key) { $people[$key][0] }

$users = @([ordered]@{ id = $me; username = 'FixturePlayer'; avatar_url = 'face-05.png' })
foreach ($key in $people.Keys) {
    $users += [ordered]@{ id = $people[$key][0]; username = $people[$key][1]; avatar_url = $people[$key][2] }
}

# GET /v3/friends. "id" is who the request went to and "friend_id" is who sent it.
function Friendship([string]$to, [string]$from, [bool]$accepted, [double]$hoursAgo) {
    [ordered]@{ id = $to; friend_id = $from; accepted = $accepted; created = (Iso $hoursAgo) }
}
$friends = @()
$n = 0
foreach ($key in 'u1', 'u2', 'u3', 'u4', 'u5', 'u6', 'u8', 'u9', 'u10', 'u11', 'u12') {
    # Some of them asked this account, some were asked by it; accepted either way.
    if ($n % 2 -eq 0) { $friends += (Friendship $me (Id $key) $true (900 + $n * 40)) } else { $friends += (Friendship (Id $key) $me $true (900 + $n * 40)) }
    $n++
}
# A friend whose Modrinth account was deleted: still on the list, and nobody Modrinth will name.
$friends += (Friendship $me 'FxGone15' $true 2200)
$requests = @(
    (Friendship $me (Id 'u7') $false 5),
    (Friendship $me (Id 'u13') $false 49),
    (Friendship (Id 'u14') $me $false 20)
)

# --- The pack this account owns --------------------------------------------------------------
$ownerPack = 'FixtureShare01'
$ownerMods = @()
$modsDir = Join-Path $ownerGame 'mods'
if (Test-Path -LiteralPath $modsDir) {
    $ownerMods = @(Get-ChildItem -LiteralPath $modsDir -File | Where-Object { $_.Name -like '*.jar' } | Sort-Object Name)
}
# The first few are mods Modrinth recognises by their hash; the rest would be uploaded.
$versions = @()
$projects = @()
$fileMap = [ordered]@{}
$snapshot = @()
$i = 0
foreach ($mod in $ownerMods) {
    $sha1 = Get-Sha1 $mod.FullName
    $entry = [ordered]@{ rel = "mods/$($mod.Name)"; sha1 = $sha1; size = $mod.Length; source = 'external'; projectId = ''; name = [IO.Path]::GetFileNameWithoutExtension($mod.Name); version = '' }
    if ($i -lt 6) {
        $projectId = 'PFixOwn{0:d2}' -f $i
        $versionId = 'VFixOwn{0:d2}' -f $i
        $title = Get-Title $mod.Name
        $number = Get-Number $mod.Name
        $version = [ordered]@{
            id = $versionId; project_id = $projectId; name = "$title $number"; version_number = $number
            files = @([ordered]@{ filename = $mod.Name; primary = $true; size = $mod.Length; hashes = [ordered]@{ sha1 = $sha1 } })
        }
        $versions += $version
        $projects += [ordered]@{ id = $projectId; title = $title }
        $fileMap[$sha1] = $version
        $entry.source = "modrinth:$versionId"
        $entry.projectId = $projectId
        $entry.name = $title
        $entry.version = $number
    }
    $snapshot += $entry
    $i++
}
# What was pushed as version 3 differs from what is there now: one mod was added since, one was
# updated, and one that was shared then is gone.
if ($snapshot.Count -ge 3) {
    $snapshot = @($snapshot | Select-Object -First ($snapshot.Count - 1))
    $snapshot[0].sha1 = '0000000000000000000000000000000000000001'
    $snapshot[0].source = 'modrinth:VFixOwnOld'
    $snapshot[0].version = '0.9.0'
}
$snapshot += [ordered]@{ rel = 'mods/old-minimap-25.2.0.jar'; sha1 = '0000000000000000000000000000000000000002'; size = 913408; source = 'external'; projectId = ''; name = 'old-minimap-25.2.0'; version = '' }

$ownerShare = Join-Path $ownerDir.FullName 'shared-instance.json'
if (Test-Path -LiteralPath $ownerShare) {
    $attachment = Get-Content -LiteralPath $ownerShare -Raw | ConvertFrom-Json
} else {
    $attachment = [pscustomobject]@{
        id = $ownerPack; role = 'owner'; appliedVersion = 3; configSpec = ''; lastPushSignature = 'fixture'
        iconSha1 = ''; iconCheckedAt = 0; autoPush = $false; quickFingerprint = '0123456789abcdef0123456789abcdef01234567'
        lastPushEnvironment = ''; lastChangeLog = @(); lastChangeVersion = -1; lastInviteLink = ''
        managedFiles = @(); managedConfigs = @(); optionalProjects = @(); optionalFiles = @(); disabledOptional = @()
        sharedServers = @([ordered]@{ name = 'Fixture SMP'; ip = 'play.fixture.test' })
    }
}
$attachment.id = $ownerPack
$attachment.lastInviteLink = 'https://modrinth.com/share/FixLink01'
Write-Json $ownerShare $attachment
Write-Json (Join-Path $ownerDir.FullName 'portal-share.json') ([ordered]@{
        format = 1; link = 'https://modrinth.com/share/FixLink01'; linkMadeAt = (Ms 72); linkDays = 7; linkMaxUses = 10
        lastPushAt = (Ms 74); snapshotVersion = 3; snapshot = @($snapshot)
    })

# --- The pack this account joined ------------------------------------------------------------
$memberPack = 'FixtureJoin02'
$memberMods = Join-Path $memberGame 'mods'
New-Item -ItemType Directory -Force $memberMods | Out-Null
# One real file, so switching the optional mod off and on has something to rename.
$voice = 'simple-voice-chat-2.5.26.jar'
if (-not (Test-Path -LiteralPath (Join-Path $memberMods $voice)) -and -not (Test-Path -LiteralPath (Join-Path $memberMods "$voice.disabled"))) {
    [IO.File]::WriteAllBytes((Join-Path $memberMods $voice), [byte[]](80, 75, 5, 6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0))
}
$joined = @(
    @('PFixCreate', 'Create', 'VFixCre604', '6.0.4', 'create-1.21.1-6.0.4.jar'),
    @('PFixLithium', 'Lithium', 'VFixLit143', '0.14.3', 'lithium-fabric-0.14.3.jar'),
    @('PFixXaeroMap', "Xaero's World Map", 'VFixXae139', '1.39.2', 'XaerosWorldMap_1.39.2.jar'),
    @('PFixJade', 'Jade', 'VFixJad159', '15.9.2', 'Jade-1.21.1-15.9.2.jar'),
    @('PFixVoice', 'Simple Voice Chat', 'VFixVoi252', '2.5.26', $voice)
)
$newer = @(
    @('PFixCreate', 'Create', 'VFixCre606', '6.0.6', 'create-1.21.1-6.0.6.jar'),
    @('PFixLithium', 'Lithium', 'VFixLit148', '0.14.8', 'lithium-fabric-0.14.8.jar'),
    @('PFixFarmers', "Farmer's Delight", 'VFixFar127', '1.2.7', 'FarmersDelight-1.21.1-1.2.7.jar'),
    @('PFixDeco', 'Create Deco', 'VFixDec202', '2.0.2', 'createdeco-2.0.2.jar')
)
$managed = @()
foreach ($mod in $joined) {
    $entry = [ordered]@{ rel = "mods/$($mod[4])"; sha1 = ''; size = -1; source = "modrinth:$($mod[2])" }
    if ($mod[0] -eq 'PFixVoice') { $entry['optionalKey'] = 'PFixVoice' }
    $managed += $entry
}
$managed += [ordered]@{ rel = 'mods/bliss-server-tweaks-1.3.jar'; sha1 = ''; size = 301000; source = 'external' }
foreach ($mod in ($joined + $newer)) {
    if ($projects | Where-Object { $_.id -eq $mod[0] }) { } else { $projects += [ordered]@{ id = $mod[0]; title = $mod[1] } }
    $versions += [ordered]@{
        id = $mod[2]; project_id = $mod[0]; name = "$($mod[1]) $($mod[3])"; version_number = $mod[3]
        files = @([ordered]@{ filename = $mod[4]; primary = $true; size = 1000000; hashes = [ordered]@{ sha1 = '' } })
    }
}
Write-Json (Join-Path $memberDir.FullName 'shared-instance.json') ([ordered]@{
        id = $memberPack; role = 'member'; appliedVersion = 7; configSpec = ''; lastPushSignature = ''
        iconSha1 = ''; iconCheckedAt = 0; autoPush = $false; quickFingerprint = ''; lastPushEnvironment = ''
        lastChangeLog = @('Updated: Create 6.0.4', 'Added: Jade 15.9.2', 'Removed: old-hud-1.2.jar'); lastChangeVersion = 7; lastInviteLink = ''
        managedFiles = @($managed); managedConfigs = @(); optionalProjects = @('PFixVoice'); optionalFiles = @(); disabledOptional = @()
        sharedServers = @([ordered]@{ name = 'BlissSMP'; ip = 'play.bliss.test' })
    })

# --- What the services answer ----------------------------------------------------------------
$packs = [ordered]@{}
$packs[$ownerPack] = [ordered]@{
    members = [ordered]@{ users = @(@{ id = $me }, @{ id = (Id 'u1') }, @{ id = (Id 'u2') }, @{ id = (Id 'u3') }, @{ id = (Id 'u4') }) }
    version = [ordered]@{ version = 3; ready = $true; game_version = '1.21.1'; loader = 'fabric'; loader_version = '0.16.10'; modrinth_ids = @(); external_files = @() }
    info    = [ordered]@{ name = $ownerName }
}
$packs[$memberPack] = [ordered]@{
    members = [ordered]@{ owner_id = (Id 'u2'); users = @(@{ id = (Id 'u2') }, @{ id = $me }, @{ id = (Id 'u1') }, @{ id = (Id 'u10') }, @{ id = (Id 'u6') }) }
    version = [ordered]@{
        version = 8; ready = $true; game_version = '1.21.1'; loader = 'fabric'; loader_version = '0.16.10'; created = (Iso 2)
        modrinth_ids = @('VFixCre606', 'VFixLit148', 'VFixJad159', 'VFixVoi252', 'VFixFar127', 'VFixDec202')
        external_files = @(
            [ordered]@{ file_name = 'bliss-server-tweaks-1.4.jar'; file_type = 'mod'; file_size = 317440; url = 'https://example.invalid/tweaks' },
            [ordered]@{ file_name = 'blisssmp-spawn-pack.zip'; file_type = 'resourcepack'; file_size = 24536678; url = 'https://example.invalid/spawn' },
            [ordered]@{ file_name = 'configs.zip'; file_type = 'configs'; file_size = 88000; url = 'https://example.invalid/configs' },
            [ordered]@{ file_name = 'portal-share-meta.json'; file_type = 'mod'; file_size = 180; url = 'https://example.invalid/meta' }
        )
    }
    info    = [ordered]@{ name = $memberName }
}
# A pack this account was invited to, and one that comes by a link.
foreach ($extra in @(@('FixtureInvite03', 'Skyblock but cursed', 'u1'), @('FixtureLink04', 'Cobblemon with the crew', 'u2'))) {
    $packs[$extra[0]] = [ordered]@{
        members = [ordered]@{ owner_id = (Id $extra[2]); users = @(@{ id = (Id $extra[2]) }, @{ id = (Id 'u8') }) }
        version = [ordered]@{ version = 3; ready = $true; game_version = '1.21.1'; loader = 'fabric'; loader_version = '0.16.10'; modrinth_ids = @('VFixCre606', 'VFixJad159'); external_files = @() }
        info    = [ordered]@{ name = $extra[1] }
    }
}
$notifications = @(
    [ordered]@{ id = 'FxNote01'; created = (Iso 2); read = $false; body = [ordered]@{ type = 'shared_instance_invite'; shared_instance_id = 'FixtureInvite03'; shared_instance_name = 'Skyblock but cursed' } },
    # Something else in the inbox, which is not an invite and must not show as one.
    [ordered]@{ id = 'FxNote02'; created = (Iso 30); read = $true; body = [ordered]@{ type = 'project_update'; project_id = 'PFixCreate' } }
)
$invites = [ordered]@{ FixLinkCob4 = [ordered]@{ instance_id = 'FixtureLink04'; instance_name = 'Cobblemon with the crew' } }

function Status([string]$key, $playing) { [ordered]@{ user_id = (Id $key); profile_name = $playing } }
# Groups of socket messages: the first is what the socket says when it opens, then one change per tick.
$presence = New-Object Collections.ArrayList
[void]$presence.Add(@([ordered]@{ type = 'friend_statuses'; statuses = @(
                (Status 'u1' $ownerName), (Status 'u2' $memberName), (Status 'u3' $null), (Status 'u4' $null),
                (Status 'u8' 'Skyblock but cursed'), (Status 'u9' 'All the Mods 10'), (Status 'u10' $null)) }))
[void]$presence.Add(@([ordered]@{ type = 'status_update'; status = (Status 'u3' $ownerName) }))
[void]$presence.Add(@([ordered]@{ type = 'status_update'; status = (Status 'u6' $null) }))
[void]$presence.Add(@([ordered]@{ type = 'status_update'; status = (Status 'u2' $null) }))
[void]$presence.Add(@([ordered]@{ type = 'user_offline'; id = (Id 'u4') }))
[void]$presence.Add(@([ordered]@{ type = 'status_update'; status = (Status 'u6' $memberName) }))
[void]$presence.Add(@([ordered]@{ type = 'status_update'; status = (Status 'u3' $null) }))
[void]$presence.Add(@([ordered]@{ type = 'user_offline'; id = (Id 'u6') }))

$out = Join-Path $Fixture 'friends-replies'
if (Test-Path -LiteralPath $out) { Remove-Item -LiteralPath $out -Recurse -Force }
$meObject = [ordered]@{ id = $me; username = 'FixturePlayer'; avatar_url = 'face-05.png' }
$catalog = [ordered]@{ versions = @($versions); projects = @($projects); files = $fileMap }

$real = Join-Path $out 'real'
Write-Json (Join-Path $real 'me.json') $meObject
Write-Json (Join-Path $real 'friends.json') @($friends + $requests)
Write-Json (Join-Path $real 'users.json') @($users)
Write-Json (Join-Path $real 'notifications.json') @($notifications)
Write-Json (Join-Path $real 'presence.json') $presence
Write-Json (Join-Path $real 'packs.json') $packs
Write-Json (Join-Path $real 'invites.json') $invites
Write-Json (Join-Path $real 'catalog.json') $catalog

$newcomer = Join-Path $out 'newcomer'
Write-Json (Join-Path $newcomer 'me.json') $meObject
Write-Json (Join-Path $newcomer 'friends.json') @($requests)
Write-Json (Join-Path $newcomer 'users.json') @($users)
Write-Json (Join-Path $newcomer 'packs.json') $packs
Write-Json (Join-Path $newcomer 'catalog.json') $catalog

$none = Join-Path $out 'none'
Write-Json (Join-Path $none 'me.json') $meObject
Write-Json (Join-Path $none 'users.json') @($users)
Write-Json (Join-Path $none 'packs.json') $packs
Write-Json (Join-Path $none 'catalog.json') $catalog

# --- Minecraft players ----------------------------------------------------------------------
# Friends linked to Minecraft players, and what Mojang's profile service would say about each,
# for the profile page. Pictures are the lab's drawn skins and capes; every name and UUID is made
# up. Each friend shows one case:
#   Novaa       slim skin and a cape, an older name in a game's usercache, an older skin in the bust cache
#   KelpForest  changed name while Portal was closed (seen in game as kelp_forest_ weeks ago)
#   brickmason_ never picked a skin: the default by UUID
#   Wren        a 64 by 32 skin from before 1.8 and a cape drawn at twice the size with two frames
#   long name   the longest names there are; an older skin in the bust cache (a run that tells the
#               replies to ask Portal to slow down shows what is known before Mojang answers)
#   Dusk        Mojang has no such player any more
#   Juniper     slim skin, no cape, an older name in a usercache
#   Mossback    months of history already in the record: three skins, two capes, two names, six games
#   Wren and q and the rest without a link, and one friend whose Modrinth account was deleted.
$art = Join-Path $PSScriptRoot '..\..\..\ui-lab\art'
$mojang = Join-Path $Fixture 'mojang-replies'
if (Test-Path -LiteralPath $mojang) { Remove-Item -LiteralPath $mojang -Recurse -Force }
New-Item -ItemType Directory -Force (Join-Path $mojang 'profiles'), (Join-Path $mojang 'textures'), (Join-Path $mojang 'names') | Out-Null
Add-Type -AssemblyName System.Drawing

function Get-Sha256([string]$path) { (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLower() }

# A picture under the name the texture host would give it. Returns that name.
function Add-Texture([string]$path) {
    $hash = Get-Sha256 $path
    Copy-Item -LiteralPath $path -Destination (Join-Path $mojang "textures\$hash.png") -Force
    return $hash
}

# A cape drawn at twice the size, with a second frame under the first: how an animated HD cape is stored.
function New-BigCape([string]$first, [string]$second, [string]$out) {
    $a = [Drawing.Image]::FromFile($first); $b = [Drawing.Image]::FromFile($second)
    $sheet = New-Object Drawing.Bitmap 128, 128
    $g = [Drawing.Graphics]::FromImage($sheet)
    $g.InterpolationMode = [Drawing.Drawing2D.InterpolationMode]::NearestNeighbor
    $g.PixelOffsetMode = [Drawing.Drawing2D.PixelOffsetMode]::Half
    $g.DrawImage($a, (New-Object Drawing.Rectangle 0, 0, 128, 64))
    $g.DrawImage($b, (New-Object Drawing.Rectangle 0, 64, 128, 64))
    $g.Dispose(); $a.Dispose(); $b.Dispose()
    $sheet.Save($out, [Drawing.Imaging.ImageFormat]::Png); $sheet.Dispose()
}

$skins = Join-Path $art 'skins'
$capes = Join-Path $art 'capes'
$bigCape = Join-Path $mojang 'big-cape.png'
New-BigCape (Join-Path $capes 'tide.png') (Join-Path $capes 'vortex.png') $bigCape
$tex = @{
    moss = Add-Texture (Join-Path $skins 'moss-ranger.png'); ember = Add-Texture (Join-Path $skins 'ember-knight.png')
    night = Add-Texture (Join-Path $skins 'night-baker.png'); copper = Add-Texture (Join-Path $skins 'copper-diver.png')
    fox = Add-Texture (Join-Path $skins 'pixel-fox.png'); old = Add-Texture (Join-Path $skins 'old-timer.png')
    vortex = Add-Texture (Join-Path $capes 'vortex.png'); emberCape = Add-Texture (Join-Path $capes 'ember.png')
    tide = Add-Texture (Join-Path $capes 'tide.png'); big = Add-Texture $bigCape
}
# The two default skins live under the names Mojang's own pictures have; the drawn account skin
# stands in for both, since the fixture carries no picture of Mojang's.
foreach ($name in '1a4af718455d4aab528e7a61f86fa25e6a369d1768dcb13f7df319a713eb810b', '83cee5ca6afcdb171285aa00e8049c297b2dbeba0efb8ff970a5677a1b644032') {
    Copy-Item -LiteralPath (Join-Path $skins 'account.png') -Destination (Join-Path $mojang "textures\$name.png") -Force
}

function Write-Profile([string]$uuid, [string]$name, [string]$skin, [bool]$slim, [string]$cape) {
    $plain = $uuid.Replace('-', '')
    $textures = [ordered]@{}
    if ($skin) {
        $s = [ordered]@{ url = "http://textures.minecraft.net/texture/$skin" }
        if ($slim) { $s['metadata'] = [ordered]@{ model = 'slim' } }
        $textures['SKIN'] = $s
    }
    if ($cape) { $textures['CAPE'] = [ordered]@{ url = "http://textures.minecraft.net/texture/$cape" } }
    $inner = ConvertTo-Json -Compress -Depth 6 -InputObject ([ordered]@{ timestamp = [DateTimeOffset]::UtcNow.ToUnixTimeMilliseconds(); profileId = $plain; profileName = $name; textures = $textures })
    $value = [Convert]::ToBase64String($utf8.GetBytes($inner))
    Write-Json (Join-Path $mojang "profiles\$plain.json") ([ordered]@{ id = $plain; name = $name; properties = @([ordered]@{ name = 'textures'; value = $value }) })
    Write-Json (Join-Path $mojang "names\$($name.ToLower()).json") ([ordered]@{ id = $plain; name = $name })
}

$mc = [ordered]@{
    u1  = @('5f0c2b8e-1d74-4a9b-9c3e-7a21d6f48b10', 'Novaa_')
    u2  = @('c41e9a77-08b2-4f5d-b6a0-3e9d2c7f1a54', 'KelpForest')
    u3  = @('0a9f3d12-6b4e-4c81-8f27-d5e0b9a36c08', 'brickmason_')
    u4  = @('e7b25c90-3a1f-4d6e-a8c4-91f0d2b7e365', 'WrenTheWanderer')
    u5  = @('9d3c71e4-52a8-4b0f-b1e6-08c7f4a92d3b', 'xX_LongestNam3Xx')
    u6  = @('3b8e0f6a-c92d-4e17-a5b3-6f1d8c20e947', 'duskwalker')
    u8  = @('71a4d9c2-e83b-4f60-9d15-b2c7a0e48f36', 'juniper_berry')
    u10 = @('a2f6e81d-4c97-4b3a-8e05-c9d1f73b6a28', 'Mossback')
}
Write-Profile $mc.u1[0] $mc.u1[1] $tex.moss $true $tex.vortex
Write-Profile $mc.u2[0] $mc.u2[1] $tex.ember $false $null
Write-Profile $mc.u3[0] $mc.u3[1] $null $false $null
Write-Profile $mc.u4[0] $mc.u4[1] $tex.old $false $tex.big
Write-Profile $mc.u5[0] $mc.u5[1] $tex.copper $false $tex.tide
# Dusk: no profile at all, which is how the session server answers for a player that is gone.
Write-Profile $mc.u8[0] $mc.u8[1] $tex.fox $true $null
Write-Profile $mc.u10[0] $mc.u10[1] $tex.night $false $tex.emberCape
# A stranger from a game, for linking by name.
Write-Profile '6c1e0b93-27f4-4a58-9e3d-f08a2b71c5e4' 'Tobi_Builds' $tex.copper $false $null

# What the friends page itself remembers: who is linked to whom, and players met in game.
$links = [ordered]@{}
foreach ($key in $mc.Keys) { $links[(Id $key)] = [ordered]@{ uuid = $mc[$key][0]; name = $mc[$key][1] } }
# Kelp was linked by the name they had then.
$links[(Id 'u2')].name = 'kelp_forest_'
$recent = @(
    [ordered]@{ uuid = $mc.u10[0]; name = 'Mossback'; instance = $memberName; lastSeen = (Ms 26) },
    [ordered]@{ uuid = '6c1e0b93-27f4-4a58-9e3d-f08a2b71c5e4'; name = 'Tobi_Builds'; instance = $memberName; lastSeen = (Ms 27) },
    [ordered]@{ uuid = $mc.u1[0]; name = 'Novaa_'; instance = $ownerName; lastSeen = (Ms 50) },
    [ordered]@{ uuid = 'f2d8a641-9b0e-4c37-a1f5-3e6c90b24d78'; name = 'creeper_kid_2011'; instance = $ownerName; lastSeen = (Ms 50) },
    [ordered]@{ uuid = $mc.u6[0]; name = 'duskwalker'; instance = $memberName; lastSeen = (Ms (12 * 24)) },
    [ordered]@{ uuid = $mc.u2[0]; name = 'kelp_forest_'; instance = $memberName; lastSeen = (Ms (41 * 24)) }
)
$storePath = Join-Path $Fixture 'portal-library.json'
$store = if (Test-Path -LiteralPath $storePath) { Get-Content -LiteralPath $storePath -Raw | ConvertFrom-Json } else { [pscustomobject]@{ version = 1 } }
if (-not $store.PSObject.Properties['misc']) { $store | Add-Member -NotePropertyName misc -NotePropertyValue ([pscustomobject]@{}) }
$store.misc | Add-Member -Force -NotePropertyName minecraftFriends -NotePropertyValue ([ordered]@{ $me = $links })
$store.misc | Add-Member -Force -NotePropertyName recentMinecraftPlayers -NotePropertyValue @($recent)
Write-Json $storePath $store

# An older Portal kept these for the busts, so their dates are when it fetched them.
$busts = Join-Path $Fixture 'cache\busts'
New-Item -ItemType Directory -Force $busts | Out-Null
foreach ($kept in @(@($mc.u1[0], 'ember-knight.png', 'wide', 20), @($mc.u5[0], 'copper-diver.png', 'wide', 6))) {
    $file = Join-Path $busts ("player-{0}-{1}.png" -f $kept[0].Replace('-', ''), $kept[2])
    Copy-Item -LiteralPath (Join-Path $skins $kept[1]) -Destination $file -Force
    (Get-Item -LiteralPath $file).LastWriteTime = (Get-Date).AddDays(-$kept[3])
}

# The game keeps a name it met for a month; expiresOn is that month's end.
function Expires([double]$daysAgo) { [DateTime]::UtcNow.AddDays(-$daysAgo).AddMonths(1).ToString('yyyy-MM-dd HH:mm:ss') + ' +0000' }
Write-Json (Join-Path $ownerGame 'usercache.json') @(
    [ordered]@{ name = 'NovaBuilds'; uuid = $mc.u1[0]; expiresOn = (Expires 74) },
    [ordered]@{ name = 'JuniperBerry'; uuid = $mc.u8[0]; expiresOn = (Expires 150) },
    [ordered]@{ name = 'SomeoneElse'; uuid = 'b9e4c2a0-5f1d-4e83-9a76-0c2d8f3e1b45'; expiresOn = (Expires 3) }
)

# Mossback has been watched for months: the record an earlier Portal would have written.
$players = Join-Path $Fixture 'friends'
if (Test-Path -LiteralPath $players) { Remove-Item -LiteralPath $players -Recurse -Force }
New-Item -ItemType Directory -Force (Join-Path $players 'textures') | Out-Null
function Keep([string]$path) {
    $key = (Get-FileHash -LiteralPath $path -Algorithm SHA1).Hash.ToLower()
    Copy-Item -LiteralPath $path -Destination (Join-Path $players "textures\$key.png") -Force
    return $key
}
$k = @{
    night = Keep (Join-Path $skins 'night-baker.png'); moss = Keep (Join-Path $skins 'moss-ranger.png'); ember = Keep (Join-Path $skins 'ember-knight.png')
    emberCape = Keep (Join-Path $capes 'ember.png'); tide = Keep (Join-Path $capes 'tide.png')
}
function Day([double]$daysAgo) { [double](Ms ($daysAgo * 24)) }
$moss = [ordered]@{
    checked = (Day 1); wearing = $k.night; wornAt = (Day 1); capeKnown = $true; cape = $k.emberCape
    names = @(
        [ordered]@{ name = 'MossyBack'; first = (Day 160); last = (Day 95); how = 'mojang' },
        [ordered]@{ name = 'Mossback'; first = (Day 88); last = (Day 1); how = 'mojang' }
    )
    skins = @(
        [ordered]@{ key = $k.night; texture = $tex.night; slim = $false; first = (Day 60); last = (Day 1); spells = 2; cape = $k.emberCape; how = 'mojang' },
        [ordered]@{ key = $k.ember; slim = $false; first = (Day 99); last = (Day 61); spells = 1; cape = $k.tide; how = 'mojang' },
        [ordered]@{ key = $k.moss; slim = $true; first = (Day 160); last = (Day 100); spells = 1; cape = $k.tide; how = 'mojang' }
    )
    capes = @(
        [ordered]@{ key = $k.emberCape; texture = $tex.emberCape; first = (Day 60); last = (Day 1); spells = 1 },
        [ordered]@{ key = $k.tide; first = (Day 160); last = (Day 61); spells = 1 }
    )
    met = @(
        [ordered]@{ instance = $memberName; first = (Day 2); last = (Day 1.9) },
        [ordered]@{ instance = $memberName; first = (Day 9); last = (Day 8.8) },
        [ordered]@{ instance = 'Skyblock but cursed'; first = (Day 23); last = (Day 22.9) },
        [ordered]@{ instance = $ownerName; first = (Day 47); last = (Day 46.7) },
        [ordered]@{ instance = $ownerName; first = (Day 80); last = (Day 79.8) },
        [ordered]@{ instance = $memberName; first = (Day 131); last = (Day 130.9) }
    )
}
Write-Json (Join-Path $players 'players.json') ([ordered]@{ format = 1; players = [ordered]@{ ($mc.u10[0].Replace('-', '')) = $moss } })

"owner pack  : $($ownerDir.Name) ($ownerName), $($ownerMods.Count) mods, $($versions.Count) versions in the catalog"
"member pack : $($memberDir.Name) ($memberName)"
"replies     : $out"
