# SPDX-License-Identifier: GPL-3.0-only
# Works out the average colour of every default cover and writes the table the
# launcher and the UI lab both read: launcher\resources\portal\covers\colors.json
# The interface paints that colour where the art has not loaded yet, so a
# fast scroll shows flat tiles in the right colour instead of holes.
#
#   tools\dev\cover-colors.ps1
#
# Run it again whenever a cover is added or redrawn.
param(
    [string]$Covers = (Join-Path $PSScriptRoot '..\..\launcher\resources\portal\covers')
)

$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Drawing
$Covers = [IO.Path]::GetFullPath($Covers)

$table = [ordered]@{}
foreach ($file in Get-ChildItem $Covers -Filter *.png | Sort-Object Name) {
    $bitmap = New-Object System.Drawing.Bitmap $file.FullName
    try {
        $rect = New-Object System.Drawing.Rectangle 0, 0, $bitmap.Width, $bitmap.Height
        $data = $bitmap.LockBits($rect, [System.Drawing.Imaging.ImageLockMode]::ReadOnly, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
        $bytes = New-Object byte[] ($data.Stride * $data.Height)
        [System.Runtime.InteropServices.Marshal]::Copy($data.Scan0, $bytes, 0, $bytes.Length)
        $bitmap.UnlockBits($data)
    } finally {
        $bitmap.Dispose()
    }
    # Pixels are B, G, R, A in memory. The art is opaque, so a plain mean is enough.
    $r = 0L; $g = 0L; $b = 0L; $n = 0L
    for ($y = 0; $y -lt $data.Height; $y++) {
        $row = $y * $data.Stride
        for ($x = 0; $x -lt $data.Width; $x++) {
            $i = $row + $x * 4
            $b += $bytes[$i]; $g += $bytes[$i + 1]; $r += $bytes[$i + 2]; $n++
        }
    }
    $table[$file.BaseName] = '#{0:x2}{1:x2}{2:x2}' -f [int][math]::Round($r / $n), [int][math]::Round($g / $n), [int][math]::Round($b / $n)
}

$lines = @($table.Keys | ForEach-Object { '  "{0}": "{1}"' -f $_, $table[$_] })
$json = "{`n" + ($lines -join ",`n") + "`n}`n"
[IO.File]::WriteAllText((Join-Path $Covers 'colors.json'), $json, (New-Object Text.UTF8Encoding $false))
"{0} covers, written to {1}" -f $table.Count, (Join-Path $Covers 'colors.json')
