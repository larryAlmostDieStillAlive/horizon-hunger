# Installs Horizon Hunger into the Horizon Forbidden West folder.
#   - copies winmm.dll (the mod) next to HorizonForbiddenWest.exe
#   - copies the real 64-bit Windows winmm.dll as winmm_orig.dll (the mod forwards to it)
#   - copies HungerMod.ini only if you do not have one yet (your pointers are kept)
param([string]$GameDir)
$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path

if (-not $GameDir) {
    if (Test-Path (Join-Path $here 'HorizonForbiddenWest.exe')) { $GameDir = $here }
    elseif (Test-Path (Join-Path (Split-Path $here) 'HorizonForbiddenWest.exe')) { $GameDir = Split-Path $here }
    else { throw "Game not found. Put these files in the game folder (next to HorizonForbiddenWest.exe) or run: .\install.ps1 -GameDir 'C:\path\to\game'" }
}
if (-not (Test-Path (Join-Path $GameDir 'HorizonForbiddenWest.exe'))) { throw "HorizonForbiddenWest.exe not found in $GameDir" }

function Get-PeMachine([string]$path) {
    $fs = [System.IO.File]::OpenRead($path)
    try {
        $br = New-Object System.IO.BinaryReader($fs)
        $fs.Position = 0x3C
        $pe = $br.ReadInt32()
        $fs.Position = $pe + 4
        return $br.ReadUInt16()
    } finally { $fs.Dispose() }
}

function Test-IsHungerMod([string]$path) {
    $bytes = [System.IO.File]::ReadAllBytes($path)
    $text = [System.Text.Encoding]::Unicode.GetString($bytes)
    return $text.Contains('HungerMod.ini')
}

$modDll = Join-Path $here 'winmm.dll'
if (-not (Test-Path $modDll)) { throw "winmm.dll (the mod) not found next to this script" }
$targetDll = Join-Path $GameDir 'winmm.dll'
if ((Test-Path $targetDll) -and -not (Test-IsHungerMod $targetDll)) {
    throw "$targetDll already exists and is not Horizon Hunger (another mod/loader?). Remove or rename it first."
}

# Real 64-bit system winmm.dll (Sysnative when running as a 32-bit process).
$sys = if ([Environment]::Is64BitProcess) { "$env:SystemRoot\System32\winmm.dll" } else { "$env:SystemRoot\Sysnative\winmm.dll" }
$orig = Join-Path $GameDir 'winmm_orig.dll'
Copy-Item $sys $orig -Force
if ((Get-PeMachine $orig) -ne 0x8664) { Remove-Item $orig; throw "Copied winmm.dll is not 64-bit; aborting so the game keeps working." }

if ($modDll -ne $targetDll) { Copy-Item $modDll $targetDll -Force }

$ini = Join-Path $GameDir 'HungerMod.ini'
$srcIni = Join-Path $here 'HungerMod.ini'
if (-not (Test-Path $ini) -and (Test-Path $srcIni)) { Copy-Item $srcIni $ini }

Write-Host "Horizon Hunger installed in $GameDir"
Write-Host "  Start the game in Borderless/Windowed mode. F7 tap/hold = rations, F9 = debug, F8 = reload ini."
Write-Host "  No setup needed: health and meat are found automatically (check HungerMod.log for 'Game access: native')."
