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
#   real       eleven friends, two requests, one sent, one pack invite, two packs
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

"owner pack  : $($ownerDir.Name) ($ownerName), $($ownerMods.Count) mods, $($versions.Count) versions in the catalog"
"member pack : $($memberDir.Name) ($memberName)"
"replies     : $out"
