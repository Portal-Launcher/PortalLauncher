# Turns a Portal crash report's addresses into functions, files and lines.
#
# A report from someone's PC says where Portal stopped as "portallauncher.exe+0x3a91f2": the release does not
# carry its symbol files, so it cannot say more. Each GitHub release has them on the side
# (PortalLauncher-Symbols-<version>.zip). This fetches the ones for the report's version, checks they belong
# to the very build that crashed, and writes the report again with every Portal frame named:
#
#   portallauncher.exe+0x3a91f2  HomeFeed::refresh+0x42  (launcher/ui/HomeFeed.cpp:318)
#
# Usage:
#   tools\read-crash.ps1 <report>               a report file, a saved problem report's crashes\*.txt,
#                                               or an mclo.gs link someone shared from Portal
#   tools\read-crash.ps1 <report> -Symbols <dir or zip>   symbol files you already have (a CI artifact)
#   tools\read-crash.ps1 <report> -Out read.txt           also write the result to a file
#
# Nothing is sent anywhere but GitHub (for the symbols) and mclo.gs (for a link you give it).
# Symbols are kept in %LOCALAPPDATA%\PortalLauncher-symbols\<version>.

param(
    [Parameter(Mandatory = $true, Position = 0)][string]$Report,
    [string]$Symbols = "",
    [string]$Version = "",
    [string]$Out = "",
    # Read the report with symbols whose id does not match it. The names may then be wrong.
    [switch]$Force,
    [string]$Repo = "Portal-Launcher/PortalLauncher"
)

$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"

# ---- the report

if ($Report -match '^https?://(?:www\.)?mclo\.gs/([A-Za-z0-9]+)') {
    $text = Invoke-RestMethod -Uri "https://api.mclo.gs/1/raw/$($Matches[1])"
} else {
    $text = [IO.File]::ReadAllText((Resolve-Path $Report).Path)
}
$lines = $text -split "`r?`n"

function Find-Value([string]$pattern) {
    foreach ($line in $lines) { if ($line -match $pattern) { return $Matches[1] } }
    return ""
}
if (-not $Version) { $Version = Find-Value '^\s*version:\s*(\S+)' }
if (-not $Version) { $Version = Find-Value '^\s*Version:\s+(\S+)' }
$commit = Find-Value '^\s*commit:\s*([0-9a-f]{7,40})'
if (-not $commit) { $commit = Find-Value '^\s*Version:\s+\S+\s+\(([0-9a-f]{7,40})\)' }
$wanted = Find-Value '^\s*[Ss]ymbols:\s+(\S+\s+[0-9A-Fa-f]{33,})'

if (-not $Version -and -not $Symbols) { throw "The report names no version. Give the symbols with -Symbols, or the version with -Version." }

# ---- the symbols

function Get-GitHubToken {
    try {
        $answer = "protocol=https`nhost=github.com`n`n" | git credential fill 2>$null
        return (($answer | Where-Object { $_ -like 'password=*' }) -replace '^password=', '')
    } catch { return "" }
}

if ($Symbols) {
    $path = (Resolve-Path $Symbols).Path
    if ($path -like "*.zip") {
        $folder = Join-Path ([IO.Path]::GetTempPath()) ("portal-symbols-" + [IO.Path]::GetFileNameWithoutExtension($path))
        if (-not (Test-Path (Join-Path $folder "symbols.txt"))) { Expand-Archive $path $folder -Force }
    } else {
        $folder = $path
    }
} else {
    $folder = Join-Path $env:LOCALAPPDATA "PortalLauncher-symbols\$Version"
    if (-not (Test-Path (Join-Path $folder "symbols.txt"))) {
        $name = "PortalLauncher-Symbols-$Version.zip"
        Write-Host "Fetching $name from the $Version release..."
        $headers = @{ "User-Agent" = "portal-read-crash"; Accept = "application/vnd.github+json" }
        $release = $null
        try {
            $release = Invoke-RestMethod -Uri "https://api.github.com/repos/$Repo/releases/tags/$Version" -Headers $headers
        } catch {
            # A draft release, or a private repository: only its owner sees it.
            $token = Get-GitHubToken
            if ($token) {
                $headers.Authorization = "Bearer $token"
                $all = Invoke-RestMethod -Uri "https://api.github.com/repos/$Repo/releases?per_page=50" -Headers $headers
                $release = $all | Where-Object { $_.tag_name -eq $Version } | Select-Object -First 1
            }
        }
        if (-not $release) { throw "There is no $Version release on $Repo. Give the symbols with -Symbols." }
        $asset = $release.assets | Where-Object { $_.name -eq $name } | Select-Object -First 1
        if (-not $asset) { throw "The $Version release has no ${name}: it was made before releases carried their symbols." }
        New-Item -ItemType Directory -Force $folder | Out-Null
        $zip = Join-Path $folder $name
        $download = $headers.Clone()
        $download.Accept = "application/octet-stream"
        Invoke-WebRequest -Uri $asset.url -Headers $download -OutFile $zip
        Expand-Archive $zip $folder -Force
        Remove-Item $zip
    }
}

