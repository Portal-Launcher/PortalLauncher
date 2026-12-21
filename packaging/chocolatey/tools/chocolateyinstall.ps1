$ErrorActionPreference = 'Stop'

# Downloads the official installer from the GitHub release, checks it against
# the sha256 below and installs it silently, per user, with no administrator prompt.
$packageArgs = @{
  packageName    = $env:ChocolateyPackageName
  fileType       = 'exe'
  url64bit       = 'https://github.com/Portal-Launcher/PortalLauncher/releases/download/2.2.0/PortalLauncher-Setup-2.2.0.exe'
  checksum64     = 'ac4e5d61ab7891032a20f073173d84d5706d3a27bc7f95635c9c167656e9f212'
  checksumType64 = 'sha256'
  silentArgs     = '/S'
  validExitCodes = @(0)
  softwareName   = 'Portal Launcher*'
}

Install-ChocolateyPackage @packageArgs
