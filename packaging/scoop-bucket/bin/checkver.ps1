# Checks the manifests in bucket/ for new versions: .\bin\checkver.ps1 [-Update]
if (!$env:SCOOP_HOME) { $env:SCOOP_HOME = Convert-Path (scoop prefix scoop) }
$checkver = "$env:SCOOP_HOME/bin/checkver.ps1"
$dir = "$PSScriptRoot/../bucket"
& $checkver -Dir $dir @Args
