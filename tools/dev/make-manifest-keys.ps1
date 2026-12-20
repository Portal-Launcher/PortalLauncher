# SPDX-License-Identifier: GPL-3.0-only
# Makes Portal's two manifest keys, once (libraries/portal-update/README.md, "Signed manifests").
#
#   tools\dev\make-manifest-keys.ps1 -BackupKeyPath E:\portal-manifest-backup.pem
#
# What it does, in this order, and nothing else:
#   0. checks everything it needs first (manifest-keys.h in the shape it writes, gh signed in as an admin of the
#      repository, a new backup file outside the repository), so nothing is made when anything is missing;
#   1. sets up the repository's environment Manifest: only a tag x.y.z may deploy to it, and you approve each
#      deployment (with -NoReviewer, or where the account's plan cannot give an environment a reviewer, the tag
#      rule alone: a tag pushed by anyone with write access is then signed with no one asked);
#   2. makes two ECDSA P-256 key pairs on this computer: the primary, which signs every release, and the backup,
#      for the day the primary is lost or leaked;
#   3. writes the backup's private key to -BackupKeyPath (a new file, outside the repository; a USB stick is best),
#      readable by you alone from the moment the file exists;
#   4. sets the primary's private key as PORTAL_MANIFEST_KEY, a secret of the Manifest environment alone, with
#      `gh secret set --env Manifest`, through its standard input: never printed, in a file or on a command line;
#   5. writes both public keys into libraries/portal-update/src/manifest-keys.h, with kTestManifestKeys = false,
#      and prints them.
# Then commit manifest-keys.h and push; release.yml then signs every release and stops refusing to publish.
#
# It needs `gh`, signed in as an admin of the repository, and Windows PowerShell 5.1 or PowerShell 7. It refuses to
# run once manifest-keys.h holds real keys: every engine out there trusts those, so they are never replaced by new
# ones (README.md, "Signed manifests", says what a lost or leaked key means).
param(
    # Where the backup's private key goes: a file that does not exist yet, outside the repository.
    [Parameter(Mandatory = $true)][string]$BackupKeyPath,
    [string]$Repo = 'Portal-Launcher/PortalLauncher',
    # The environment whose secret the key is: release.yml's create_release job deploys to it, and nothing else may.
    [string]$Environment = 'Manifest',
    # The checkout whose manifest-keys.h is written. The one this script is in, unless told otherwise.
    [string]$Root = '',
    # No required reviewer on the environment: releases deploy to it without an approval, by tag alone.
    [switch]$NoReviewer
)
# Windows PowerShell 5.1 leaves $PSScriptRoot empty in a parameter's default, so the default is worked out here
if (-not $Root) { $Root = (Resolve-Path (Join-Path (Split-Path -Parent $MyInvocation.MyCommand.Path) '..\..')).Path }

Set-StrictMode -Version 3
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Core

function Stop-WithMessage([string]$message) {
    Write-Host $message -ForegroundColor Red
    exit 1
}

function Invoke-Gh {
    # gh's own output, its exit code in $LASTEXITCODE. What it says on stderr (gh auth status says everything there)
    # is left out: in Windows PowerShell, with errors set to stop, a line on a program's stderr would stop the script.
    $ErrorActionPreference = 'Continue'
    & gh @args 2> $null
}

function New-ManifestKey {
    # exportable once, to be written out once; no name, so CNG keeps nothing of it on this computer (a plain $null
    # would be passed as "", a name)
    $parameters = New-Object System.Security.Cryptography.CngKeyCreationParameters
    $parameters.ExportPolicy = [System.Security.Cryptography.CngExportPolicies]::AllowPlaintextExport
    $parameters.KeyCreationOptions = [System.Security.Cryptography.CngKeyCreationOptions]::None
    return [System.Security.Cryptography.CngKey]::Create([System.Security.Cryptography.CngAlgorithm]::ECDsaP256, [NullString]::Value, $parameters)
}

function Get-PublicHex($key) {
    # BCRYPT_ECCKEY_BLOB: magic, length (32), then X and Y: the form manifest-keys.h holds
    $blob = $key.Export([System.Security.Cryptography.CngKeyBlobFormat]::EccPublicBlob)
    if ($blob.Length -ne 72) { throw 'A P-256 public key is 72 bytes as CNG gives it' }
    return (($blob[8..71] | ForEach-Object { $_.ToString('x2') }) -join '')
}

function Get-PrivatePem($key) {
    $der = $key.Export([System.Security.Cryptography.CngKeyBlobFormat]::Pkcs8PrivateBlob)
    $base64 = [Convert]::ToBase64String($der)
    $lines = for ($i = 0; $i -lt $base64.Length; $i += 64) { $base64.Substring($i, [Math]::Min(64, $base64.Length - $i)) }
    [Array]::Clear($der, 0, $der.Length)
    return "-----BEGIN PRIVATE KEY-----`n" + ($lines -join "`n") + "`n-----END PRIVATE KEY-----`n"
}