$manifest = Join-Path $folder "symbols.txt"
if (-not (Test-Path $manifest)) { throw "$folder has no symbols.txt: these are not a release's symbol files." }
# program -> @{ pdb; id }
$programs = @{}
foreach ($line in Get-Content $manifest) {
    if ($line -match '^([^#\s]\S*\.(?:exe|dll))\s+(\S+\.pdb)\s+([0-9A-Fa-f]+)$') {
        $programs[$Matches[1].ToLowerInvariant()] = @{ Pdb = Join-Path $folder $Matches[2]; Id = "$($Matches[2]) $($Matches[3])" }
    }
}
if ($programs.Count -eq 0) { throw "$manifest lists no programs." }

# The build that crashed must be the build the symbols came from, or every name below is a guess.
if ($wanted) {
    $match = $programs.Values | Where-Object { $_.Id -ieq $wanted }
    if (-not $match) {
        $have = ($programs.Values | ForEach-Object { $_.Id }) -join ", "
        $message = "The report needs $wanted; these symbols are $have."
        if (-not $Force) { throw "$message They are another build's. -Force reads it anyway, with names that may be wrong." }
        Write-Warning "$message Reading it anyway: names may be wrong."
    }
} else {
    Write-Warning "The report does not say which symbols it needs (made before 2.2, or not on Windows). Make sure they are $Version's."
}

# ---- DbgHelp, which ships with Windows, reads the symbol files

