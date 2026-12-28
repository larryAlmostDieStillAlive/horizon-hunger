# Builds, tests and packs the release zip into dist\.
# The zip holds only what players need: no source paths, build steps or
# development notes (checked below; packing fails if any slips in).
param([string]$Version = '1.4.2')
$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot
try {
    & .\build.ps1
    $name = "HorizonHunger-v$Version"
    $stage = Join-Path 'dist' $name
    if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
    New-Item -ItemType Directory -Force $stage | Out-Null
    Copy-Item build\Release\winmm.dll, HungerMod.ini, THIRD_PARTY_NOTICES.md $stage
    Copy-Item docs\GUIDE-ES.md, docs\SICKNESS-TABLE.md, docs\hud_preview.png $stage
    Copy-Item install\install.ps1, install\install.bat, install\uninstall.ps1, install\uninstall.bat $stage

    # Player README: the repo README without the development section, with
    # links to the files that sit next to it in the zip.
    $readme = [IO.File]::ReadAllText((Resolve-Path README.md))
    $readme = [regex]::Replace($readme, '(?ms)^## Building\r?\n.*?(?=^## )', '')
    $readme = $readme.Replace('docs/', '')
    [IO.File]::WriteAllText((Join-Path (Resolve-Path $stage) 'README.md'), $readme)

    # Nothing about the source project may ship.
    $forbidden = 'docs/|docs\\|src/|tests/|\.cpp\b|build\.ps1|package\.ps1|CMake|ctest|hud_preview\.exe|odd/|HFW_EXE|Claude|Anthropic|\bAI\b|approved|draft'
    $hits = Get-ChildItem $stage -File -Include *.md, *.ini, *.ps1, *.bat -Recurse |
        Select-String -Pattern $forbidden
    if ($hits) {
        $hits | ForEach-Object { Write-Host "  $($_.Filename):$($_.LineNumber): $($_.Line.Trim())" }
        throw 'Release files mention the source project (see above)'
    }

    $zip = Join-Path 'dist' "$name.zip"
    if (Test-Path $zip) { Remove-Item $zip }
    Compress-Archive -Path "$stage\*" -DestinationPath $zip
    Write-Host "Packed $zip"
} finally { Pop-Location }