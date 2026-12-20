# Writes symbols.txt beside a Release build's symbol files: which program each one belongs to, and the id
# the program itself names it by.
#
# A crash report says "symbols: portallauncher.pdb <id>", read from the running program (CrashGuard.cpp).
# tools/read-crash.ps1 compares that with this file before it trusts a symbol file, so a report is never
# read with another build's symbols, which would name the wrong functions without saying so.
#
# The id is the one a symbol server uses: the GUID in the program's CodeView ("RSDS") record, then its age.

param(
    [Parameter(Mandatory = $true)][string]$Programs,
    [Parameter(Mandatory = $true)][string]$Symbols,
    [string]$Commit = ""
)

$ErrorActionPreference = "Stop"

# The symbol file a program names, and its id, read from the file: PE headers, then the debug directory.
function Get-SymbolsId([string]$path) {
    $bytes = [IO.File]::ReadAllBytes($path)
    $pe = [BitConverter]::ToInt32($bytes, 0x3C)
    if ([BitConverter]::ToUInt32($bytes, $pe) -ne 0x4550) { return $null }
    $sections = [BitConverter]::ToUInt16($bytes, $pe + 6)
    $optionalSize = [BitConverter]::ToUInt16($bytes, $pe + 20)
    $optional = $pe + 24
    $magic = [BitConverter]::ToUInt16($bytes, $optional)
    $directories = if ($magic -eq 0x20B) { $optional + 112 } else { $optional + 96 }
    $debugRva = [BitConverter]::ToUInt32($bytes, $directories + 6 * 8)
    $debugSize = [BitConverter]::ToUInt32($bytes, $directories + 6 * 8 + 4)
    if ($debugRva -eq 0) { return $null }

    $table = $optional + $optionalSize
    $debugAt = $null
    for ($i = 0; $i -lt $sections; $i++) {
        $s = $table + $i * 40
        $virtualSize = [BitConverter]::ToUInt32($bytes, $s + 8)
        $virtualAddress = [BitConverter]::ToUInt32($bytes, $s + 12)
        $rawAt = [BitConverter]::ToUInt32($bytes, $s + 20)
        if ($debugRva -ge $virtualAddress -and $debugRva -lt $virtualAddress + $virtualSize) {
            $debugAt = $rawAt + ($debugRva - $virtualAddress)
        }
    }
    if ($null -eq $debugAt) { return $null }

    for ($e = 0; $e -lt [int]($debugSize / 28); $e++) {
        $entry = $debugAt + $e * 28
        $type = [BitConverter]::ToUInt32($bytes, $entry + 12)
        $size = [BitConverter]::ToUInt32($bytes, $entry + 16)
        $at = [BitConverter]::ToUInt32($bytes, $entry + 24)
        if ($type -ne 2 -or $size -lt 25) { continue }
        if ([Text.Encoding]::ASCII.GetString($bytes, $at, 4) -ne "RSDS") { continue }
        $guid = New-Object Guid (, [byte[]]$bytes[($at + 4)..($at + 19)])
        $age = [BitConverter]::ToUInt32($bytes, $at + 20)
        $end = [Array]::IndexOf($bytes, [byte]0, $at + 24)
        $name = [IO.Path]::GetFileName([Text.Encoding]::UTF8.GetString($bytes, $at + 24, $end - $at - 24))
        $id = $guid.ToString("N").ToUpperInvariant()
        # Guid.ToString("N") writes the first three fields in the order a symbol server does, so it is the key as is.
        return "$name $id$('{0:X}' -f $age)"
    }
    return $null
}

$symbolsPath = (Resolve-Path $Symbols).Path
$lines = @("# Portal Launcher symbol files. One line per program: program, symbol file, id.", "# Read by tools/read-crash.ps1.")
if ($Commit) { $lines += "commit: $Commit" }

$found = 0
foreach ($pdb in Get-ChildItem $symbolsPath -Filter *.pdb) {
    $program = Get-ChildItem (Resolve-Path $Programs).Path -Recurse -File -Include ($pdb.BaseName + ".exe"), ($pdb.BaseName + ".dll") | Select-Object -First 1
    if (-not $program) { throw "No program in $Programs for $($pdb.Name)" }
    $id = Get-SymbolsId $program.FullName
    if (-not $id) { throw "$($program.Name) names no symbol file: was it linked with /DEBUG?" }
    if (-not $id.StartsWith($pdb.Name + " ", [StringComparison]::OrdinalIgnoreCase)) { throw "$($program.Name) names $id, not $($pdb.Name)" }
    $lines += "$($program.Name) $id"
    $found++
}
if ($found -eq 0) { throw "No symbol files in $Symbols" }

$utf8NoBom = New-Object System.Text.UTF8Encoding($false)
[IO.File]::WriteAllText((Join-Path $symbolsPath "symbols.txt"), (($lines -join "`n") + "`n"), $utf8NoBom)
$lines | ForEach-Object { Write-Host $_ }