function Test-KeyPair($key, [string]$publicHex) {
    # what the key signs, its public half as the engine will hold it takes
    $message = [Text.Encoding]::UTF8.GetBytes('portal-files.json')
    $signer = New-Object System.Security.Cryptography.ECDsaCng($key)
    $signer.HashAlgorithm = [System.Security.Cryptography.CngAlgorithm]::Sha256
    $signature = $signer.SignData($message)
    $blob = [byte[]](0x45, 0x43, 0x53, 0x31, 0x20, 0, 0, 0) + [byte[]]($publicHex -split '(..)' | Where-Object { $_ } | ForEach-Object { [Convert]::ToByte($_, 16) })
    $public = [System.Security.Cryptography.CngKey]::Import($blob, [System.Security.Cryptography.CngKeyBlobFormat]::EccPublicBlob)
    $verifier = New-Object System.Security.Cryptography.ECDsaCng($public)
    $verifier.HashAlgorithm = [System.Security.Cryptography.CngAlgorithm]::Sha256
    $ok = $verifier.VerifyData($message, $signature)
    $verifier.Dispose(); $public.Dispose(); $signer.Dispose()
    return $ok
}

# ---- 0. everything checked before anything is made ----
$header = Join-Path $Root 'libraries\portal-update\src\manifest-keys.h'
if (-not (Test-Path -LiteralPath $header)) { Stop-WithMessage "No $header here: give -Root, the checkout of $Repo." }
$text = [IO.File]::ReadAllText($header)
$keysPattern = 'inline constexpr std::string_view kManifestKeys\[2\] = \{[^}]*\};'
$flagPattern = 'kTestManifestKeys\s*=\s*true'
if ($text -notmatch $flagPattern) {
    Stop-WithMessage ("manifest-keys.h already holds Portal's own keys, and every engine out there trusts them. New keys " +
        'would make every release after this one impossible to install. See "Signed manifests" in ' +
        'libraries\portal-update\README.md.')
}
if ([regex]::Matches($text, $keysPattern).Count -ne 1 -or [regex]::Matches($text, $flagPattern).Count -ne 1) {
    Stop-WithMessage ('manifest-keys.h is not in the shape this script writes (one "kManifestKeys[2] = { ... };" and one ' +
        '"kTestManifestKeys = true"), so nothing is made.')
}
$backup = [IO.Path]::GetFullPath($BackupKeyPath)
if (Test-Path -LiteralPath $backup) { Stop-WithMessage "$backup is there already: give a new file, so no key is ever overwritten." }
$rootFull = [IO.Path]::GetFullPath($Root).TrimEnd('\') + '\'
if ($backup.StartsWith($rootFull, [StringComparison]::OrdinalIgnoreCase)) {
    Stop-WithMessage 'The backup key must not be inside the repository, where git could take it: give a path outside it.'
}
if (-not (Test-Path -LiteralPath (Split-Path -Parent $backup))) { Stop-WithMessage "The folder for $backup is not there." }
$drive = New-Object System.IO.DriveInfo([IO.Path]::GetPathRoot($backup))
$keepsAccessLists = $drive.DriveFormat -eq 'NTFS' -or $drive.DriveFormat -eq 'ReFS'
if (-not (Get-Command gh -ErrorAction SilentlyContinue)) { Stop-WithMessage 'gh is not installed: https://cli.github.com' }
$null = Invoke-Gh auth status --hostname github.com
if ($LASTEXITCODE -ne 0) { Stop-WithMessage 'gh is not signed in: run gh auth login first.' }
$repoSecrets = @(Invoke-Gh secret list --repo $Repo)
if ($LASTEXITCODE -ne 0) { Stop-WithMessage "gh cannot read the secrets of $Repo with this sign-in: it needs admin rights there." }
# A secret of the repository itself is one every workflow, branch and pull request may read: the key is never one.
if ($repoSecrets -match '^PORTAL_MANIFEST_KEY\s') {
    Stop-WithMessage ("PORTAL_MANIFEST_KEY is a secret of the repository $Repo itself, which every workflow can read. Delete " +
        "it (gh secret delete PORTAL_MANIFEST_KEY --repo $Repo): the key belongs to the $Environment environment alone. " +
        'Nothing is made.')
}
# The secret is there once the keys are made: then the header was put back to the tests' keys by mistake, and new
# keys would strand every install, as no engine out there trusts them. A list that cannot be read is no answer,
# unless the environment is not there yet (the first run).
$existing = @(Invoke-Gh secret list --env $Environment --repo $Repo)
if ($LASTEXITCODE -ne 0) {
    $null = Invoke-Gh api "repos/$Repo/environments/$Environment" --silent
    if ($LASTEXITCODE -eq 0) {
        Stop-WithMessage "gh cannot read the secrets of the $Environment environment of $Repo, so it cannot tell whether keys were made. Nothing is made."
    }
    $existing = @()
}
if ($existing -match '^PORTAL_MANIFEST_KEY\s') {
    Stop-WithMessage ("PORTAL_MANIFEST_KEY is already a secret of ${Environment}: Portal's keys were made, and every engine " +
        'out there trusts them. Put them back with "git checkout bd3e3b084 -- libraries/portal-update/src/manifest-keys.h"; ' +
        'nothing is made.')
}
$myId = "$(Invoke-Gh api user --jq .id)".Trim()
$myLogin = "$(Invoke-Gh api user --jq .login)".Trim()
if (-not $myId -or -not $myLogin) { Stop-WithMessage 'gh could not say who is signed in, so nothing is made.' }

# ---- 1. the environment the key is a secret of: tags x.y.z only, each deployment approved by you unless -NoReviewer ----
function Set-Environment([bool]$withReviewer) {
    $reviewers = if ($withReviewer) { "[{`"type`":`"User`",`"id`":$myId}]" } else { '[]' }
    $json = "{`"wait_timer`":0,`"prevent_self_review`":false,`"reviewers`":$reviewers," +
        "`"deployment_branch_policy`":{`"protected_branches`":false,`"custom_branch_policies`":true}}"
    # a file, not a pipe: a PowerShell pipe to gh would start the JSON with a byte-order mark
    $settings = Join-Path ([IO.Path]::GetTempPath()) ('portal-environment-' + [Guid]::NewGuid().ToString('N') + '.json')
    try {
        [IO.File]::WriteAllText($settings, $json, (New-Object System.Text.UTF8Encoding($false)))
        $null = Invoke-Gh api -X PUT "repos/$Repo/environments/$Environment" --input $settings
        return $LASTEXITCODE -eq 0
    } finally { Remove-Item -LiteralPath $settings -Force -ErrorAction SilentlyContinue }
}
$reviewed = if ($NoReviewer) { $false } else { Set-Environment $true }
if ($NoReviewer) {
    if (-not (Set-Environment $false)) { Stop-WithMessage "gh could not set up the $Environment environment of $Repo, so nothing is made." }
} elseif (-not $reviewed) {
    Write-Host ("The $Environment environment of $Repo cannot have a required reviewer on this account's plan (a private " +
        'repository needs GitHub Team or Enterprise for that). It is set up with the tag rule alone, so any tag x.y.z ' +
        'deploys to it without an approval.') -ForegroundColor Yellow
    if (-not (Set-Environment $false)) { Stop-WithMessage "gh could not set up the $Environment environment of $Repo, so nothing is made." }
}
$tagRule = '[0-9]*.[0-9]*.[0-9]*'
$rules = @(Invoke-Gh api "repos/$Repo/environments/$Environment/deployment-branch-policies" --jq '.branch_policies[] | [.type, .name] | @tsv')
if ($LASTEXITCODE -ne 0) { Stop-WithMessage "gh could not read which refs may deploy to $Environment, so nothing is made." }
if ($rules -notcontains "tag`t$tagRule") {
    $null = Invoke-Gh api -X POST "repos/$Repo/environments/$Environment/deployment-branch-policies" -f "name=$tagRule" -f type=tag
    if ($LASTEXITCODE -ne 0) { Stop-WithMessage "gh could not limit $Environment to the tags $tagRule, so nothing is made." }
}
$others = @($rules | Where-Object { $_ -and $_ -ne "tag`t$tagRule" } | ForEach-Object { $_ -replace "`t", ' ' })
if ($others.Count) {
    Write-Host "($Environment also lets these deploy, from before: $($others -join ', '). Take away any that are not meant to.)" -ForegroundColor Yellow
}

# ---- 2. the keys ----
$primary = New-ManifestKey
$second = New-ManifestKey
try {
    $primaryHex = Get-PublicHex $primary
    $backupHex = Get-PublicHex $second
    if (-not (Test-KeyPair $primary $primaryHex) -or -not (Test-KeyPair $second $backupHex)) { throw 'A new key did not check out.' }

    # ---- 3. the backup, made with an access list that lets only its owner in: there is no moment it is open ----
    $acl = New-Object System.Security.AccessControl.FileSecurity
    $acl.SetAccessRuleProtection($true, $false)
    $me = [System.Security.Principal.WindowsIdentity]::GetCurrent().User
    $acl.SetOwner($me)
    $acl.AddAccessRule((New-Object System.Security.AccessControl.FileSystemAccessRule($me, 'FullControl', 'Allow')))
    $rights = [System.Security.AccessControl.FileSystemRights]::Write
    if ($PSVersionTable.PSEdition -eq 'Desktop') {
        $stream = New-Object System.IO.FileStream($backup, [IO.FileMode]::CreateNew, $rights, [IO.FileShare]::None, 4096,
            [IO.FileOptions]::None, $acl)
    } else {
        $stream = [System.IO.FileSystemAclExtensions]::Create((New-Object System.IO.FileInfo($backup)), [IO.FileMode]::CreateNew,
            $rights, [IO.FileShare]::None, 4096, [IO.FileOptions]::None, $acl)
    }
    try {
        $bytes = [Text.Encoding]::ASCII.GetBytes((Get-PrivatePem $second))
        $stream.Write($bytes, 0, $bytes.Length)
        [Array]::Clear($bytes, 0, $bytes.Length)
    } finally { $stream.Dispose() }
    if (-not $keepsAccessLists) {
        Write-Host "($($drive.Name) is $($drive.DriveFormat), which keeps no access list: keep the backup where only you can reach it.)" -ForegroundColor Yellow
    }

    # ---- 4. the primary, into the environment's secret, through standard input only ----
    # its bytes written straight to gh's standard input, with no byte-order mark: a PowerShell pipe would add one,
    # and so would .NET's own writer of a child's input with a UTF-8 console, so it is given an encoding without
    $start = New-Object System.Diagnostics.ProcessStartInfo
    $start.FileName = (Get-Command gh).Source
    $start.Arguments = "secret set PORTAL_MANIFEST_KEY --env $Environment --repo $Repo"
    $start.UseShellExecute = $false
    $start.RedirectStandardInput = $true
    $plain = New-Object System.Text.UTF8Encoding($false)
    $consoleInput = $null
    if ($start.PSObject.Properties['StandardInputEncoding']) {
        $start.StandardInputEncoding = $plain
    } else {
        $consoleInput = [Console]::InputEncoding
        [Console]::InputEncoding = $plain
    }
    try { $gh = [System.Diagnostics.Process]::Start($start) } finally { if ($consoleInput) { [Console]::InputEncoding = $consoleInput } }
    $bytes = [Text.Encoding]::ASCII.GetBytes((Get-PrivatePem $primary))
    $gh.StandardInput.BaseStream.Write($bytes, 0, $bytes.Length)
    [Array]::Clear($bytes, 0, $bytes.Length)
    $gh.StandardInput.Close()
    $gh.WaitForExit()
    if ($gh.ExitCode -ne 0) {
        Remove-Item -LiteralPath $backup -Force
        Stop-WithMessage ("gh could not set PORTAL_MANIFEST_KEY in $Environment, so no key is kept: the backup file is deleted " +
            'and manifest-keys.h is as it was (the environment stays set up).')
    }
} finally {
    $primary.Dispose()
    $second.Dispose()
    [GC]::Collect()
}

# ---- 5. the public halves, into the engine ----
$keysBlock = "inline constexpr std::string_view kManifestKeys[2] = {`n    `"$primaryHex`",`n    `"$backupHex`",`n};"
$new = [regex]::Replace($text, $keysPattern, { param($m) $keysBlock })
$new = [regex]::Replace($new, $flagPattern, 'kTestManifestKeys = false')
[IO.File]::WriteAllText($header, $new.Replace("`r`n", "`n"), (New-Object System.Text.UTF8Encoding($false)))

Write-Host ''
Write-Host "Portal's manifest keys are made." -ForegroundColor Green
Write-Host "  primary (signs every release; its private key is PORTAL_MANIFEST_KEY, a secret of the $Environment environment of $Repo):"
Write-Host "    $primaryHex"
Write-Host "  backup (its private key is in $backup):"
Write-Host "    $backupHex"
Write-Host ''
Write-Host 'Now:'
Write-Host "  1. Put $backup somewhere offline that you will still have in years (a USB stick in a drawer, and a"
Write-Host '     password manager), then delete it from this computer. No one else needs it, ever; without it, a lost'
Write-Host '     primary key means no installed Portal can update again.'
Write-Host '  2. Commit and push libraries/portal-update/src/manifest-keys.h (the only file this changed):'
Write-Host '       git add libraries/portal-update/src/manifest-keys.h'
Write-Host '       git commit -m "Portal''s own manifest keys"'
Write-Host '  3. Build the release from that commit: release.yml signs portal-files.json and publishes'
Write-Host '     portal-files.json.sig beside it, and no longer stops at "The engine holds Portal''s own manifest keys".'
if ($reviewed) {
    Write-Host "     Its create_release job waits for you ($myLogin) to approve the deployment to $Environment, on the run's page."
}
