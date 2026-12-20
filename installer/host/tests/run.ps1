# SPDX-License-Identifier: GPL-3.0-only
param([Parameter(Mandatory = $true)][string]$Exe, [string]$Out = (Join-Path $env:TEMP 'installer-tests'))
$ErrorActionPreference = 'Stop'
$p = Start-Process -FilePath $Exe -ArgumentList '--bogus','--quiet' -Wait -PassThru
if ($p.ExitCode -ne 2) { throw "bad arguments gave $($p.ExitCode)" }
'smoke ok'
