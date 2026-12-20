# SPDX-License-Identifier: GPL-3.0-only
# Builds PortalLauncherInstaller.exe from a plain PowerShell: finds Visual Studio, sets up its compiler,
# configures with Ninja and builds.
#
#   installer\host\tools\build.ps1                       Release, into build\installer
#   installer\host\tools\build.ps1 -Config Debug -Out D:\b
#   installer\host\tools\build.ps1 -CMakeArgs '-DPORTAL_INSTALLER_DEVTOOLS=ON'    the page's dev tools on
#   installer\host\tools\build.ps1 -Tests             also the test builds and tools, in <Out>\test (tests\run.ps1)
param(
    [ValidateSet('Release', 'RelWithDebInfo', 'Debug')][string]$Config = 'Release',
    [switch]$Tests,
    [string]$Out,
    [string[]]$CMakeArgs = @()
)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..\..')).Path
if (-not $Out) { $Out = Join-Path $repo 'build\installer' }

if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path $vswhere)) { throw 'Visual Studio (or its Build Tools) is not installed.' }
    $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vs) { throw 'Visual Studio has no C++ tools for x64.' }
    $vars = & cmd.exe /d /c "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && set"
    foreach ($line in $vars) {
        if ($line -match '^([^=]+)=(.*)$') { [Environment]::SetEnvironmentVariable($Matches[1], $Matches[2]) }
    }
}

& cmake -S (Join-Path $repo 'installer') -B $Out -G Ninja "-DCMAKE_BUILD_TYPE=$Config" @CMakeArgs
if ($LASTEXITCODE) { exit $LASTEXITCODE }
& cmake --build $Out -- -k 0
if ($LASTEXITCODE) { exit $LASTEXITCODE }
if ($Tests) {
    & cmake --build $Out --target installer_tests -- -k 0
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
$exe = Join-Path $Out 'host\PortalLauncherInstaller.exe'
"{0}: {1:N0} bytes" -f $exe, (Get-Item $exe).Length
