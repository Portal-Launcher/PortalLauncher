$ErrorActionPreference = 'Stop'

# The installer registers itself under HKCU\...\Uninstall\PortalLauncher with
#   UninstallString = "<folder>\uninstall.exe" _?=<folder>
# Portal's data in %APPDATA%\PortalLauncher is left alone.
[array]$keys = Get-UninstallRegistryKey -SoftwareName 'Portal Launcher*'

foreach ($key in $keys) {
  if ($key.UninstallString -match '^"([^"]+)"') {
    $uninstaller = $Matches[1]
    Uninstall-ChocolateyPackage -PackageName $env:ChocolateyPackageName `
      -FileType 'exe' -SilentArgs "/S _?=$(Split-Path $uninstaller)" -File $uninstaller
  }
}
