# SPDX-License-Identifier: GPL-3.0-only
# Writes launcher\qml\Portal\qmldir, the index that lets `import Portal` work when
# the interface is loaded from the source tree (PORTAL_QML_DIR) instead of the copy
# packed into the exe. The build makes the same index for the packed copy
# (launcher\CMakeLists.txt, "The new interface (QML)"); this follows its rule line
# for line, so no build folder is needed. The file is ignored by git.
#
#   tools\dev\write-qmldir.ps1                 this tree
#   tools\dev\write-qmldir.ps1 -Qml D:\x\qml   another folder that contains "Portal"
#
# run-ui-script.ps1 -FromSource calls it by itself before every run.
param(
    [string]$Qml = (Join-Path $PSScriptRoot '..\..\launcher\qml')
)

$ErrorActionPreference = 'Stop'
$root = Join-Path ([IO.Path]::GetFullPath($Qml)) 'Portal'
if (-not (Test-Path (Join-Path $root 'shell\AppWindow.qml'))) { throw "$root does not hold the interface." }

$lines = New-Object Collections.Generic.List[string]
$lines.Add('module Portal')
$seen = @{}
$files = Get-ChildItem $root -Recurse -File -Filter *.qml | ForEach-Object { $_.FullName.Substring($root.Length + 1).Replace('\', '/') }
foreach ($file in ($files | Sort-Object { $_ } -Culture ([Globalization.CultureInfo]::InvariantCulture) -CaseSensitive)) {
    $type = [IO.Path]::GetFileNameWithoutExtension($file)
    if ($seen.ContainsKey($type)) { throw "Two files make the type $type`: $file and $($seen[$type])." }
    $seen[$type] = $file
    # A singleton says so in the first three lines of its file.
    $head = (Get-Content (Join-Path $root $file) -TotalCount 3) -join "`n"
    $prefix = ''
    if ($head -match 'pragma Singleton') { $prefix = 'singleton ' }
    $lines.Add("$prefix$type 1.0 $file")
}

$target = Join-Path $root 'qmldir'
$text = ($lines -join "`n") + "`n"
$had = ''
if (Test-Path $target) { $had = [IO.File]::ReadAllText($target) }
if ($had -ne $text) { [IO.File]::WriteAllText($target, $text, (New-Object Text.UTF8Encoding $false)) }
'{0} types in {1}' -f ($lines.Count - 1), $target
