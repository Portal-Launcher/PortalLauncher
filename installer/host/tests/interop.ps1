# SPDX-License-Identifier: GPL-3.0-only
# The full NSIS installer (program_info/win_install.nsi.in) and this program, both ways, as run.ps1 -Interop.
# NSIS writes to the real HKCU and the real %LOCALAPPDATA%, so this only ever runs on a CI runner, a VM that is
# thrown away afterwards. Dot-sourced by run.ps1, whose helpers it uses.

$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..\..')).Path
$real = Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) 'Programs\PortalLauncher'
if (Test-Path $real) { throw "$real is there already: this is not a clean runner." }

$makensis = (Get-Command makensis.exe -ErrorAction SilentlyContinue).Source
if (-not $makensis) { $makensis = Join-Path ${env:ProgramFiles(x86)} 'NSIS\makensis.exe' }
if (-not (Test-Path $makensis)) { throw 'makensis is not installed.' }

# The full installer, made the way .github/actions/package/windows does it, from the fake release's files.
function Build-Setup([hashtable]$release) {
    $work = Join-Path $Out "nsis-$($release.version)"
    if (Test-Path $work) { Remove-Item -Recurse -Force $work }
    $tree = Join-Path $work 'install'
    New-Item -ItemType Directory -Force $tree | Out-Null
    Copy-Item -Path (Join-Path $source "$($release.version)\*") -Destination $tree -Recurse
    Copy-Item (Join-Path $repo 'program_info\portallauncher.ico') (Join-Path $work 'portallauncher.ico')
    $v = $release.version -split '[.-]'
    $vars = @{
        Launcher_APP_BINARY_NAME = 'portallauncher'; Launcher_Branding_ICO = 'portallauncher.ico'; Launcher_CommonName = 'PortalLauncher'
        Launcher_Copyright = 'Test'; Launcher_DisplayName = 'Portal Launcher'; Launcher_MSVC_Redist_NSIS_Section = ''
        Launcher_VERSION_MAJOR = $v[0]; Launcher_VERSION_MINOR = $v[1]; Launcher_VERSION_NAME = $release.version
        Launcher_VERSION_NAME4 = "$($v[0]).$($v[1]).$($v[2]).0"   # as CMakeLists.txt makes it
    }
    $nsi = [IO.File]::ReadAllText((Join-Path $repo 'program_info\win_install.nsi.in'))
    foreach ($k in $vars.Keys) { $nsi = $nsi.Replace("@$k@", $vars[$k]) }
    # A variable the template gained and this script does not know yet would build a broken Setup: stop instead.
    $left = [regex]::Matches($nsi, '@Launcher_[A-Za-z0-9_]+@') | ForEach-Object { $_.Value } | Sort-Object -Unique
    if ($left) { throw "win_install.nsi.in has variables this script does not fill: $($left -join ', ')" }
    $script = Join-Path $work 'win_install.nsi'
    [IO.File]::WriteAllText($script, $nsi, (New-Object Text.UTF8Encoding($true)))
    Push-Location $tree
    try { & $makensis /V2 -NOCD $script | Out-Host } finally { Pop-Location }
    if ($LASTEXITCODE) { throw "makensis failed: $LASTEXITCODE" }
    return (Join-Path $work 'PortalLauncher-Setup.exe')
}

function Wait-Gone([string]$path, [int]$seconds = 30) {
    $deadline = (Get-Date).AddSeconds($seconds)
    while ((Test-Path -LiteralPath $path) -and (Get-Date) -lt $deadline) { Start-Sleep -Milliseconds 250 }
    return -not (Test-Path -LiteralPath $path)
}

$setup1 = Build-Setup $v1

Section 'NSIS installs, this program updates it in place'
Same (Run $null '/S' -program $setup1) 0 'the full installer exits 0'
Check (Test-Path (Join-Path $real 'uninstall.exe')) 'it left its uninstall.exe'
Read-Hive $null {
    param($root)
    Same (Value $root 'Software\Microsoft\Windows\CurrentVersion\Uninstall\PortalLauncher' 'UninstallString') "`"$real\uninstall.exe`" _?=$real" 'its uninstall entry'
    Same (Value $root 'Software\PortalLauncher\Privacy' 'Statistics') 1 'its Play statistics part is on unless cleared'
}
$hadStartMenu = Test-Path (Join-Path (StartMenu $null) 'Portal Launcher.lnk')
Same (Run $null '--quiet' -environment $withSource) 0 'this program updates it to 2.1.0'
Test-Files $real $v2
Check (-not (Test-Path (Join-Path $real 'uninstall.exe'))) 'the NSIS uninstaller is gone'
Test-Registration $null $real '2.1.0' $hadStartMenu $false ''

Section 'and removes it'
Same (Run $null '--uninstall', '--quiet' -program (Join-Path $real 'PortalLauncherInstaller.exe')) 0 'exit 0'
Test-Removed $null $real

Section 'this program installs, NSIS updates it'
Same (Run $null '--quiet', '--version', '2.0.0' -environment $withSource) 0 'this program installs 2.0.0'
Test-Registration $null $real '2.0.0' $true $false '2.0.0'
$setup2 = Build-Setup $v2
Same (Run $null '/S' -program $setup2) 0 'the 2.1.0 full installer exits 0'
# NSIS ran our QuietUninstallString first, then put its own files and entry in place.
Check (Test-Path (Join-Path $real 'uninstall.exe')) 'the folder is an NSIS install now'
Check (-not (Test-Path (Join-Path $real 'PortalLauncherInstaller.exe'))) 'our copy went with our uninstall'
Check (Test-Path (Join-Path $real 'big.bin')) 'with the files of 2.1.0'
Read-Hive $null {
    param($root)
    $u = 'Software\Microsoft\Windows\CurrentVersion\Uninstall\PortalLauncher'
    Same (Value $root $u 'UninstallString') "`"$real\uninstall.exe`" _?=$real" 'the uninstall entry is NSIS''s'
    Same (Value $root 'Software\Classes\portallauncher\shell\open\command') "`"$real\portallauncher.exe`" `"%1`"" 'links still open Portal'
}

Section 'NSIS removes it'
& (Join-Path $real 'uninstall.exe') /S
Check (Wait-Gone (Join-Path $real 'portallauncher.exe') 60) 'the NSIS uninstaller removes it'
Read-Hive $null {
    param($root)
    Check (-not (HasKey $root 'Software\Microsoft\Windows\CurrentVersion\Uninstall\PortalLauncher')) 'the uninstall entry is gone'
    Check (-not (HasKey $root 'Software\Classes\portallauncher')) 'portallauncher:// is gone'
}

Section 'this program updates what NSIS installed over it, and removes it'
Same (Run $null '/S' -program $setup1) 0 'NSIS installs 2.0.0'
Same (Run $null '--repair', '--quiet' -environment $withSource) 0 'this program repairs it'
Test-Files $real $v1
Same (Run $null '--uninstall', '--quiet') 0 'this program removes it'
Test-Removed $null $real
