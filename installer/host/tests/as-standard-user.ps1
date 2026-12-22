# SPDX-License-Identifier: GPL-3.0-only
# Runs tests/run.ps1 as a standard user, as people run the installer: CI runners sign in as an administrator with
# UAC off, so there is no other token to drop to. Makes a local user for the run, lets it read the checkout and write
# the results folder, runs the tests with its own profile, then prints what they said and exits with their code.
#
#   installer\host\tests\as-standard-user.ps1 -Exe build\installer\test\PortalLauncherInstaller.exe -Out C:\PortalInstallerTests -Window
#
# It makes an account on the machine, so it runs only on a CI runner (a throwaway VM).
param(
    [Parameter(Mandatory = $true)][string]$Exe,
    [Parameter(Mandatory = $true)][string]$Out,
    [switch]$Window,
    [switch]$Interop,
    # the tests to run, beside this script: run.ps1, or smoke-shipped.ps1 for the file that ships
    [string]$Script = 'run.ps1',
    # more of that script's parameters, by name
    [hashtable]$Also = @{},
    # the account: another name is another profile, with nothing cached in it yet (Windows' revocation lists)
    [string]$User = 'portaltest'
)

$ErrorActionPreference = 'Stop'
if ($env:GITHUB_ACTIONS -ne 'true') { throw 'as-standard-user.ps1 makes a local account: CI runners only.' }
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..\..')).Path
$name = $User
$password = 'Pt!' + [guid]::NewGuid().ToString('N') + 'aA1'
Write-Host "::add-mask::$password"
# A second run in the same job (the shipped file after the tests) gets the same user with a new password.
$null = net user $name 2>$null
$verb = if ($LASTEXITCODE) { '/add' } else { '' }
$null = if ($verb) { net user $name $password /add /y } else { net user $name $password }
if ($LASTEXITCODE) { throw "the test user could not be made ($LASTEXITCODE)" }
$member = (Get-LocalGroupMember -Group 'Administrators' | Where-Object { $_.Name -like "*\$name" })
if ($member) { throw "$name is an administrator: the run would not be a standard user's" }

New-Item -ItemType Directory -Force $Out | Out-Null
$Out = (Resolve-Path $Out).Path
Remove-Item (Join-Path $Out 'run.exit.txt') -ErrorAction SilentlyContinue
# Read the checkout and the build, write the results; an inheritable grant reaches everything below.
$null = icacls $repo /grant "${name}:(OI)(CI)RX" /Q
if ($LASTEXITCODE) { throw "the checkout could not be shared with $name" }
$null = icacls $Out /grant "${name}:(OI)(CI)F" /Q
if ($LASTEXITCODE) { throw "the results folder could not be shared with $name" }

# The run itself, in the user's own profile: its TEMP (Add-Type compiles there), its AppData and its HKCU.
$inner = Join-Path $Out 'as-standard-user.inner.ps1'
@'
param([string]$Out, [string]$Run, [string]$With)
# The environment is the administrator's, and the known folders expand %USERPROFILE% from it: the profile comes
# from this user's own entry in ProfileList, and the rest follow from it.
$sid = [Security.Principal.WindowsIdentity]::GetCurrent().User.Value
$profileDir = (Get-ItemProperty "HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion\ProfileList\$sid").ProfileImagePath
$env:USERPROFILE = $profileDir
$env:HOMEPATH = $profileDir.Substring(2)
$env:APPDATA = Join-Path $profileDir 'AppData\Roaming'
$env:LOCALAPPDATA = Join-Path $profileDir 'AppData\Local'
# A temp folder that is surely the user's: the one inherited is the administrator's (makensis's !tempfile needs it).
$env:TEMP = $env:TMP = Join-Path $Out 'temp'
$env:USERNAME = [Environment]::UserName
$env:GITHUB_STEP_SUMMARY = Join-Path $Out 'summary.md'
$env:GITHUB_ACTIONS = 'true'   # only ever started by the outer script, which checks it
New-Item -ItemType Directory -Force $env:TEMP | Out-Null
$elevated = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
Write-Host "running as $([Environment]::UserName), administrator: $elevated; TEMP $env:TEMP, LOCALAPPDATA $env:LOCALAPPDATA"
if ($elevated) { Set-Content (Join-Path $Out 'run.exit.txt') 90; exit 90 }
$splat = @{}
(ConvertFrom-Json ([Text.Encoding]::UTF8.GetString([Convert]::FromBase64String($With)))).PSObject.Properties | ForEach-Object { $splat[$_.Name] = $_.Value }
try { & $Run @splat; $code = $LASTEXITCODE } catch { Write-Host $_ -ForegroundColor Red; $code = 1 }
if ($null -eq $code) { $code = 0 }
Set-Content (Join-Path $Out 'run.exit.txt') $code
exit $code
'@ | Set-Content -Encoding utf8 $inner

$cred = New-Object System.Management.Automation.PSCredential($name, (ConvertTo-SecureString $password -AsPlainText -Force))
$stdout = Join-Path $Out 'run.out.txt'
$stderr = Join-Path $Out 'run.err.txt'
$pwsh = (Get-Command pwsh).Source
$passed = @{ Exe = (Resolve-Path $Exe).Path; Out = (Join-Path $Out 'tests') }
if ($Window) { $passed.Window = $true }
if ($Interop) { $passed.Interop = $true }
foreach ($k in $Also.Keys) { $passed[$k] = $Also[$k] }
$with = $passed | ConvertTo-Json -Compress
$with = [Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($with))
$arguments = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$inner`"", '-Out', "`"$Out`"", '-Run', "`"$(Join-Path $PSScriptRoot $Script)`"", '-With', $with)
$p = Start-Process -FilePath $pwsh -ArgumentList $arguments -Credential $cred -LoadUserProfile -WorkingDirectory $repo `
    -RedirectStandardOutput $stdout -RedirectStandardError $stderr -Wait -PassThru
Get-Content $stdout -ErrorAction SilentlyContinue
Get-Content $stderr -ErrorAction SilentlyContinue | ForEach-Object { Write-Host $_ -ForegroundColor Red }
$summary = Join-Path $Out 'summary.md'
if ($env:GITHUB_STEP_SUMMARY -and (Test-Path $summary)) { Get-Content $summary | Add-Content $env:GITHUB_STEP_SUMMARY }
# The code comes back in a file: Start-Process with -Credential does not always keep the process's own.
$codeFile = Join-Path $Out 'run.exit.txt'
if (-not (Test-Path $codeFile)) { throw "the tests did not finish (pwsh exit $($p.ExitCode))" }
$code = [int](Get-Content $codeFile -Raw).Trim()
if ($code -eq 90) { throw 'the tests ran as an administrator' }
exit $code