if (-not ("PortalSymbols" -as [type])) {
    Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;

public static class PortalSymbols {
    [StructLayout(LayoutKind.Sequential)]
    struct LINE { public uint SizeOfStruct; public IntPtr Key; public uint LineNumber; public IntPtr FileName; public ulong Address; }

    [DllImport("dbghelp.dll", CharSet = CharSet.Unicode, SetLastError = true)] static extern bool SymInitializeW(IntPtr process, string path, bool invade);
    [DllImport("dbghelp.dll")] static extern uint SymSetOptions(uint options);
    [DllImport("dbghelp.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern ulong SymLoadModuleExW(IntPtr process, IntPtr file, string image, string module, ulong at, uint size, IntPtr data, uint flags);
    [DllImport("dbghelp.dll", SetLastError = true)] static extern bool SymFromAddrW(IntPtr process, ulong address, out ulong displacement, IntPtr symbol);
    [DllImport("dbghelp.dll", SetLastError = true)] static extern bool SymGetLineFromAddrW64(IntPtr process, ulong address, out uint displacement, ref LINE line);
    [DllImport("dbghelp.dll")] static extern uint SymAddrIncludeInlineTrace(IntPtr process, ulong address);
    [DllImport("dbghelp.dll")] static extern bool SymQueryInlineTrace(IntPtr process, ulong start, uint startContext, ulong startRet, ulong current, out uint context, out uint frameIndex);
    [DllImport("dbghelp.dll", SetLastError = true)] static extern bool SymFromInlineContextW(IntPtr process, ulong address, uint context, out ulong displacement, IntPtr symbol);
    [DllImport("dbghelp.dll", SetLastError = true)] static extern bool SymGetLineFromInlineContextW(IntPtr process, ulong address, uint context, ulong moduleBase, out uint displacement, ref LINE line);

    static readonly IntPtr Process = new IntPtr(0x5052544C);
    const int SymbolSize = 88;   // sizeof(SYMBOL_INFOW) on x64, without the name
    const int NameRoom = 1024;

    public static void Start() {
        SymSetOptions(0x2 | 0x10 | 0x200 | 0x80000);  // undecorated names, lines, no dialogs, no prompts
        if (!SymInitializeW(Process, null, false)) throw new Exception("DbgHelp did not start: " + Marshal.GetLastWin32Error());
    }

    public static void Load(string pdb, ulong at) {
        // A symbol file can be loaded on its own, at any address, as long as it is given a size.
        if (SymLoadModuleExW(Process, IntPtr.Zero, pdb, null, at, 0x40000000, IntPtr.Zero, 0) == 0 && Marshal.GetLastWin32Error() != 0)
            throw new Exception("DbgHelp could not read " + pdb + ": " + Marshal.GetLastWin32Error());
    }

    static string Name(Func<IntPtr, ulong> read) {
        IntPtr buffer = Marshal.AllocHGlobal(SymbolSize + NameRoom * 2);
        try {
            for (int i = 0; i < SymbolSize; i++) Marshal.WriteByte(buffer, i, 0);
            Marshal.WriteInt32(buffer, 0, SymbolSize);
            Marshal.WriteInt32(buffer, 80, NameRoom);
            ulong displacement = read(buffer);
            if (displacement == ulong.MaxValue) return null;
            string name = Marshal.PtrToStringUni(buffer + 84, Marshal.ReadInt32(buffer, 76));
            return displacement == 0 ? name : name + "+0x" + displacement.ToString("x");
        } finally { Marshal.FreeHGlobal(buffer); }
    }

    static string Place(LINE line) {
        return Marshal.PtrToStringUni(line.FileName) + ":" + line.LineNumber;
    }

    // What is at an address: "Function+0x42|file:line", and before it, the functions inlined into it, innermost
    // first, each on its own entry.
    public static string[] At(ulong address) {
        var found = new System.Collections.Generic.List<string>();
        uint inlined = SymAddrIncludeInlineTrace(Process, address);
        uint context, index;
        if (inlined > 0 && SymQueryInlineTrace(Process, address, 0, address, address, out context, out index)) {
            for (uint i = 0; i < inlined; i++) {
                uint c = context + i;
                string name = Name(b => { ulong d; return SymFromInlineContextW(Process, address, c, out d, b) ? d : ulong.MaxValue; });
                var line = new LINE(); line.SizeOfStruct = (uint)Marshal.SizeOf(typeof(LINE)); uint ld;
                string place = SymGetLineFromInlineContextW(Process, address, c, 0, out ld, ref line) ? Place(line) : "";
                if (name != null) found.Add(name + "|" + place);
            }
        }
        string outer = Name(b => { ulong d; return SymFromAddrW(Process, address, out d, b) ? d : ulong.MaxValue; });
        if (outer != null) {
            var line = new LINE(); line.SizeOfStruct = (uint)Marshal.SizeOf(typeof(LINE)); uint ld;
            // With inlining, the outer function's line is where the inlined call was made; without, where it stopped.
            string place = found.Count == 0 && SymGetLineFromAddrW64(Process, address, out ld, ref line) ? Place(line) : "";
            found.Add(outer + "|" + place);
        }
        return found.ToArray();
    }
}
"@
}

[PortalSymbols]::Start()
$bases = @{}
$next = [uint64]0x100000000
foreach ($program in $programs.Keys) {
    [PortalSymbols]::Load($programs[$program].Pdb, $next)
    $bases[$program] = $next
    $next += [uint64]0x100000000
}

# The build machine's folders mean nothing here: a source file is named from the top of the repository.
function Get-SourcePath([string]$file) {
    $file = $file -replace '\\', '/'
    foreach ($top in @('/launcher/', '/libraries/', '/tests/', '/buildconfig/', '/program_info/')) {
        $at = $file.ToLowerInvariant().LastIndexOf($top)
        if ($at -ge 0) { return $file.Substring($at + 1) }
    }
    return $file
}

$frame = '(?<module>[\w.-]+\.(?:exe|dll))\+0x(?<offset>[0-9a-fA-F]+)'
$inStack = $false
$firstFrame = $true
$named = 0
$sources = New-Object System.Collections.Generic.List[string]
$result = @(foreach ($line in $lines) {
    if ($line -match '^\s*[Ss]tack:\s*$') { $inStack = $true; $firstFrame = $true; $line; continue }
    if ($inStack -and $line -match '^\s*$') { $inStack = $false }
    if ($line -notmatch $frame -or -not $bases.ContainsKey($Matches.module.ToLowerInvariant())) { $line; if ($inStack -and $line -match $frame) { $firstFrame = $false }; continue }

    $offset = [Convert]::ToUInt64($Matches.offset, 16)
    # Below the top of the stack every address is where a call returns to; the call itself is just before it.
    $look = if ($inStack -and -not $firstFrame -and $offset -gt 0) { $offset - 1 } else { $offset }
    if ($inStack) { $firstFrame = $false }
    $what = [PortalSymbols]::At($bases[$Matches.module.ToLowerInvariant()] + $look)
    if ($what.Count -eq 0) { $line; continue }

    $named++
    $indent = ($line -replace '^(\s*).*$', '$1')
    for ($i = 0; $i -lt $what.Count; $i++) {
        $name, $file = $what[$i] -split '\|', 2
        $place = ""
        if ($file) {
            $path, $number = $file -split ':(?=\d+$)'
            $source = Get-SourcePath $path
            $place = "  ($source`:$number)"
            if ($sources.Count -lt 8 -and $source -notmatch '^[A-Za-z]:/' -and -not $sources.Contains("$source#L$number")) { $sources.Add("$source#L$number") }
        }
        # Innermost first, on the frame's own line; what it was inlined into under it.
        if ($i -eq 0) {
            "$($line.TrimEnd())  $name$place"
        } else {
            "$indent    inlined into $name$place"
        }
    }
})

if ($sources.Count -gt 0 -and $commit) {
    $result += ""
    $result += "In the code, at the commit that crashed:"
    foreach ($source in $sources) { $result += "  https://github.com/$Repo/blob/$commit/$source" }
}

$result | ForEach-Object { Write-Output $_ }
if ($Out) {
    $utf8NoBom = New-Object System.Text.UTF8Encoding($false)
    [IO.File]::WriteAllText($Out, (($result -join "`n") + "`n"), $utf8NoBom)
}
Write-Host ""
Write-Host "$named frame(s) named with $Version's symbols."
