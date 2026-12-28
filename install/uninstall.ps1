# Removes Horizon Hunger (mods\HungerMod\). Keeps HungerMod.ini and the saved
# hunger unless -All is given. LarrysModLoader and other mods are not touched.
param([string]$GameDir, [switch]$All)
$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
if (-not $GameDir) {
    if (Test-Path (Join-Path $here 'HorizonForbiddenWest.exe')) { $GameDir = $here } else { $GameDir = Split-Path $here }
}
if (-not (Test-Path (Join-Path $GameDir 'HorizonForbiddenWest.exe'))) { throw "HorizonForbiddenWest.exe not found in $GameDir" }

$modDir = Join-Path $GameDir 'mods\HungerMod'
if (-not (Test-Path $modDir)) { Write-Host "Horizon Hunger is not installed in $GameDir"; return }
if ($All) {
    Remove-Item $modDir -Recurse -Force
} else {
    Get-ChildItem $modDir -File | Where-Object { $_.Name -notin 'HungerMod.ini', 'HungerMod_state.ini' } | Remove-Item
}
Write-Host "Horizon Hunger removed from $GameDir"
if (-not $All) { Write-Host "  Kept mods\HungerMod\HungerMod.ini and HungerMod_state.ini (run uninstall.ps1 -All to delete them)." }
