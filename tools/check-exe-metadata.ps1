# Checks the version information of Portal's own Windows programs, before anything is signed.
#
# SignPath Foundation's terms, which Portal's code signing depends on, ask that every signed file carries the
# project's product name and that all of a build's files carry the same product version. Portal's programs get
# both from one place: Launcher_VERSION_* in CMakeLists.txt for the launcher's build (program_info/version.rc.in,
# program_info/win_install.nsi.in and PortalUpdate.exe), and project(... VERSION) in installer/CMakeLists.txt for
# the installer's own build. This script holds the built files to it, so a file that drifted stops the build.
#
#   tools/check-exe-metadata.ps1 -Folder install                     every Portal program in an install tree
#   tools/check-exe-metadata.ps1 -Path PortalLauncher-Setup.exe      named files
#   tools/check-exe-metadata.ps1 -Path a.exe, b.exe -Source installer
#
# A program counts as Portal's own by its name: portallauncher*.exe, PortalUpdate.exe and PortalLauncher*.exe.
# Programs that come from other projects (packsquash.exe, Qt's) keep their makers' information; they are listed
# and left alone, and Portal does not sign them.

param(
    [string[]]$Path = @(),
    [string]$Folder,
    # Where the expected version comes from: the launcher's CMakeLists.txt or the installer's.
    [ValidateSet('launcher', 'installer')]
    [string]$Source = 'launcher',
    # Given, it must also match what CMakeLists.txt says (a release tag, say).
    [string]$Version,
    [string]$Product = 'Portal Launcher',
    [string]$Company = 'Tinsley Devers'
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot

function Read-Version([string]$source) {
    if ($source -eq 'installer') {
        $text = Get-Content (Join-Path $repo 'installer/CMakeLists.txt') -Raw
        $m = [regex]::Match($text, 'project\(\s*PortalLauncherInstaller\s+VERSION\s+(\d+)\.(\d+)\.(\d+)')
        if (-not $m.Success) { throw 'Could not read the version in project() from installer/CMakeLists.txt' }
        return '{0}.{1}.{2}' -f $m.Groups[1].Value, $m.Groups[2].Value, $m.Groups[3].Value
    }
    $text = Get-Content (Join-Path $repo 'CMakeLists.txt') -Raw
    $parts = foreach ($p in 'MAJOR', 'MINOR', 'PATCH') {
        $m = [regex]::Match($text, "set\(Launcher_VERSION_$p\s+(\d+)\)")
        if (-not $m.Success) { throw "Could not read Launcher_VERSION_$p from CMakeLists.txt" }
        $m.Groups[1].Value
    }
    return $parts -join '.'
}

$expected = Read-Version $Source
$problems = [System.Collections.Generic.List[string]]::new()
if ($Version) {
    # A pre-release tag (2.3.0-beta.1) is the version it comes before.
    $given = ($Version -replace '^v', '') -replace '-.*$', ''
    if ($given -ne $expected) { $problems.Add("the version asked for, $Version, is not the $expected that the $Source's CMakeLists.txt says") }
}
$four = "$expected.0"
$numbers = [int[]]($four -split '\.')

$files = [System.Collections.Generic.List[IO.FileInfo]]::new()
foreach ($p in $Path) {
    if (-not (Test-Path -LiteralPath $p -PathType Leaf)) { $problems.Add("$p is missing"); continue }
    $files.Add((Get-Item -LiteralPath $p))
}
if ($Folder) {
    $own = '^(portallauncher.*|PortalUpdate|PortalLauncher.*)\.exe$'
    $all = Get-ChildItem -LiteralPath $Folder -Filter *.exe -File -Recurse
    foreach ($f in $all) {
        if ($f.Name -match $own) { $files.Add($f) } else { Write-Host "  other  $($f.Name): from another project, not checked and not signed" }
    }
    # Every Windows install has the launcher itself, so a check that found nothing never passes. (PortalUpdate.exe
    # is only in an MSVC build, and is checked whenever it is there.)
    if (-not ($all | Where-Object Name -eq 'portallauncher.exe')) { $problems.Add("portallauncher.exe is not in $Folder") }
}
if (-not $files.Count -and -not $problems.Count) { $problems.Add('nothing to check: give -Path or -Folder') }

foreach ($f in $files) {
    $v = $f.VersionInfo
    $bad = @()
    if ($v.ProductName -ne $Product) { $bad += "ProductName is '$($v.ProductName)', not '$Product'" }
    if ($v.ProductVersion -ne $four) { $bad += "ProductVersion is '$($v.ProductVersion)', not '$four'" }
    if ($v.FileVersion -ne $four) { $bad += "FileVersion is '$($v.FileVersion)', not '$four'" }
    $fixedProduct = @($v.ProductMajorPart, $v.ProductMinorPart, $v.ProductBuildPart, $v.ProductPrivatePart)
    $fixedFile = @($v.FileMajorPart, $v.FileMinorPart, $v.FileBuildPart, $v.FilePrivatePart)
    if (($fixedProduct -join '.') -ne ($numbers -join '.')) { $bad += "the fixed product version is $($fixedProduct -join '.'), not $four" }
    if (($fixedFile -join '.') -ne ($numbers -join '.')) { $bad += "the fixed file version is $($fixedFile -join '.'), not $four" }
    if ($v.CompanyName -ne $Company) { $bad += "CompanyName is '$($v.CompanyName)', not '$Company'" }
    if (-not $v.FileDescription) { $bad += 'FileDescription is empty' }
    if (-not $v.LegalCopyright) { $bad += 'LegalCopyright is empty' }
    if ($bad) {
        foreach ($b in $bad) { $problems.Add("$($f.Name): $b") }
        Write-Host "  FAIL   $($f.Name)"
    } else {
        Write-Host ("  ok     {0}: {1} {2}, {3}" -f $f.Name, $v.ProductName, $v.ProductVersion, $v.FileDescription)
    }
}

if ($problems.Count) {
    foreach ($p in $problems) { Write-Host "::error::$p" }
    exit 1
}
Write-Host "Every Portal program says $Product $four."
