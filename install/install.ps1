# Installs Horizon Hunger into mods\HungerMod\ of the Horizon Forbidden West folder.
# Needs LarrysModLoader (the game's winmm.dll), which loads it: installed from the
# LarrysModLoader folder of this zip when the game does not have it yet.
#   - copies HungerMod.dll and the documents into mods\HungerMod\
#   - copies HungerMod.ini only if you do not have one yet (your settings are kept)
#   - moves the ini and the saved hunger of Horizon Hunger 1.x from the game folder
param([string]$GameDir)
$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path

if (-not $GameDir) {
    if (Test-Path (Join-Path $here 'HorizonForbiddenWest.exe')) { $GameDir = $here }
    elseif (Test-Path (Join-Path (Split-Path $here) 'HorizonForbiddenWest.exe')) { $GameDir = Split-Path $here }
    else { throw "Game not found. Extract the zip into the game folder (next to HorizonForbiddenWest.exe) or run: .\install.ps1 -GameDir 'C:\path\to\game'" }
}
if (-not (Test-Path (Join-Path $GameDir 'HorizonForbiddenWest.exe'))) { throw "HorizonForbiddenWest.exe not found in $GameDir" }

function Test-Loader([string]$dir) {
    $dll = Join-Path $dir 'winmm.dll'
    return (Test-Path $dll) -and [System.Text.Encoding]::ASCII.GetString([System.IO.File]::ReadAllBytes($dll)).Contains('LarrysModLoaderVersion')
}
# LarrysModLoader ships inside this zip: install it when the game does not have it yet
# (an installed one is kept as it is).
if (-not (Test-Loader $GameDir)) {
    $bundled = Join-Path $here 'LarrysModLoader\install.ps1'
    if (-not (Test-Path $bundled)) {
        throw "LarrysModLoader is not installed in $GameDir and is missing from this folder. Download it from https://github.com/larryAlmostDieStillAlive/LarrysModLoader/releases"
    }
    & $bundled -GameDir $GameDir
    if (-not (Test-Loader $GameDir)) { throw "Installing LarrysModLoader failed; Horizon Hunger was not installed." }
}

$modDir = Join-Path $GameDir 'mods\HungerMod'
New-Item -ItemType Directory -Force $modDir | Out-Null
foreach ($f in 'HungerMod.dll', 'README.txt', 'SICKNESS-TABLE.xlsx', 'THIRD_PARTY_NOTICES.txt', 'LICENSE.txt', 'NOTICE.txt', 'hud_preview.png') {
    $src = Join-Path $here $f
    if (Test-Path $src) { Copy-Item $src (Join-Path $modDir $f) -Force }
}

# Horizon Hunger 1.x kept its files in the game folder: move them to the mod folder.
$moved = @()
foreach ($f in 'HungerMod.ini', 'HungerMod_state.ini') {
    $old = Join-Path $GameDir $f
    $new = Join-Path $modDir $f
    if (Test-Path $old) {
        if (-not (Test-Path $new)) { Move-Item $old $new; $moved += $f }
        else { Write-Host "  $f exists in both places; kept mods\HungerMod\$f and left the old one in the game folder." }
    }
}
# Leftovers of 1.x in the game folder (any extension). Shared names (README,
# install scripts) go only when they are Horizon Hunger's own.
function Test-IsHunger([string]$path) {
    $text = [IO.File]::ReadAllText($path)
    return $text.IndexOf('Horizon Hunger', [StringComparison]::OrdinalIgnoreCase) -ge 0 -or $text.Contains('HungerMod')
}
Remove-Item (Join-Path $GameDir 'HungerMod.log'), (Join-Path $GameDir 'hud_preview.png') -ErrorAction SilentlyContinue
foreach ($name in 'SICKNESS-TABLE', 'GUIDE-ES') { Get-ChildItem $GameDir -File -Filter "$name.*" | Remove-Item }
foreach ($name in 'README', 'THIRD_PARTY_NOTICES') {
    Get-ChildItem $GameDir -File -Filter "$name.*" | Where-Object { Test-IsHunger $_.FullName } | Remove-Item
}
foreach ($name in 'install', 'uninstall') {
    $ps1 = Join-Path $GameDir "$name.ps1"
    if ((Test-Path $ps1) -and (Test-IsHunger $ps1)) {
        Remove-Item $ps1
        Remove-Item (Join-Path $GameDir "$name.bat") -ErrorAction SilentlyContinue
    }
}

$ini = Join-Path $modDir 'HungerMod.ini'
$srcIni = Join-Path $here 'HungerMod.ini'
if (-not (Test-Path $ini) -and (Test-Path $srcIni)) { Copy-Item $srcIni $ini }

Write-Host "Horizon Hunger installed in $modDir"
if ($moved) { Write-Host "  Moved from the game folder: $($moved -join ', ') (your settings and saved hunger are kept)." }
Write-Host "  Start the game in Borderless/Windowed mode. F7 tap/hold = rations, F8 = reload ini."
Write-Host "  Settings: mods\HungerMod\HungerMod.ini. Log: mods\HungerMod\HungerMod.log."
