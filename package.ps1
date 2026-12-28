# Builds, tests and packs the release zip into dist\.
# The zip holds only what players need: no source paths, build steps or
# development notes (checked below; packing fails if any slips in).
param([string]$Version = '2.0.2', [string]$LoaderRepo = '..\LarrysModLoader')
$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot
try {
    & .\build.ps1
    $name = "HorizonHunger-v$Version"
    $stage = Join-Path 'dist' $name
    if (Test-Path $stage) { Remove-Item $stage -Recurse -Force }
    New-Item -ItemType Directory -Force $stage | Out-Null
    Copy-Item build\Release\HungerMod.dll, HungerMod.ini, docs\hud_preview.png $stage
    Copy-Item LICENSE (Join-Path $stage 'LICENSE.txt')
    [IO.File]::WriteAllText((Join-Path (Resolve-Path $stage) 'NOTICE.txt'), ([IO.File]::ReadAllText((Resolve-Path NOTICE))).Replace('THIRD_PARTY_NOTICES.md', 'THIRD_PARTY_NOTICES.txt'))
    Copy-Item install\install.ps1, install\install.bat, install\uninstall.ps1, install\uninstall.bat $stage

    # LarrysModLoader rides along, so this zip works on its own (install.ps1 installs it
    # when the game does not have it). Built from its own repository next to this one.
    $loaderRepo = Join-Path $PSScriptRoot $LoaderRepo
    $loaderDll = Join-Path $loaderRepo 'build\Release\winmm.dll'
    if (-not (Test-Path $loaderDll)) { & (Join-Path $loaderRepo 'build.ps1') }
    if (-not (Test-Path $loaderDll)) { throw "LarrysModLoader build not found: $loaderDll" }
    $loaderStage = New-Item -ItemType Directory -Force (Join-Path $stage 'LarrysModLoader')
    Copy-Item $loaderDll, (Join-Path $loaderRepo 'install\install.ps1') $loaderStage
    Copy-Item (Join-Path $loaderRepo 'LICENSE') (Join-Path $loaderStage 'LICENSE.txt')
    Copy-Item (Join-Path $loaderRepo 'NOTICE') (Join-Path $loaderStage 'NOTICE.txt')

    # Documents ship as plain .txt. The README loses its development section,
    # and links point to the files that sit next to it in the zip.
    . .\tools\md2txt.ps1
    $docs = [ordered]@{ 'README.md' = 'README.txt'; 'THIRD_PARTY_NOTICES.md' = 'THIRD_PARTY_NOTICES.txt' }
    foreach ($src in $docs.Keys) {
        $text = [IO.File]::ReadAllText((Resolve-Path $src))
        if ($src -eq 'README.md') { $text = [regex]::Replace($text, '(?ms)^## Building\r?\n.*?(?=^## )', '') }
        $text = ConvertTo-PlainText ($text.Replace('docs/', ''))
        foreach ($md in $docs.Keys) { $text = $text.Replace((Split-Path $md -Leaf), $docs[$md]) }
        $text = $text.Replace('SICKNESS-TABLE.md', 'SICKNESS-TABLE.xlsx')
        $utf8Bom = New-Object System.Text.UTF8Encoding $true
        [IO.File]::WriteAllText((Join-Path (Resolve-Path $stage) $docs[$src]), $text + "`r`n", $utf8Bom)
    }
    # The disease list ships as a styled Excel sheet built from the mod's own table.
    python tools\sickness_xlsx.py (Join-Path $stage 'SICKNESS-TABLE.xlsx')
    if ($LASTEXITCODE) { throw 'Could not build SICKNESS-TABLE.xlsx' }

    # Nothing about the source project may ship, and no Markdown.
    $forbidden = 'docs/|docs\\|src/|tests/|\.cpp\b|\.md\b|build\.ps1|package\.ps1|CMake|ctest|hud_preview\.exe|odd/|HFW_EXE|Claude|Anthropic|\bAI\b|approved|draft|\*\*|^#|\]\('
    $hits = @(Get-ChildItem $stage -File -Include *.txt, *.ini, *.ps1, *.bat -Recurse | Select-String -Pattern $forbidden |
        Where-Object { -not ($_.Filename -like '*.ps1' -and $_.Line -match '^\s*#') })
    $hits += @(Get-ChildItem $stage -File -Filter *.md | ForEach-Object { [pscustomobject]@{ Filename = $_.Name; LineNumber = 0; Line = 'Markdown file' } })
    if ($hits) {
        $hits | ForEach-Object { Write-Host "  $($_.Filename):$($_.LineNumber): $($_.Line.Trim())" }
        throw 'Release files mention the source project or are not plain text (see above)'
    }

    $zip = Join-Path 'dist' "$name.zip"
    if (Test-Path $zip) { Remove-Item $zip }
    # One top folder, so extracting next to other mods' zips never mixes their files.
    Compress-Archive -Path $stage -DestinationPath $zip
    Write-Host "Packed $zip"
} finally { Pop-Location }