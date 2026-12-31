<#
.SYNOPSIS
    Packs both programs from bin\ for a GitHub release: dist\app-recorder-<version>-win-x64.zip and its .sha256 file.
#>
[CmdletBinding()]
param([string]$OutDir)

$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $PSScriptRoot
if (-not $OutDir) { $OutDir = Join-Path $root 'dist' }
$OutDir = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir)

$version = (Get-Content -LiteralPath (Join-Path $root 'VERSION') -TotalCount 1).Trim()
$exe = Join-Path $root 'bin\AppRecorder.exe'
$gui = Join-Path $root 'bin\AppRecorderGui.exe'
if (-not ((Test-Path -LiteralPath $exe) -and (Test-Path -LiteralPath $gui))) { throw 'The programs are missing in bin. Run build.bat first.' }

# A release where these differ would not install or would report the wrong version.
$plugin = Get-Content -Raw -LiteralPath (Join-Path $root '.claude-plugin\plugin.json') | ConvertFrom-Json
if ($plugin.version -ne $version) { throw "plugin.json has version $($plugin.version), VERSION has $version." }
$built = (& $exe version | ConvertFrom-Json).version
if ($built -ne $version) { throw "AppRecorder.exe has version $built, VERSION has $version. Run build.bat again." }
if (-not (Select-String -LiteralPath (Join-Path $root 'CHANGELOG.md') -SimpleMatch "## $version" -Quiet)) { throw "CHANGELOG.md has no entry for $version." }

foreach ($program in $exe, $gui) {
    $bytes = [IO.File]::ReadAllBytes($program)
    $machine = [BitConverter]::ToUInt16($bytes, [BitConverter]::ToInt32($bytes, 0x3C) + 4)
    if ($machine -ne 0x8664) { throw "$program is not a 64-bit x64 program. Run build.bat again." }
}

$zip = Join-Path $OutDir "app-recorder-$version-win-x64.zip"
$files = @($exe, $gui, (Join-Path $root 'LICENSE'), (Join-Path $root 'README.md'), (Join-Path $root 'CHANGELOG.md'))

# Compilers like to put source paths into programs, and with them the name of the user.
$latin1 = [Text.Encoding]::GetEncoding(28591)  # one character per byte, so that a text search works on any file
foreach ($file in $files) {
    $content = $latin1.GetString([IO.File]::ReadAllBytes($file))
    foreach ($folder in $root, $env:USERPROFILE) {
        foreach ($spelling in $folder, $folder.Replace('\', '/')) {
            foreach ($encoding in [Text.Encoding]::UTF8, [Text.Encoding]::Unicode) {
                $needle = $latin1.GetString($encoding.GetBytes($spelling))
                if ($content.IndexOf($needle, [StringComparison]::OrdinalIgnoreCase) -ge 0) { throw "$file contains the local path $spelling." }
            }
        }
    }
}

New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
Compress-Archive -LiteralPath $files -DestinationPath $zip -Force
# Get-FileHash is missing in Windows PowerShell when a PowerShell 7 session started it through another program.
$hash = [BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash([IO.File]::ReadAllBytes($zip))).Replace('-', '').ToLowerInvariant()
[IO.File]::WriteAllText("$zip.sha256", "$hash  $(Split-Path -Leaf $zip)`n")
Write-Host "$zip`n$hash"
