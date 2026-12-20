# SPDX-License-Identifier: GPL-3.0-only
# Makes Portal's two manifest keys, once (libraries/portal-update/README.md, "Signed manifests").
#
#   tools\dev\make-manifest-keys.ps1 -BackupKeyPath E:\portal-manifest-backup.pem
#
# What it does, in this order, and nothing else:
#   1. makes two ECDSA P-256 key pairs on this computer: the primary, which signs every release, and the backup,
#      for the day the primary is lost or leaked;
#   2. writes the backup's private key to -BackupKeyPath (a new file, outside the repository; a USB stick is best),
#      readable by you alone;
#   3. sets the primary's private key as the repository secret PORTAL_MANIFEST_KEY with `gh secret set`, through
#      its standard input: it is never printed, never in a file, never in the command line;
#   4. writes both public keys into libraries/portal-update/src/manifest-keys.h, with kTestManifestKeys = false,
#      and prints them.
# Then commit manifest-keys.h and push; release.yml then signs every release and stops refusing to publish.
#
# It needs `gh`, signed in with the right to set the repository's secrets, and Windows PowerShell 5.1 or
# PowerShell 7. It refuses to run once manifest-keys.h holds real keys: every engine out there trusts those, so they
# are changed by hand, never by making new ones (README.md says how).
param(
    # Where the backup's private key goes: a file that does not exist yet, outside the repository.
    [Parameter(Mandatory = $true)][string]$BackupKeyPath,
    [string]$Repo = 'Portal-Launcher/PortalLauncher',
    # The checkout whose manifest-keys.h is written. The one this script is in, unless told otherwise.
    [string]$Root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
)

Set-StrictMode -Version 3
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Core

function Stop-WithMessage([string]$message) {
    Write-Host $message -ForegroundColor Red
    exit 1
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

# ---- before anything is made ----
$header = Join-Path $Root 'libraries\portal-update\src\manifest-keys.h'
if (-not (Test-Path -LiteralPath $header)) { Stop-WithMessage "No $header here: give -Root, the checkout of $Repo." }
$text = [IO.File]::ReadAllText($header)
if ($text -notmatch 'kTestManifestKeys\s*=\s*true') {
    Stop-WithMessage ("manifest-keys.h already holds Portal's own keys, and every engine out there trusts them. New keys " +
        'would make every release after this one impossible to install. To change a key, see "Signed manifests" in ' +
        'libraries\portal-update\README.md.')
}
$backup = [IO.Path]::GetFullPath($BackupKeyPath)
if (Test-Path -LiteralPath $backup) { Stop-WithMessage "$backup is there already: give a new file, so no key is ever overwritten." }
$rootFull = [IO.Path]::GetFullPath($Root).TrimEnd('\') + '\'
if ($backup.StartsWith($rootFull, [StringComparison]::OrdinalIgnoreCase)) {
    Stop-WithMessage 'The backup key must not be inside the repository, where git could take it: give a path outside it.'
}
if (-not (Test-Path -LiteralPath (Split-Path -Parent $backup))) { Stop-WithMessage "The folder for $backup is not there." }
if (-not (Get-Command gh -ErrorAction SilentlyContinue)) { Stop-WithMessage 'gh is not installed: https://cli.github.com' }
& gh auth status --hostname github.com *> $null
if ($LASTEXITCODE -ne 0) { Stop-WithMessage 'gh is not signed in: run gh auth login first.' }
& gh secret list --repo $Repo *> $null
if ($LASTEXITCODE -ne 0) { Stop-WithMessage "gh cannot read the secrets of $Repo with this sign-in: it needs admin rights there." }

# ---- 1. the keys ----
$primary = New-ManifestKey
$second = New-ManifestKey
try {
    $primaryHex = Get-PublicHex $primary
    $backupHex = Get-PublicHex $second
    if (-not (Test-KeyPair $primary $primaryHex) -or -not (Test-KeyPair $second $backupHex)) { throw 'A new key did not check out.' }

    # ---- 2. the backup, where it was asked for, readable by its owner alone ----
    $pem = Get-PrivatePem $second
    $stream = [IO.File]::Open($backup, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write, [IO.FileShare]::None)
    try {
        $bytes = [Text.Encoding]::ASCII.GetBytes($pem)
        $stream.Write($bytes, 0, $bytes.Length)
        [Array]::Clear($bytes, 0, $bytes.Length)
    } finally { $stream.Dispose() }
    $pem = $null
    $acl = New-Object System.Security.AccessControl.FileSecurity
    $acl.SetAccessRuleProtection($true, $false)
    $me = [System.Security.Principal.WindowsIdentity]::GetCurrent().User
    $acl.AddAccessRule((New-Object System.Security.AccessControl.FileSystemAccessRule($me, 'FullControl', 'Allow')))
    try { Set-Acl -LiteralPath $backup -AclObject $acl } catch { Write-Host "(The backup's access list could not be narrowed on that drive: keep it somewhere only you can read.)" }

    # ---- 3. the primary, into the repository's secret, through standard input only ----
    # its bytes written straight to gh's standard input, with no byte-order mark: a PowerShell pipe would add one,
    # and so would .NET's own writer of a child's input with a UTF-8 console, so it is given an encoding without
    $start = New-Object System.Diagnostics.ProcessStartInfo
    $start.FileName = (Get-Command gh).Source
    $start.Arguments = "secret set PORTAL_MANIFEST_KEY --repo $Repo"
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
        Stop-WithMessage 'gh could not set PORTAL_MANIFEST_KEY, so nothing is kept: the backup file is deleted and manifest-keys.h is as it was.'
    }
} finally {
    $primary.Dispose()
    $second.Dispose()
    [GC]::Collect()
}

# ---- 4. the public halves, into the engine ----
$keysBlock = "inline constexpr std::string_view kManifestKeys[2] = {`n    `"$primaryHex`",`n    `"$backupHex`",`n};"
$new = [regex]::Replace($text, 'inline constexpr std::string_view kManifestKeys\[2\] = \{[^}]*\};', { param($m) $keysBlock })
$new = [regex]::Replace($new, 'kTestManifestKeys\s*=\s*true', 'kTestManifestKeys = false')
if ($new -eq $text -or $new -notmatch [regex]::Escape($primaryHex)) { throw 'manifest-keys.h is not in the shape this script writes' }
[IO.File]::WriteAllText($header, $new.Replace("`r`n", "`n"), (New-Object System.Text.UTF8Encoding($false)))

Write-Host ''
Write-Host "Portal's manifest keys are made." -ForegroundColor Green
Write-Host "  primary (signs every release; its private key is the secret PORTAL_MANIFEST_KEY of $Repo):"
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
