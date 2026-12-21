# Used by .github/workflows/excavator.yml: brings every manifest in bucket/ to its newest version and pushes
# the change to this repository.
param(
    [String]$upstream = 'Portal-Launcher/scoop-bucket:main'
)

if (!$env:SCOOP_HOME) { $env:SCOOP_HOME = Convert-Path (scoop prefix scoop) }
$autopr = "$env:SCOOP_HOME/bin/auto-pr.ps1"
$dir = "$PSScriptRoot/../bucket"
& $autopr -Dir $dir -Upstream $upstream @Args
