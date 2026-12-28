# Removes Horizon Hunger from the game folder. Keeps HungerMod.ini and the hunger
# state unless -All is given.
param([string]$GameDir, [switch]$All)
$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
if (-not $GameDir) {
    if (Test-Path (Join-Path $here 'HorizonForbiddenWest.exe')) { $GameDir = $here } else { $GameDir = Split-Path $here }
}
if (-not (Test-Path (Join-Path $GameDir 'HorizonForbiddenWest.exe'))) { throw "HorizonForbiddenWest.exe not found in $GameDir" }

$dll = Join-Path $GameDir 'winmm.dll'
if (Test-Path $dll) {
    $text = [System.Text.Encoding]::Unicode.GetString([System.IO.File]::ReadAllBytes($dll))
    if (-not $text.Contains('HungerMod.ini')) { throw "$dll is not HungerMod; not touching it." }
    Remove-Item $dll
}
Remove-Item (Join-Path $GameDir 'winmm_orig.dll') -ErrorAction SilentlyContinue
Remove-Item (Join-Path $GameDir 'HungerMod.log') -ErrorAction SilentlyContinue
if ($All) {
    Remove-Item (Join-Path $GameDir 'HungerMod.ini') -ErrorAction SilentlyContinue
    Remove-Item (Join-Path $GameDir 'HungerMod_state.ini') -ErrorAction SilentlyContinue
}
Write-Host "Horizon Hunger removed from $GameDir"
