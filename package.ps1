# Builds, tests and packs the release zip into dist\.
param([string]$Version = '1.4.2')
$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot
try {
    & .\build.ps1
    $name = "HorizonHunger-v$Version"
    $stage = Join-Path 'dist' $name
    if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
    New-Item -ItemType Directory -Force $stage | Out-Null
    Copy-Item build\Release\winmm.dll, HungerMod.ini, README.md, THIRD_PARTY_NOTICES.md $stage
    Copy-Item docs\GUIDE-ES.md, docs\SICKNESS-TABLE.md, docs\hud_preview.png $stage
    Copy-Item install\install.ps1, install\install.bat, install\uninstall.ps1, install\uninstall.bat $stage
    $zip = Join-Path 'dist' "$name.zip"
    if (Test-Path $zip) { Remove-Item $zip }
    Compress-Archive -Path "$stage\*" -DestinationPath $zip
    Write-Host "Packed $zip"
} finally { Pop-Location }
